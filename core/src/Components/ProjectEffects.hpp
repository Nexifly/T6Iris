#pragma once
#include "StdInclude.hpp"
#include "nlohmann/json.hpp"

// The effects' settings as a project (the keyframe file) keeps them: the Lens, Camera Shake, Lens Flare (but what it
// follows, kept with the tracking), Lens Dirt, Sky and the Look tab's Depth of Field.
namespace IWXMVM::Components::ProjectEffects
{
    nlohmann::json Write();
    void Read(const nlohmann::json& effects);
    void ResetForReplay();
}  // namespace IWXMVM::Components::ProjectEffects
