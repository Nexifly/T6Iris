#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace IWXMVM::UI::OrbitArc
{
    struct Point { double x, y, z; };
    struct Endpoint { std::uint32_t tick; Point position; float fov; };
    enum class Direction { Shorter, Clockwise, Counterclockwise };
    enum class Error { None, InvalidData, BadLens, BadRange, NearPivot, NoTurn, TooWide, TooShort };

    struct Sample
    {
        std::uint32_t tick;
        Point position, slope; // world units / tick
        float fov;
    };
    inline constexpr std::size_t MaxSamples = 15;

    struct Plan
    {
        Error error = Error::None;
        std::array<Sample, MaxSamples> samples{};
        std::size_t count = 0;
        double turnDegrees = 0.0;
        float fovSlope = 0.0f;
    };

    inline bool MapPoint(Point p)
    {
        constexpr double MaxCoordinate = 1.0e7;
        return std::abs(p.x) <= MaxCoordinate && std::abs(p.y) <= MaxCoordinate && std::abs(p.z) <= MaxCoordinate;
    }

    // Horizontal orbit (about world Z). Interpolate radius and height because the
    // endpoints are by the editor, not adjusted to fit a new circle.
    inline Plan Make(Endpoint from, Endpoint to, Point pivot, Direction direction)
    {
        using std::numbers::pi;
        if (!MapPoint(from.position) || !MapPoint(to.position) || !MapPoint(pivot))
            return {Error::InvalidData};
        if (!(from.fov >= 1.0f && from.fov <= 179.0f && to.fov >= 1.0f && to.fov <= 179.0f))
            return {Error::BadLens};
        if (to.tick <= from.tick)
            return {Error::BadRange};

        const auto fx = from.position.x - pivot.x, fy = from.position.y - pivot.y;
        const auto tx = to.position.x - pivot.x, ty = to.position.y - pivot.y;
        const auto r0 = std::hypot(fx, fy), r1 = std::hypot(tx, ty);
        if (r0 < 1.0 || r1 < 1.0)
            return {Error::NearPivot};
        const auto start = std::atan2(fy, fx);
        double sweep = std::remainder(std::atan2(ty, tx) - start, 2.0 * pi);
        if (std::abs(sweep) < pi / 180.0)
            return {Error::NoTurn};
        if (direction == Direction::Clockwise && sweep > 0)
            sweep -= 2.0 * pi;
        if (direction == Direction::Counterclockwise && sweep < 0)
            sweep += 2.0 * pi;
        if (std::abs(sweep) > 1.5 * pi + 1.0e-9)
            return {Error::TooWide};
        const auto steps = static_cast<std::uint64_t>(
            std::clamp(std::ceil(std::abs(sweep) * 10.0 / pi), 4.0, static_cast<double>(MaxSamples + 1)));
        const auto span = static_cast<std::uint64_t>(to.tick) - from.tick;
        if (span < steps)
            return {Error::TooShort};

        Plan plan;
        plan.count = static_cast<std::size_t>(steps - 1);
        plan.turnDegrees = sweep * 180.0 / pi;
        const auto length = static_cast<double>(span);
        plan.fovSlope = static_cast<float>((static_cast<double>(to.fov) - from.fov) / length);
        for (std::uint64_t i = 1; i < steps; ++i)
        {
            const auto relative = (i * span + steps / 2) / steps;
            const auto u = static_cast<double>(relative) / length;
            const auto a = start + sweep * u;
            const auto r = std::lerp(r0, r1, u);
            const auto cos = std::cos(a), sin = std::sin(a);
            Point point{pivot.x + r * cos, pivot.y + r * sin, std::lerp(from.position.z, to.position.z, u)};
            if (!MapPoint(point)) return {Error::InvalidData};
            Point slope{((r1 - r0) * cos - r * sweep * sin) / length,
                        ((r1 - r0) * sin + r * sweep * cos) / length,
                        (to.position.z - from.position.z) / length};
            const auto fov = static_cast<float>(std::lerp(static_cast<double>(from.fov), static_cast<double>(to.fov), u));
            plan.samples[static_cast<std::size_t>(i - 1)] =
                {static_cast<std::uint32_t>(from.tick + relative), point, slope, fov};
        }
        return plan;
    }
}
