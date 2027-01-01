#pragma once
#include <nlohmann/json.hpp>

namespace IWXMVM::Components::DvarControls
{
    // Explicit shot snapshots only. Timed screen FX layers never write native game fog.
    nlohmann::json SaveGameFogForLook();
    bool ApplyGameFogFromLook(const nlohmann::json& look);
}
