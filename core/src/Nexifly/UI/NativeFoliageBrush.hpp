#pragma once

#include "PropArray.hpp"
#include <string>
#include <string_view>

namespace IWXMVM::UI::NativeFoliageBrush
{
    // Only established names from the current map's native asset zone are eligible.
    // The name test is a category filter, never a loader, substitute, or generator.
    inline bool PlantName(std::string_view remaining)
    {
        while (!remaining.empty())
        {
            const auto split = remaining.find_first_of("_/-.");
            const auto token = remaining.substr(0, split);
            if (token == "foliage" || token == "tree" || token == "trees" || token == "vine" ||
                token == "vines" || token == "ivy" || token == "plant" || token == "plants" ||
                token == "grass" || token == "shrub" || token == "bush" || token == "fern" || token == "palm")
                return true;
            if (split == remaining.npos)
                return false;
            remaining.remove_prefix(split + 1);
        }
        return false;
    }

    inline bool ResidentPlant(const std::string& model, const std::vector<std::string>& mapProps)
    {
        return std::binary_search(mapProps.begin(), mapProps.end(), model) && PlantName(model);
    }

    // Each explicit floor mark supplies one exact XY anchor, never an inferred plant or intersection.
    // Keep the order so a given seed and stamp order always give the same yaw and size.
    inline std::vector<PropArray::Sample> Plan(const std::vector<glm::vec3>& anchors, float spacing,
                                                int seed, bool rotate, float variation)
    {
        if (anchors.empty() || anchors.size() > ScatterGuide::MaxBrushMarks || !std::isfinite(spacing) ||
            spacing < 1.f || spacing > 4096.f || !std::isfinite(variation) || variation < 0.f || variation > .9f)
            return {};
        std::vector<PropArray::Sample> out;
        out.reserve(anchors.size());
        std::uint32_t state = static_cast<std::uint32_t>(seed);
        const auto next = [&] {
            state = state * 1664525u + 1013904223u;
            return static_cast<float>(state >> 8) / 16777216.f;
        };
        for (const auto& anchor : anchors)
        {
            if (!ScatterGuide::Finite(anchor))
                return {};
            const auto offset = anchor - anchors.front();
            if (!ScatterGuide::Finite(offset) || std::ranges::any_of(out, [&](const PropArray::Sample& other) {
                    return glm::distance(glm::vec2(offset), glm::vec2(other.offset)) < spacing;
                }))
                return {};
            const float yaw = next() * 360.f; // toggling yaw does not change the size sequence.
            out.push_back({offset, rotate ? yaw : 0.f, 1.f + (next() * 2.f - 1.f) * variation});
        }
        return out;
    }
}
