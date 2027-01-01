#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>

namespace IWXMVM::UI::GraphSpeed
{
    struct Sample
    {
        double perSecond = 0.0;
        // This identifies the continuous interval; plotters should not connect different intervals.
        std::size_t segment = 0;
    };

    // Evaluate the slope on one side of a key, never across a cut. Values are in track units,
    // and Iris timeline ticks are milliseconds. Tracks must be sorted by tick as in the value graph.
    template <class Key, class Evaluate, class IsHold>
    std::optional<Sample> At(std::span<const Key> keys, double tick, Evaluate evaluate, IsHold isHold)
    {
        if (keys.size() < 2 || !std::isfinite(tick)) return std::nullopt;
        const auto end = std::upper_bound(keys.begin(), keys.end(), tick,
                                          [](double t, const Key& key) { return t < key.tick; });
        const auto segment = static_cast<std::size_t>(end - keys.begin());
        if (end == keys.begin() || end == keys.end()) return Sample{0.0, segment};
        if (isHold(*(end - 1))) return Sample{0.0, segment};

        const double first = (end - 1)->tick;
        const double last = end->tick;
        const double step = std::min(2.0, (last - first) / 16.0);
        const double from = std::max(first, tick - step);
        const double to = std::min(last, tick + step);
        if (to <= from) return std::nullopt;
        const double rate = (static_cast<double>(evaluate(to)) - evaluate(from)) * 1000.0 / (to - from);
        if (!std::isfinite(rate)) return std::nullopt;
        return Sample{rate, segment};
    }
}
