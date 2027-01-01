#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace IWXMVM::Components::RegionalShine
{
    // GPU budget: fixed size in both shipping shader and CPU packet.
    inline constexpr std::size_t MAX_REGIONS = 4;
    inline constexpr char EFFECT[] = "Regional Shine";
    enum class Shape { Rectangle, Ellipse, Quadrilateral };
    using Point = std::array<float, 2>;
    using Corners = std::array<Point, 4>;

    struct Mask
    {
        std::array<float, 2> center{0.5f, 0.5f};  // normalized viewport, Y down
        std::array<float, 2> size{0.5f, 0.5f};
        float feather = 0.035f;
        Corners corners{{Point{0.25f, 0.25f}, Point{0.75f, 0.25f}, Point{0.75f, 0.75f}, Point{0.25f, 0.75f}}};
        bool operator==(const Mask&) const = default;
    };

    struct Clip
    {
        float strength = 1.0f;
        float gloss = 0.5f;
        Mask start, end;
        Shape shape = Shape::Rectangle;
        bool operator==(const Clip&) const = default;
    };

    struct Region
    {
        float weight, strength, gloss;
        Mask mask;
        Shape shape = Shape::Rectangle;
    };

    struct Packet
    {
        std::array<Region, MAX_REGIONS> regions{};
        std::size_t count{};

        bool Append(Region v)
        {
            if (count == regions.size()) return false;
            regions[count++] = v;
            return true;
        }
    };

    inline bool Between(float value, float low, float high)
    {
        return std::isfinite(value) && value >= low && value <= high;
    }

    inline bool Valid(const Mask& m)
    {
        return Between(m.center[0], 0.0f, 1.0f) && Between(m.center[1], 0.0f, 1.0f) &&
               Between(m.size[0], 0.02f, 1.0f) && Between(m.size[1], 0.02f, 1.0f) &&
               Between(m.feather, 0.0f, 0.25f);
    }

    inline Corners RectangleCorners(const Mask& mask)
    {
        const auto bound = [](float value) { return std::clamp(value, 0.0f, 1.0f); };
        const float l = bound(mask.center[0] - mask.size[0] * 0.5f), r = bound(mask.center[0] + mask.size[0] * 0.5f),
                    t = bound(mask.center[1] - mask.size[1] * 0.5f), b = bound(mask.center[1] + mask.size[1] * 0.5f);
        return {{Point{l, t}, Point{r, t}, Point{r, b}, Point{l, b}}};
    }

    // Each vertex moves linearly; the signed turn of two adjacent edges is quadratic in time.
    // Require a consistently wound, strictly convex polygon for the entire morph, not only its keys.
    inline bool ValidMorph(const Corners& from, const Corners& to)
    {
        for (const auto* points : {&from, &to})
            for (const auto& p : *points)
                if (!Between(p[0], 0.0f, 1.0f) || !Between(p[1], 0.0f, 1.0f))
                    return false;
        using Vector = std::array<double, 2>;
        const auto diff = [](const auto& a, const auto& b) -> Vector { return {double(a[0]) - b[0], double(a[1]) - b[1]}; };
        const auto cross = [](Vector a, Vector b) { return a[0] * b[1] - a[1] * b[0]; };
        constexpr double epsilon = 1e-6;
        for (std::size_t i = 0; i < from.size(); ++i)
        {
            const auto j = (i + 1) % from.size(), k = (i + 2) % from.size();
            const auto e = diff(from[j], from[i]), f = diff(from[k], from[j]);
            const auto de = diff(diff(to[j], to[i]), e), df = diff(diff(to[k], to[j]), f);
            const double a = cross(de, df), b = cross(de, f) + cross(e, df), c = cross(e, f);
            if (c <= epsilon || a + b + c <= epsilon)
                return false;
            if (a > 0.0)
            {
                const double t = -b / (2.0 * a);
                if (t > 0.0 && t < 1.0 && (a * t + b) * t + c <= epsilon)
                    return false;
            }
        }
        return true;
    }

    inline bool Valid(const Clip& clip)
    {
        return Between(clip.strength, 0.0f, 2.0f) && Between(clip.gloss, 0.0f, 1.0f) &&
               Valid(clip.start) && Valid(clip.end) &&
               (clip.shape == Shape::Rectangle || clip.shape == Shape::Ellipse ||
                (clip.shape == Shape::Quadrilateral && ValidMorph(clip.start.corners, clip.end.corners)));
    }

    template<class Json> std::optional<Corners> ReadCorners(const Json& data)
    {
        if (!data.is_array() || data.size() != 4)
            return std::nullopt;
        Corners corners{};
        for (std::size_t i = 0; i < corners.size(); ++i)
        {
            const auto& item = data[i];
            if (!item.is_array() || item.size() != 2 || !item[0].is_number() || !item[1].is_number())
                return std::nullopt;
            corners[i] = {item[0].template get<float>(), item[1].template get<float>()};
        }
        return corners;
    }

    template<class Json> bool IsLayer(const Json& row)
    {
        const auto effect = row.find("effect");
        return row.is_object() && effect != row.end() && effect->is_string() && *effect == EFFECT;
    }

    template<class Json> std::optional<Mask> ReadMask(const Json& row)
    {
        if (!row.is_array() || row.size() != 5 ||
            !std::ranges::all_of(row, [](const auto& item) { return item.is_number(); }))
            return std::nullopt;
        Mask result{{row[0].template get<float>(), row[1].template get<float>()},
                    {row[2].template get<float>(), row[3].template get<float>()}, row[4].template get<float>()};
        return Valid(result) ? std::optional{result} : std::nullopt;
    }

    template<class Json> std::optional<Clip> Read(const Json& row)
    {
        if (!IsLayer(row) || !row.contains("region"))
            return std::nullopt;
        const auto& data = row["region"];
        if (!data.is_object() || !data.contains("strength") || !data["strength"].is_number() ||
            !data.contains("gloss") || !data["gloss"].is_number() ||
            !data.contains("startMask") || !data.contains("endMask"))
            return std::nullopt;
        const auto strength = data["strength"].template get<float>(), gloss = data["gloss"].template get<float>();
        const auto start = ReadMask(data["startMask"]), end = ReadMask(data["endMask"]);
        if (!start || !end)
            return std::nullopt;
        Clip clip{strength, gloss, *start, *end};
        if (const auto shape = data.find("shape"); shape != data.end())
        {
            if (!shape->is_string())
                return std::nullopt;
            if (*shape == "ellipse" && data.size() == 5)
                clip.shape = Shape::Ellipse;
            else if (*shape == "quadrilateral" && data.size() == 7 &&
                     data.contains("startCorners") && data.contains("endCorners"))
            {
                const auto a = ReadCorners(data["startCorners"]), b = ReadCorners(data["endCorners"]);
                if (!a || !b)
                    return std::nullopt;
                clip.shape = Shape::Quadrilateral;
                clip.start.corners = *a;
                clip.end.corners = *b;
            }
            else
                return std::nullopt;
        }
        else if (data.size() != 4)
            return std::nullopt;
        return Valid(clip) ? std::optional{clip} : std::nullopt;
    }

    template<class Json> Json Write(const Clip& clip)
    {
        const auto mask = [](const Mask& m) {
            return Json::array({m.center[0], m.center[1], m.size[0], m.size[1], m.feather});
        };
        Json data{{"strength", clip.strength}, {"gloss", clip.gloss},
                  {"startMask", mask(clip.start)}, {"endMask", mask(clip.end)}};
        if (clip.shape == Shape::Ellipse)
            data["shape"] = "ellipse";
        else if (clip.shape == Shape::Quadrilateral)
        {
            data["shape"] = "quadrilateral";
            data["startCorners"] = clip.start.corners;
            data["endCorners"] = clip.end.corners;
        }
        return data;
    }

    inline Region At(const Clip& clip, std::uint32_t tick, std::uint32_t start, std::uint32_t end, float weight)
    {
        const float t = end > start ? static_cast<float>(std::clamp(tick, start, end) - start) / (end - start) : 0.0f;
        const auto blend = [&](float a, float b) { return std::lerp(a, b, t); };
        Mask mask{{blend(clip.start.center[0], clip.end.center[0]), blend(clip.start.center[1], clip.end.center[1])},
                  {blend(clip.start.size[0], clip.end.size[0]), blend(clip.start.size[1], clip.end.size[1])},
                  blend(clip.start.feather, clip.end.feather)};
        if (clip.shape == Shape::Quadrilateral)
            for (std::size_t i = 0; i < mask.corners.size(); ++i)
                for (std::size_t axis = 0; axis < 2; ++axis)
                    mask.corners[i][axis] = blend(clip.start.corners[i][axis], clip.end.corners[i][axis]);
        return {weight, clip.strength, clip.gloss, mask, clip.shape};
    }
}
