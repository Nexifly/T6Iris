#pragma once

#include <glm/glm.hpp>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace IWXMVM::UI::DollyAimBake
{
    inline constexpr std::uint32_t MAX_SPAN = 30'000;  // bound work and added keys in one editor action
    inline constexpr std::uint32_t STEP = 50;         // ticks are ms, independent of recording FPS

    struct Sample
    {
        std::uint32_t tick;
        glm::vec3 point;
    };

    inline bool CanSample(std::uint32_t first, std::uint32_t last)
    {
        return first < last && last - first <= MAX_SPAN;
    }

    template<class Evaluate>
    std::optional<std::vector<Sample>> Capture(std::uint32_t first, std::uint32_t last, Evaluate&& evaluate)
    {
        if (!CanSample(first, last))
            return {};
        std::vector<Sample> samples;
        samples.reserve((last - first) / STEP + 2);
        bool moves = false;
        for (std::uint64_t tick = first;; tick += STEP)
        {
            const auto at = static_cast<std::uint32_t>(tick <= last ? tick : last);
            const auto point = evaluate(at);
            if (!point || !std::isfinite(point->x) || !std::isfinite(point->y) || !std::isfinite(point->z))
                return {};
            moves |= !samples.empty() && *point != samples.front().point;
            samples.push_back({at, *point});
            if (at == last)
                break;
        }
        // A disappeared or stationary target isn't silently turned into an unlabelled point.
        if (!moves)
            return {};
        return samples;
    }
}
