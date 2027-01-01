#pragma once

#include "ClipRateCurve.hpp"
#include <nlohmann/json.hpp>
#include <vector>

namespace IWXMVM::ClipClock
{
    inline constexpr auto RateCurveField = "clipRateCurve";

    struct AuthoredRateCurve
    {
        std::vector<RatePoint> points;
        RateCurve lookup;
    };

    inline std::optional<AuthoredRateCurve> RateCurveFromJson(const nlohmann::json& node,
                                                              std::uint32_t clipDuration)
    {
        if (!node.is_object())
            return std::nullopt;
        const auto version = node.find("version");
        const auto points = node.find("points");
        if (version == node.end() || !version->is_number_integer() || *version != 1 ||
            points == node.end() || !points->is_array() || points->size() < 2 ||
            points->size() > RateCurve::MaxPoints || clipDuration > RateCurve::MaxDurationMs)
            return std::nullopt;

        std::vector<RatePoint> knots;
        knots.reserve(points->size());
        for (const auto& point : *points)
        {
            if (!point.is_array() || point.size() != 2 || !point[0].is_number_integer() || !point[1].is_number())
                return std::nullopt;
            const auto tick = point[0].get<double>();
            if (!std::isfinite(tick) || tick < 0 || tick > clipDuration)
                return std::nullopt;
            knots.push_back({static_cast<std::uint32_t>(tick), point[1].get<double>()});
        }
        const auto lookup = RateCurve::Build(knots, clipDuration);
        if (!lookup)
            return std::nullopt;
        return AuthoredRateCurve{std::move(knots), *lookup};
    }

    inline std::optional<nlohmann::json> RateCurveToJson(std::span<const RatePoint> points,
                                                        std::uint32_t clipDuration)
    {
        if (!RateCurve::Build(points, clipDuration))
            return std::nullopt;
        auto knots = nlohmann::json::array();
        for (const auto& point : points)
            knots.push_back(nlohmann::json::array({point.elapsedMs, point.rate}));
        return nlohmann::json{{"version", 1}, {"points", std::move(knots)}};
    }

    struct CroppedRateCurve
    {
        double sourceAdvanceMs;
        std::vector<RatePoint> points;
    };

    // Offset is rebased by the elapsed source time, not by the timeline trim.
    // Keep authored interior points and sample only the two new boundaries.
    inline std::optional<CroppedRateCurve> CropRateCurve(std::span<const RatePoint> points,
                                                        std::uint32_t duration,
                                                        std::uint32_t begin,
                                                        std::uint32_t end)
    {
        if (begin >= end || end > duration)
            return std::nullopt;
        const auto original = RateCurve::Build(points, duration);
        if (!original)
            return std::nullopt;
        CroppedRateCurve result{original->SourceElapsedMs(begin), {{0, original->RateAt(begin)}}};
        for (const auto& point : points)
            if (point.elapsedMs > begin && point.elapsedMs < end)
                result.points.push_back({point.elapsedMs - begin, point.rate});
        result.points.push_back({end - begin, original->RateAt(end)});
        return result;
    }

}
