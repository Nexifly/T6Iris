#pragma once

#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>
#include <system_error>

namespace IWXMVM::Components::LegacyScoreboardOverlay
{
    template<class T>
    inline bool Decimal(std::string_view text, T& value)
    {
        const auto digits = text.starts_with('-') ? text.substr(1) : text;
        if (digits.empty() || (digits.size() > 1 && digits.front() == '0') || text == "-0")
            return false;
        const auto end = text.data() + text.size();
        const auto [next, error] = std::from_chars(text.data(), end, value);
        return error == std::errc{} && next == end;
    }

    inline std::string_view Leaf(std::string_view path)
    {
        const auto separator = path.find_last_of("/\\");
        return separator == path.npos ? path : path.substr(separator + 1);
    }

    // Identify ScoreboardImage::Write output lexically; no filesystem access or writes to the scene.
    inline std::optional<std::string_view> GeneratedStamp(std::string_view image)
    {
        constexpr std::string_view prefix = "Iris Scoreboard ";
        constexpr std::string_view extension = ".bmp";
        const auto file = Leaf(image);
        const auto fileSeparator = image.find_last_of("/\\");
        if (fileSeparator == image.npos || !file.starts_with(prefix) || !file.ends_with(extension) ||
            file.size() <= prefix.size() + extension.size())
            return {};
        const auto parent = image.substr(0, fileSeparator);
        const auto filmSeparator = parent.find_last_of("/\\");
        const auto film = Leaf(parent);
        if (filmSeparator == parent.npos || film.empty() || film == "." || film == ".." ||
            Leaf(parent.substr(0, filmSeparator)) != "Iris Scoreboards")
            return {};

        const auto revision = file.substr(prefix.size(), file.size() - prefix.size() - extension.size());
        const auto dash = revision.find('-', revision.starts_with('-') ? 1 : 0);
        if (dash == revision.npos)
            return {};
        const auto stamp = revision.substr(0, dash);
        std::int64_t clock = 0;
        std::uint32_t counter = 0;
        if (!Decimal(stamp, clock) || !Decimal(revision.substr(dash + 1), counter))
            return {};
        return stamp;
    }
}
