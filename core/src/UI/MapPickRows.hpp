#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdint>
#include <optional>
#include <vector>
#include <span>
#include <string_view>

namespace IWXMVM::UI::MapPickRows
{
    inline float DepthTolerance(float a)
    {
        return std::max(0.001f, 4.0f * std::numeric_limits<float>::epsilon() * std::abs(a));
    }
    inline float ReachAfterFirst(float depth, bool deeper)
    {
        return std::min(8192.0f, depth + (deeper ? 256.0f : DepthTolerance(depth)));
    }

    // Model and world triangles are picked separately on the same ray. Menu rows
    // are already distance-sorted. Only numerical ties share the foreground.
    template<class Layer>
    std::span<Layer> Front(std::span<Layer> sorted)
    {
        if (sorted.empty())
            return sorted;
        const float depth = sorted.front().distance;
        const float tolerance = DepthTolerance(depth);
        std::size_t count = 1;
        while (count < sorted.size() && sorted[count].distance - depth <= tolerance)
            ++count;
        return sorted.first(count);
    }
    enum class Kind : std::uint8_t { Model, Material };
    struct Key
    {
        Kind kind;
        std::uint32_t index;
        bool operator==(const Key&) const = default;
    };

    struct Candidate
    {
        Key key;
        float depth;
        bool actionable;
    };

    // Pass only the native foreground span unless the user explicitly chose to see deeper hits.
    // Stable ordering in a numerical tie comes from the kind and resolved native index, not labels.
    enum class Rows { Actionable, Visible };

    inline std::vector<Key> Order(std::span<const Candidate> candidates, Rows rows = Rows::Actionable)
    {
        std::vector<Candidate> sorted;
        sorted.reserve(candidates.size());
        for (const auto& candidate : candidates)
            if ((rows == Rows::Visible || candidate.actionable) &&
                std::isfinite(candidate.depth) && candidate.depth > 0.f)
                sorted.push_back(candidate);
        std::ranges::stable_sort(sorted, {}, &Candidate::depth);
        for (auto first = sorted.begin(); first != sorted.end();)
        {
            const float depth = first->depth;
            const auto last = std::find_if(first, sorted.end(), [&](const Candidate& row) {
                return row.depth - depth > DepthTolerance(depth);
            });
            std::stable_sort(first, last, [](const Candidate& a, const Candidate& b) {
                return a.key.kind != b.key.kind ? a.key.kind < b.key.kind : a.key.index < b.key.index;
            });
            first = last;
        }
        std::vector<Key> keys;
        keys.reserve(sorted.size());
        for (const auto& candidate : sorted)
            if (std::ranges::find(keys, candidate.key) == keys.end())
                keys.push_back(candidate.key);
        return keys;
    }

    inline std::vector<Key> CycleOrder(std::span<const Candidate> candidates, std::span<const Key> visible)
    {
        std::vector<Key> keys;
        keys.reserve(visible.size());
        for (const auto& key : visible)
            if (std::ranges::any_of(candidates, [&](const Candidate& row) {
                    return row.actionable && row.key == key &&
                           std::isfinite(row.depth) && row.depth > 0.f;
                }))
                keys.push_back(key);
        return keys;
    }

    // The useful depth distinction is relative to the nearest exact hits, not two absolute
    // distances rounded to the same whole unit.
    enum class DepthRole { Estimate, ExactUnranked, Nearest, SameDepth, Behind };

    inline DepthRole ClassifyDepth(float depth, float nearest, bool exact, std::size_t exactInFront)
    {
        if (!exact || !std::isfinite(depth) || !std::isfinite(nearest) || depth <= 0.f || nearest <= 0.f)
            return DepthRole::Estimate;
        if (exactInFront == 0)
            return DepthRole::ExactUnranked;
        if (depth - nearest > DepthTolerance(nearest))
            return DepthRole::Behind;
        return exactInFront > 1 ? DepthRole::SameDepth : DepthRole::Nearest;
    }

    struct DirectCandidate
    {
        Candidate hit;
        std::string_view material; // common authoring identity, not the surface ID
    };

    inline std::vector<Key> DirectKeys(std::span<const DirectCandidate> front)
    {
        std::vector<Candidate> candidates;
        candidates.reserve(front.size());
        for (const auto& row : front)
            candidates.push_back(row.hit);
        auto keys = Order(candidates);
        std::vector<std::string_view> materials;
        std::erase_if(keys, [&](const Key& key) {
            if (key.kind != Kind::Material)
                return false; // identical model names can be distinct placements
            const auto row = std::ranges::find_if(front, [&](const DirectCandidate& candidate) {
                return candidate.hit.key == key && candidate.hit.actionable;
            });
            if (row == front.end() || row->material.empty() ||
                std::ranges::find(materials, row->material) != materials.end())
                return true;
            materials.push_back(row->material);
            return false;
        });
        return keys;
    }

    inline std::optional<Key> Current(std::span<const Key> order, std::optional<Key> current, bool advance)
    {
        if (order.empty())
            return {};
        const auto it = current ? std::ranges::find(order, *current) : order.end();
        if (it == order.end())
            return order.front(); // never skip the front item when a previous hit has gone away
        return advance && it + 1 == order.end() ? order.front() : (advance ? *(it + 1) : *it);
    }

}
