#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace IWXMVM::Types
{
    // Immutable global rest transforms in the same model coordinates and name order as the
    // sampled AnimationPose. Optional: readings without a known donor rig must not guess a bind.
    struct AnimationRestPose
    {
        std::vector<glm::vec3> positions;
        std::vector<glm::quat> rotations;
    };

    // A model's bones at a time of an animation, for previews and for working out where the hands and the gun are
    // (see PoseLogic)
    struct AnimationPose
    {
        // in the model's space: x forward, y left, z up, from where it stands
        std::vector<glm::vec3> positions;
        std::vector<glm::quat> rotations;
        // -1 for the bones without one, and for the tags far off a bone with nothing below them, which previews leave
        // out (they are still where they are)
        std::vector<std::int32_t> parents;
        std::vector<std::string> names;
        float duration;  // of the whole animation, in seconds

        std::shared_ptr<const AnimationRestPose> rest;

        // The sampler composes every joint, even when the clip did not key it. An upper layer
        // must not mistake a rest/stance fallback for authored motion on a hand, socket or face.
        static constexpr std::uint8_t KeyRotation = 1, KeyTranslation = 2, KeyBoth = KeyRotation | KeyTranslation;
        std::shared_ptr<const std::vector<std::uint8_t>> authored;
        std::uint8_t AuthoredChannels(std::size_t i) const
        {
            if (!authored) return KeyBoth; // legacy dense samples have no channel metadata
            return i < authored->size() ? (*authored)[i] : 0;
        }

        // the index of a bone by name, none for a bone the model doesn't have
        std::optional<std::size_t> FindBone(std::string_view name) const
        {
            for (std::size_t i = 0; i < names.size(); ++i)
                if (names[i] == name)
                    return i;
            return std::nullopt;
        }
    };
}  // namespace IWXMVM::Types
