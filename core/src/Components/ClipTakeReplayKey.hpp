#pragma once

#include "ClipTakeArchive.hpp"
#include <array>
#include <filesystem>
#include <fstream>

namespace IWXMVM::ClipTakeArchive
{
    namespace Detail
    {
        inline bool ReadAt(std::ifstream& input, std::uint64_t offset, std::span<char> bytes)
        {
            if (bytes.empty()) return true;
            input.seekg(static_cast<std::streamoff>(offset));
            input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            return input.good();
        }

        inline std::uint32_t LittleU32(const char* bytes)
        {
            std::uint32_t value = 0;
            for (unsigned i = 0; i < 4; ++i)
                value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i])) << (8 * i);
            return value;
        }

        inline std::optional<std::uint64_t> T6NativeEnd(std::ifstream& input, std::uint64_t size)
        {
            // T6's format-13 trailer counts the summary chunk (header + payload) and optional Iris carry data.
            // Same bounds as the summary portion of DemoSceneLogic::ReadLayout, without reading the whole film.
            constexpr std::uint32_t trailerSize = 8, chunkHeaderSize = 8, version = 13;
            if (size < trailerSize + chunkHeaderSize) return std::nullopt;
            std::array<char, trailerSize> trailer{};
            if (!ReadAt(input, size - trailerSize, trailer) || LittleU32(trailer.data() + 4) != version)
                return std::nullopt;
            const auto summaryAndParts = LittleU32(trailer.data());
            if (summaryAndParts < chunkHeaderSize || summaryAndParts > size - trailerSize)
                return std::nullopt;
            const auto summary = size - trailerSize - summaryAndParts;
            std::array<char, chunkHeaderSize> header{};
            if (!ReadAt(input, summary, header)) return std::nullopt;
            const auto compressed = LittleU32(header.data());
            if (!compressed || compressed > summaryAndParts - chunkHeaderSize) return std::nullopt;
            return summary + chunkHeaderSize + compressed;
        }
    }

    // Caller provides the replay path from the loaded client, never from scene data or a name-only guess.
    // Read a bounded prefix and unique suffix of native bytes plus native length, excluding T6 editor carry
    // data and its rewritten trailer. This is a deterministic local identity, not a full-content signature.
    inline std::string ReplayKeyFromFile(std::string_view gameTag, const std::filesystem::path& file) try
    {
        const auto localAbsolute = [](const auto& path) {
            const auto name = path.generic_u8string();
            return path.is_absolute() && !name.starts_with(u8"//") && name.find(u8'\0') == name.npos;
        };
        if ((gameTag != "T6" && gameTag != "T5") || !localAbsolute(file)) return {};
        std::error_code error;
        const auto path = std::filesystem::weakly_canonical(file, error);
        if (error || !localAbsolute(path) || !std::filesystem::is_regular_file(path, error) || error) return {};
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        if (!input) return {};
        const auto end = input.tellg();
        if (end < 16) return {};
        const auto size = static_cast<std::uint64_t>(static_cast<std::streamoff>(end));
        const auto nativeEnd = gameTag == "T6" ? Detail::T6NativeEnd(input, size) : std::optional(size);
        if (!nativeEnd || *nativeEnd < 16) return {};
        constexpr std::uint64_t sampleLimit = 16 * 1024;
        const auto head = std::min(sampleLimit, *nativeEnd);
        const auto tail = std::min(sampleLimit, *nativeEnd - head);
        auto signature = std::to_string(*nativeEnd) + ':';
        const auto textLength = signature.size();
        signature.resize(textLength + static_cast<std::size_t>(head + tail));
        if (!Detail::ReadAt(input, 0, std::span(signature).subspan(textLength, static_cast<std::size_t>(head))) ||
            !Detail::ReadAt(input, *nativeEnd - tail,
                            std::span(signature).subspan(textLength + static_cast<std::size_t>(head))))
            return {};
        const auto path8 = path.generic_u8string();
        return ReplayKey(gameTag, {reinterpret_cast<const char*>(path8.data()), path8.size()}, signature);
    }
    catch (const std::filesystem::filesystem_error&)
    {
        return {};
    }
}
