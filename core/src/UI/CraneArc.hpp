#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

namespace IWXMVM::UI::CraneArc
{
    inline constexpr float MAX_LIFT = 1000.0f;

    struct Sample
    {
        std::uint32_t tick;
        float lift;
    };

    // Three bounded samples from a vertical arc. Use the actual rounded tick for the
    // height so short or odd spans do not move a sample off the intended curve.
    inline std::optional<std::array<Sample, 3>> Make(std::uint32_t start, std::uint32_t end, float height)
    {
        if (end <= start || end - start < 4 || !std::isfinite(height) ||
            height == 0.0f || std::abs(height) > MAX_LIFT)
            return std::nullopt;

        const auto span = static_cast<std::uint64_t>(end) - start;
        std::array<Sample, 3> samples{};
        for (std::size_t i = 0; i < samples.size(); ++i)
        {
            const auto offset = (span * (i + 1) + 2) / 4;
            const auto u = static_cast<double>(offset) / static_cast<double>(span);
            const auto rise = std::sin(std::numbers::pi * u);
            samples[i] = {static_cast<std::uint32_t>(start + offset), static_cast<float>(height * rise * rise)};
        }
        return samples;
    }
}
