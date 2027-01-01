#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace IWXMVM::Components::CapturePreflight
{
    inline constexpr char MissingEncoder[] = "FFmpeg is required for this output. Restore FFmpeg, then recheck Output.";

    inline std::string ReplayLabel(std::string_view replay)
    {
        // An internal replay may be identified by its absolute path. Only expose its final component.
        if (const auto separator = replay.find_last_of("/\\:"); separator != std::string_view::npos)
            replay.remove_prefix(separator + 1);
        std::string label;
        label.reserve(replay.size());
        for (const unsigned char c : replay)
            if (c >= 32 && c != 127) label.push_back(static_cast<char>(c));
        return label.empty() || label == "." || label == ".." ? "Unknown replay" : label;
    }

    enum class RangeState { Ready, Reversed, BeyondEnd, EndUnknown };

    inline RangeState InspectRange(std::uint32_t start, std::uint32_t end, std::uint32_t timelineEnd)
    {
        if (start >= end) return RangeState::Reversed;
        if (timelineEnd == 0) return RangeState::EndUnknown;
        return end > timelineEnd ? RangeState::BeyondEnd : RangeState::Ready;
    }

    struct Folder
    {
        std::filesystem::path existing;
        std::error_code error;
        bool needsCreation = false;
    };

    // Find the selected directory or the closest existing parent without writing/probing a temporary file.
    inline Folder InspectFolder(const std::filesystem::path& selected)
    {
        Folder result;
        if (selected.empty())
        {
            result.error = std::make_error_code(std::errc::invalid_argument);
            return result;
        }
        auto current = std::filesystem::absolute(selected, result.error).lexically_normal();
        while (!result.error)
        {
            const auto status = std::filesystem::status(current, result.error);
            if (std::filesystem::is_directory(status))
            {
                result.existing = std::move(current);
                return result;
            }
            if (std::filesystem::exists(status))
            {
                result.error = std::make_error_code(std::errc::not_a_directory);
                return result;
            }
            if (result.error && result.error != std::errc::no_such_file_or_directory)
                return result;
            const auto parent = current.parent_path();
            if (parent.empty() || parent == current) break;
            result.needsCreation = true;
            current = parent;
            result.error.clear();
        }
        if (!result.error) result.error = std::make_error_code(std::errc::no_such_file_or_directory);
        return result;
    }

    // The recipe owns the same take name even if its movie has been moved elsewhere.
    // Return the occupied path, or an error when the name cannot be verified; never reserve it here.
    inline std::filesystem::path ExistingVideoOutput(const std::filesystem::path& movie, std::error_code& error)
    {
        error.clear();
        if (std::filesystem::exists(movie, error)) return movie;
        if (error) return {};
        auto recipe = movie;
        recipe.replace_extension(".iris-take.json");
        return std::filesystem::exists(recipe, error) ? recipe : std::filesystem::path{};
    }

    inline bool SequenceNameMatches(std::wstring_view name, std::wstring_view stem, std::wstring_view extension)
    {
        const auto dot = name.find_last_of(L'.');
        if (dot == std::wstring_view::npos || dot < stem.size() + 7 ||
            name.size() - dot != extension.size() || name[stem.size()] != L'_' ||
            (dot > stem.size() + 7 && name[stem.size() + 1] == L'0'))
            return false;
        const auto equal = [](wchar_t a, wchar_t b) {
            const auto lower = [](wchar_t ch) { return ch >= L'A' && ch <= L'Z' ? ch + (L'a' - L'A') : ch; };
            return lower(a) == lower(b);
        };
        return std::equal(stem.begin(), stem.end(), name.begin(), equal) &&
            std::equal(extension.begin(), extension.end(), name.begin() + dot, equal) &&
            std::ranges::all_of(name.substr(stem.size() + 1, dot - stem.size() - 1),
                                [](wchar_t ch) { return ch >= L'0' && ch <= L'9'; });
    }

    struct SequenceConflict
    {
        std::filesystem::path filename;
        bool incomplete = false;
    };

    // Bound work in the UI and distinguish an inconclusive scan from a clear directory.
    inline SequenceConflict InspectSequenceConflict(const std::filesystem::path& folder,
        std::span<const std::wstring> stems, std::wstring_view extension, std::size_t budget = 256)
    {
        std::error_code error;
        std::filesystem::directory_iterator entries(folder, error), end;
        for (std::size_t n = 0; !error && entries != end && n < budget; entries.increment(error), ++n)
        {
            const auto leaf = entries->path().filename();
            const auto name = leaf.wstring();
            if (!std::ranges::any_of(stems, [&](const auto& stem) { return SequenceNameMatches(name, stem, extension); }))
                continue;
            if (entries->is_regular_file(error)) return {leaf, false};
            if (error) break;
        }
        return {{}, static_cast<bool>(error) || entries != end};
    }

    // HLAE's zero-based names are part of the public workflow. Claim each name atomically.
    inline std::filesystem::path ReserveHlaeFolder(const std::filesystem::path& root, std::error_code& error)
    {
        error.clear();
        for (unsigned number = 0; number < 100000; ++number)
        {
            const auto digits = std::to_string(number);
            const auto name = "take" + std::string(digits.size() < 4 ? 4 - digits.size() : 0, '0') + digits;
            const auto candidate = root / name;
            if (std::filesystem::create_directory(candidate, error)) return candidate;
            if (error && error != std::errc::file_exists) return {};
        }
        error = std::make_error_code(std::errc::no_space_on_device);
        return {};
    }

    inline bool NonEmptyFile(const std::filesystem::path& path)
    {
        std::error_code error;
        if (path.empty() || !std::filesystem::is_regular_file(path, error) || error) return false;
        const auto size = std::filesystem::file_size(path, error);
        return !error && size > 0;
    }

    enum class FootageLayout { Movie, FlatSequence, HlaeExrSequence };

    // Run once, after the writers close. Check only the first and last file of each
    // selected stream: a long capture must not stall the game walking every frame.
    inline bool FootageEndpointsPresent(std::span<const std::filesystem::path> firstFiles,
        std::size_t streams, std::int32_t writtenPasses, FootageLayout layout)
    {
        if (streams == 0 || firstFiles.size() != streams || writtenPasses <= 0 ||
            static_cast<std::size_t>(writtenPasses) % streams != 0)
            return false;
        const auto frames = static_cast<std::size_t>(writtenPasses) / streams;
        for (const auto& first : firstFiles)
        {
            if (!NonEmptyFile(first)) return false;
            if (layout == FootageLayout::Movie || frames == 1) continue;
            const bool zeroBased = layout == FootageLayout::HlaeExrSequence;
            const std::wstring_view initial = zeroBased ? L"00000" : L"000001";
            auto stem = first.stem().wstring();
            if (!stem.ends_with(initial)) return false;
            stem.resize(stem.size() - initial.size());
            const auto digits = std::to_wstring(zeroBased ? frames - 1 : frames);
            if (digits.size() < initial.size()) stem.append(initial.size() - digits.size(), L'0');
            if (!NonEmptyFile(first.parent_path() / (stem + digits + first.extension().wstring())))
                return false;
        }
        return true;
    }
}
