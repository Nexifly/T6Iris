#pragma once
#include <cmath>
#include <optional>
#include <string_view>

namespace IWXMVM::Components::BoneLensLink
{
    // One directed edge from the replay's programmed Dolly lens to the Bone lens. Native degree units match.
    inline constexpr std::string_view DOLLY = "dolly";
    inline constexpr std::string_view BONE = "bone";

    inline std::optional<float> Source(bool availableInThisGame, bool linked, std::optional<float> dollyFov)
    {
        if (!availableInThisGame || !linked || !dollyFov || !std::isfinite(*dollyFov) ||
            *dollyFov < 1.0f || *dollyFov > 160.0f)
            return {};
        return dollyFov;
    }
}
