#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace IWXMVM::Types::ImageSheet
{
    inline constexpr int MAX_GRID = 16, MAX_FPS = 120;

    // Opt-in for editor-owned Image props. It does not modify the map's baked screen material.
    struct Layout
    {
        int columns = 2, rows = 2, frames = 4, fps = 12;
        bool loop = true;
        bool operator==(const Layout&) const = default;
    };

    constexpr bool Valid(const Layout& v)
    {
        return v.columns >= 1 && v.columns <= MAX_GRID && v.rows >= 1 && v.rows <= MAX_GRID &&
               v.frames >= 1 && v.frames <= v.columns * v.rows && v.fps >= 1 && v.fps <= MAX_FPS;
    }

    constexpr unsigned Index(const Layout& v, std::uint32_t actorTick, std::uint32_t start)
    {
        if (!Valid(v) || actorTick <= start)
            return 0;
        const auto ordinal = std::uint64_t(actorTick - start) * v.fps / 1000;
        return static_cast<unsigned>(v.loop ? ordinal % v.frames : std::min<std::uint64_t>(ordinal, v.frames - 1));
    }

    struct Sample
    {
        std::array<float, 4> rect;  // center of first texel through center of last; no adjacent frame bleeding at LOD 0
        float shape;                 // frame height / frame width
    };

    inline std::optional<Sample> Region(const Layout& v, unsigned index, std::uint32_t width, std::uint32_t height)
    {
        if (!Valid(v) || index >= static_cast<unsigned>(v.frames) || !width || !height ||
            width % v.columns != 0 || height % v.rows != 0)
            return std::nullopt;
        const auto w = width / v.columns, h = height / v.rows;
        const auto x = (index % v.columns) * w, y = (index / v.columns) * h;
        return Sample{{(x + 0.5f) / width, (y + 0.5f) / height, (x + w - 0.5f) / width, (y + h - 0.5f) / height},
                      float(h) / float(w)};
    }

    template<class Json> Json Write(const Layout& v)
    {
        return {{"columns", v.columns}, {"rows", v.rows}, {"frames", v.frames}, {"fps", v.fps}, {"loop", v.loop}};
    }

    template<class Json> std::optional<Layout> Read(const Json& node)
    {
        if (!node.is_object() || node.size() != 5 || !node.contains("loop") || !node["loop"].is_boolean())
            return std::nullopt;
        // Reject out-of-range numbers before narrowing (including overflowing unsigned JSON integers).
        const auto number = [&](const char* key, int max) {
            const auto it = node.find(key);
            if (it == node.end() || !it->is_number_integer())
                return 0;
            const auto value = it->template get<double>();
            return value >= 1 && value <= max ? static_cast<int>(value) : 0;
        };
        const Layout v{number("columns", MAX_GRID), number("rows", MAX_GRID),
                       number("frames", MAX_GRID * MAX_GRID), number("fps", MAX_FPS),
                       node["loop"].template get<bool>()};
        return Valid(v) ? std::optional{v} : std::nullopt;
    }
}
