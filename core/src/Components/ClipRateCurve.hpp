#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace IWXMVM::ClipClock
{
    struct RatePoint
    {
        std::uint32_t elapsedMs;
        double rate;
        bool operator==(const RatePoint&) const = default;
    };

    // Immutable validated table for one authored interval. No signed elapsed, blend-tail
    // extrapolation or tick wrapping here; the caller defines the clip's visible interval.
    class RateCurve
    {
    public:
        static constexpr std::size_t MaxPoints = 64;
        static constexpr std::uint32_t MaxDurationMs = 86'400'000;
        static constexpr double MaxRate = 8.0;

        static std::optional<RateCurve> Build(std::span<const RatePoint> knots, std::uint32_t durationMs)
        {
            if (knots.size() < 2 || knots.size() > MaxPoints || !durationMs || durationMs > MaxDurationMs ||
                knots.front().elapsedMs || knots.back().elapsedMs != durationMs)
                return std::nullopt;
            RateCurve curve;
            for (std::size_t i = 0; i < knots.size(); ++i)
            {
                const auto& point = knots[i];
                if (!std::isfinite(point.rate) || point.rate < 0.0 || point.rate > MaxRate ||
                    (i && knots[i - 1].elapsedMs >= point.elapsedMs))
                    return std::nullopt;
                curve.knots_[i] = point;
                if (i)
                    curve.source_[i] = curve.source_[i - 1] +
                        (point.elapsedMs - knots[i - 1].elapsedMs) * ((point.rate + knots[i - 1].rate) * 0.5);
            }
            curve.count_ = knots.size();
            return curve;
        }

        double SourceElapsedMs(std::uint32_t elapsedMs) const
        {
            if (elapsedMs >= knots_[count_ - 1].elapsedMs)
                return source_[count_ - 1];
            const auto right = RightIndex(elapsedMs);
            const auto& a = knots_[right - 1];
            const auto& b = knots_[right];
            const auto width = static_cast<double>(b.elapsedMs - a.elapsedMs);
            const auto x = static_cast<double>(elapsedMs - a.elapsedMs);
            return source_[right - 1] + x * ((a.rate + std::lerp(a.rate, b.rate, x / width)) * 0.5);
        }

        double RateAt(std::uint32_t elapsedMs) const
        {
            if (elapsedMs >= knots_[count_ - 1].elapsedMs)
                return knots_[count_ - 1].rate;
            const auto right = RightIndex(elapsedMs);
            const auto& a = knots_[right - 1];
            const auto& b = knots_[right];
            return std::lerp(a.rate, b.rate, static_cast<double>(elapsedMs - a.elapsedMs) / (b.elapsedMs - a.elapsedMs));
        }

        // Earliest integer tick reaching this source time. A frozen plateau can never
        // make a marker fire twice; outside the authored source range has no crossing.
        std::optional<std::uint32_t> FirstTickAt(double sourceMs) const
        {
            if (!std::isfinite(sourceMs) || sourceMs < 0 || sourceMs > source_[count_ - 1])
                return std::nullopt;
            if (sourceMs == 0)
                return 0;
            const auto it = std::lower_bound(source_.begin() + 1, source_.begin() + count_, sourceMs);
            const auto right = static_cast<std::size_t>(it - source_.begin());
            auto lo = knots_[right - 1].elapsedMs, hi = knots_[right].elapsedMs;
            while (lo < hi)
            {
                const auto mid = lo + (hi - lo) / 2;
                if (SourceElapsedMs(mid) >= sourceMs)
                    hi = mid;
                else
                    lo = mid + 1;
            }
            return lo;
        }

    private:
        RateCurve() = default;

        std::size_t RightIndex(std::uint32_t elapsedMs) const
        {
            const auto it = std::upper_bound(knots_.begin(), knots_.begin() + count_, elapsedMs,
                [](std::uint32_t tick, const RatePoint& point) { return tick < point.elapsedMs; });
            return static_cast<std::size_t>(it - knots_.begin());
        }

        std::array<RatePoint, MaxPoints> knots_{};
        std::array<double, MaxPoints> source_{};
        std::size_t count_{};
    };
}
