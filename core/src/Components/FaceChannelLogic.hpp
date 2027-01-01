#pragma once
#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <vector>
#include <string_view>

namespace IWXMVM::FaceChannelLogic
{
    // Facial transform channels; a camera/attachment marker alone is not an animated face.
    inline constexpr std::array<std::string_view, 14> Prefixes = {
        "j_brow", "j_cheek", "j_eye", "j_jaw", "j_levator", "j_lip", "j_mouth",
        "j_nose", "j_chin", "j_tongue", "j_teeth", "tag_eye", "j_forehead", "j_bridge"};

    constexpr bool IsChannel(std::string_view bone)
    {
        // BO2 campaign lids, as stored by CampaignModels. Do not accept arbitrary tarsal names.
        if (bone == "j_tarsal_le" || bone == "j_tarsal_ri")
            return true;
        for (const auto prefix : Prefixes)
            if (bone.starts_with(prefix))
                return true;
        return false;
    }

    constexpr bool IsDeformChannel(std::string_view bone)
    {
        return !bone.starts_with("tag_") && IsChannel(bone);
    }

    template<class Names> constexpr bool HasDeformChannel(const Names& names)
    {
        for (const auto& name : names)
            if (IsDeformChannel(name))
                return true;
        return false;
    }

    enum class RigMatch { NoFace, NoSharedJoint, Allowed };

    // Only the campaign pack supplies clip joint names. Native multiplayer faces
    // keep the existing face-rig check when no clip channel list is available.
    class ClipRigIndex
    {
    public:
        template<class Names> void Record(const std::string& clip, const Names& tracks)
        {
            auto& joints = byClip[clip];
            joints.clear();
            for (const auto& track : tracks)
                if (IsDeformChannel(track))
                    joints.emplace_back(track);
            std::sort(joints.begin(), joints.end());
            joints.erase(std::unique(joints.begin(), joints.end()), joints.end());
        }

        bool KnowsChannels(std::string_view clip) const
        {
            return byClip.contains(clip);
        }

        template<class Names> bool AllowsPlayback(std::string_view clip, const Names& actualRig) const
        {
            // Old/native faces have no authoritative per-clip channel inventory.
            // Do not reinterpret them; a known campaign clip must match the object drawn now.
            return !KnowsChannels(clip) || Match(clip, actualRig) == RigMatch::Allowed;
        }

        template<class Names> RigMatch Match(std::string_view clip, const Names& rig) const
        {
            const auto found = byClip.find(clip);
            bool hasFace = false;
            for (const std::string_view bone : rig)
            {
                if (!IsDeformChannel(bone))
                    continue;
                hasFace = true;
                if (found == byClip.end() || std::binary_search(found->second.begin(), found->second.end(), bone))
                    return RigMatch::Allowed;
            }
            return hasFace ? RigMatch::NoSharedJoint : RigMatch::NoFace;
        }

    private:
        std::map<std::string, std::vector<std::string>, std::less<>> byClip;
    };

    template<class Names> constexpr bool ExclusivelyFace(const Names& names)
    {
        bool deform = false;
        for (const auto& name : names)
        {
            if (!IsChannel(name))
                return false;
            deform |= IsDeformChannel(name);
        }
        return deform;
    }
}
