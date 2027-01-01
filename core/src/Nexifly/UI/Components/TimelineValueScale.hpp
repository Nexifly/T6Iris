#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace IWXMVM::UI::TimelineValueScale
{
    struct Range
    {
        double ratio{};
        float low{}, high{};
        std::vector<float> values;
    };

    inline std::optional<float> CheckedFloat(double value)
    {
        if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
            return std::nullopt;
        return static_cast<float>(value);
    }

    // Values are kept in key order, not sorted: a mid-curve peak need not be the last key.
    inline std::optional<Range> Plan(std::span<const float> original, bool moveHigh, double delta)
    {
        if (original.size() < 2 || !std::isfinite(delta) ||
            !std::all_of(original.begin(), original.end(), [](float v) { return std::isfinite(v); }))
            return std::nullopt;
        const auto [lo, hi] = std::minmax_element(original.begin(), original.end());
        const double pivot = moveHigh ? *lo : *hi;
        const double moving = moveHigh ? *hi : *lo;
        if (pivot == moving) return std::nullopt;
        const auto next = CheckedFloat(moving + delta);
        if (!next || (moveHigh ? *next < pivot : *next > pivot)) return std::nullopt;
        Range result;
        result.ratio = (double(*next) - pivot) / (moving - pivot);
        result.low = moveHigh ? *lo : *next;
        result.high = moveHigh ? *next : *hi;
        result.values.reserve(original.size());
        for (const auto value : original)
        {
            const auto scaled = CheckedFloat(pivot + (double(value) - pivot) * result.ratio);
            if (!scaled) return std::nullopt;
            result.values.push_back(*scaled);
        }
        return result;
    }
    // Stage complete key copies before reporting success. The caller publishes exactly one undo action.
    template<class Keys, class Selected>
    auto Stage(const Keys& track, Selected selected, const Range& range)
        -> std::optional<std::vector<typename Keys::value_type>>
    {
        std::vector<typename Keys::value_type> changed;
        changed.reserve(range.values.size());
        for (std::size_t i = 0; i < track.size(); ++i)
        {
            if (!selected(track[i])) continue;
            const auto slot = changed.size();
            if (slot >= range.values.size()) return std::nullopt;
            auto& key = changed.emplace_back(track[i]);
            key.value.SetByIndex(0, range.values[slot]);
            // Crossing from a selected key to an untouched neighbor is not an affine transform.
            const auto scale = [&](auto& handle) {
                if (!handle.set) return true;
                const auto slope = CheckedFloat(handle.slope[0] * range.ratio);
                if (slope) handle.slope[0] = *slope;
                return slope.has_value();
            };
            if (i && selected(track[i-1]) && !scale(key.handleIn)) return std::nullopt;
            if (i+1 < track.size() && selected(track[i+1]) && !scale(key.handleOut)) return std::nullopt;
        }
        if (changed.size() != range.values.size()) return std::nullopt;
        return changed;
    }

}
