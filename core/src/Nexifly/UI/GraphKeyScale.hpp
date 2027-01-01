#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace IWXMVM::UI::GraphKeyScale
{
    inline bool StrictlyOrdered(std::span<const std::uint32_t> ticks)
    {
        return std::is_sorted(ticks.begin(), ticks.end()) &&
               std::adjacent_find(ticks.begin(), ticks.end()) == ticks.end();
    }

    // Movement originates in screen coordinates. Reject an invalid input, and
    // bound an offscreen drag before converting it to a signed integer tick.
    inline std::optional<std::int64_t> RequestedEdge(std::uint32_t edge, double delta, std::uint32_t limit)
    {
        if (!std::isfinite(delta) || edge > limit)
            return std::nullopt;
        return std::int64_t(edge) + std::llround(std::clamp(delta, -double(limit), double(limit)));
    }

    // Both input lists are sorted and disjoint. Scaling preserves order, never crosses
    // an unselected key, and never allows two selected keys to land on the same tick.
    inline std::optional<std::vector<std::uint32_t>> RetimeRow(
        std::span<const std::uint32_t> selected, std::span<const std::uint32_t> fixed,
        bool moveFirst, std::int64_t requestedEdge, std::uint32_t limit, std::uint32_t left, std::uint32_t right)
    {
        if (selected.empty() || left >= right || right > limit || selected.front() < left || selected.back() > right ||
            !StrictlyOrdered(selected) || !StrictlyOrdered(fixed))
            return std::nullopt;
        const auto edge = static_cast<std::uint32_t>(std::clamp<std::int64_t>(requestedEdge, 0, limit));
        const auto first = moveFirst ? edge : left;
        const auto last = moveFirst ? right : edge;
        if (last <= first) return std::nullopt;

        const double ratio = static_cast<double>(last - first) / (right - left);
        std::vector<std::uint32_t> result;
        result.reserve(selected.size());
        for (const auto old : selected)
        {
            const auto tick = static_cast<std::uint32_t>(first + std::llround((old - left) * ratio));
            const auto after = std::upper_bound(fixed.begin(), fixed.end(), old);
            if (std::binary_search(fixed.begin(), fixed.end(), old) ||
                (!result.empty() && tick <= result.back()) ||
                (after != fixed.end() && tick >= *after) || (after != fixed.begin() && tick <= *(after - 1)))
                return std::nullopt;
            result.push_back(tick);
        }
        return result;
    }

    inline std::optional<std::vector<std::uint32_t>> Retime(std::span<const std::uint32_t> selected,
                                                            std::span<const std::uint32_t> fixed, bool moveFirst,
                                                            std::int64_t requestedEdge, std::uint32_t limit)
    {
        if (selected.size() < 2) return std::nullopt;
        return RetimeRow(selected, fixed, moveFirst, requestedEdge, limit, selected.front(), selected.back());
    }

    struct Row { std::vector<std::uint32_t> selected, fixed; };
    template<class Owner> struct RowsPlan
    {
        std::map<Owner, std::vector<std::uint32_t>> targets;
        std::uint32_t first{}, last{};
    };

    // Share one time ruler across the selection, but test neighbors on their own tracks.
    template<class Owner>
    std::optional<RowsPlan<Owner>> RetimeRows(const std::map<Owner, Row>& rows, bool moveFirst,
                                             double delta, std::uint32_t limit)
    {
        std::uint32_t left = std::numeric_limits<std::uint32_t>::max(), right = 0;
        for (const auto& [owner, row] : rows)
        {
            if (row.selected.empty() || !StrictlyOrdered(row.selected)) return std::nullopt;
            left = std::min(left, row.selected.front());
            right = std::max(right, row.selected.back());
        }
        if (left >= right) return std::nullopt;
        const auto requested = RequestedEdge(moveFirst ? left : right, delta, limit);
        if (!requested) return std::nullopt;
        RowsPlan<Owner> result;
        const auto edge = static_cast<std::uint32_t>(std::clamp<std::int64_t>(*requested, 0, limit));
        result.first = moveFirst ? edge : left;
        result.last = moveFirst ? right : edge;
        for (const auto& [owner, row] : rows)
        {
            auto ticks = RetimeRow(row.selected, row.fixed, moveFirst, *requested, limit, left, right);
            if (!ticks) return std::nullopt;
            result.targets.emplace(owner, std::move(*ticks));
        }
        return result;
    }

    // Stage only the selected keys. No key manager write, and no partial candidate
    // escapes if a corrupted handle or an extreme compression is unrepresentable.
    using Identity = std::pair<std::int32_t, std::uint32_t>;
    template<class Track>
    auto Stage(const Track& track, std::span<const Identity> snapshot, std::span<const std::uint32_t> ticks)
        -> std::optional<std::vector<typename Track::value_type>>
    {
        if (snapshot.empty() || snapshot.size() != ticks.size() || !StrictlyOrdered(ticks))
            return std::nullopt;
        std::vector<typename Track::value_type> changed;
        changed.reserve(snapshot.size());
        bool adjacent = false;
        for (const auto& key : track)
        {
            const auto i = changed.size();
            if (i == snapshot.size())
                break;
            if (Identity{key.id, key.tick} != snapshot[i])
            {
                if (key.tick >= snapshot[i].second)
                    return std::nullopt;
                adjacent = false;
                continue;
            }
            auto& next = changed.emplace_back(key);
            next.tick = ticks[i];
            if (adjacent)
            {
                if (snapshot[i].second <= snapshot[i - 1].second) return std::nullopt;
                const double ratio = double(snapshot[i].second - snapshot[i - 1].second) /
                                     (ticks[i] - ticks[i - 1]);
                for (auto* handle : {&changed[i - 1].handleOut, &next.handleIn})
                    if (handle->set)
                        for (auto& slope : handle->slope)
                        {
                            const double scaled = slope * ratio;
                            if (!std::isfinite(scaled) || std::abs(scaled) > std::numeric_limits<float>::max())
                                return std::nullopt;
                            slope = static_cast<float>(scaled);
                        }
            }
            adjacent = true;
        }
        if (changed.size() != snapshot.size())
            return std::nullopt;
        return changed;
    }
}
