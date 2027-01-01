#pragma once
#include "Components/SEModelSkin.hpp"
#include "Types/AnimationPose.hpp"
#include <unordered_map>

namespace IWXMVM::Components::ExternalMesh::Skin
{
    namespace ClipDetail
    {
        inline bool Finite(glm::vec3 p)
        {
            return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
        }
        struct Tracks
        {
            const Types::AnimationPose* pose;
            std::unordered_map<std::string_view, int> byName;
            explicit Tracks(const Types::AnimationPose* p) : pose(p)
            {
                if (!p) return;
                for (std::size_t i = 0; i < p->names.size(); ++i)
                {
                    if (p->names[i].empty()) continue;
                    auto [it, inserted] = byName.emplace(p->names[i], static_cast<int>(i));
                    if (!inserted) it->second = -1; // Ambiguous donor name: no mapping.
                }
            }
            int Index(std::string_view name) const
            {
                auto it = byName.find(name);
                if (it == byName.end() || it->second < 0) return -1;
                const auto i = static_cast<std::size_t>(it->second);
                auto usable = [i](const auto& p) {
                    if (i >= p.positions.size() || i >= p.rotations.size() || !Finite(p.positions[i])) return false;
                    const float norm = glm::dot(p.rotations[i], p.rotations[i]);
                    return std::isfinite(norm) && norm > 1.e-10f;
                };
                return usable(*pose) && (!pose->rest || usable(*pose->rest)) ? it->second : -1;
            }
            glm::mat4 Sample(int i) const
            {
                return glm::translate(glm::mat4(1), pose->positions[i]) * glm::mat4_cast(glm::normalize(pose->rotations[i]));
            }
        };

        // Preserve the target's bone axes and length. Transfer the donor's rotation *from its bind pose*
        // in common model space. Transfer translation relative to the nearest mapped, moving ancestor,
        // so a moving elbow does not stretch or translate the wrist a second time.
        inline glm::mat4 Calibrated(const Tracks& tracks, int i, int ai, const Rig::RestFrame& target,
                                    const Rig::RestFrame* anchor, const glm::mat4* anchorPose)
        {
            const auto& anim = *tracks.pose;
            const auto& rest = *anim.rest;
            const auto srcRotation = [&](int node) { return glm::normalize(anim.rotations[node]); };
            const auto srcBind = [&](int node) { return glm::normalize(rest.rotations[node]); };
            auto rotation = srcRotation(i) * glm::conjugate(srcBind(i)) * target.rotation;
            glm::vec3 position = target.position + (anim.positions[i] - rest.positions[i]);
            if (anchor)
            {
                const auto animatedAnchor = srcRotation(ai), bindAnchor = srcBind(ai);
                const auto axisMap = glm::conjugate(anchor->rotation) * bindAnchor;
                auto displacement = glm::conjugate(animatedAnchor) * (anim.positions[i] - anim.positions[ai]) -
                                    glm::conjugate(bindAnchor) * (rest.positions[i] - rest.positions[ai]);
                position = glm::conjugate(anchor->rotation) * (target.position - anchor->position) +
                           axisMap * displacement;
                rotation = glm::conjugate(animatedAnchor * glm::conjugate(bindAnchor) * anchor->rotation) * rotation;
            }
            const auto transform = glm::translate(glm::mat4(1), position) * glm::mat4_cast(glm::normalize(rotation));
            return anchorPose ? *anchorPose * transform : transform;
        }
    }

    inline Palette ClipPose(const Mesh& mesh, const Rig& rig, const Types::AnimationPose* base,
                            const Types::AnimationPose* upper)
    {
        const ClipDetail::Tracks body(base), overlay(upper);
        auto local = rig.restLocal;
        std::vector<glm::mat4> composed(local.size());
        std::vector<bool> masked(local.size());
        struct Links { std::vector<int> nearest, donor; explicit Links(std::size_t n) : nearest(n,-1), donor(n,-1) {} };
        Links lowerLinks(local.size()), upperLinks(local.size());
        for (auto j : rig.order)
        {
            const int parent = rig.parents[j];
            const auto& name = mesh.bones[j].name;
            masked[j] = name == "j_spinelower" || (parent >= 0 && masked[parent]);
            const auto parentPose = parent < 0 ? glm::mat4(1) : composed[parent];
            auto apply = [&](const ClipDetail::Tracks& src, Links& links, bool upperLayer)
            {
                if (!src.pose) return;
                const int ancestor = parent < 0 ? -1 : links.nearest[parent];
                const int i = rig.uniqueTrackName[j] ? src.Index(name) : -1;
                const bool calibrated = bool(src.pose->rest);
                const bool mapped = i >= 0 && (!calibrated || rig.worldRest[j].rigid);
                links.nearest[j] = mapped ? static_cast<int>(j) : ancestor;
                links.donor[j] = mapped ? i : -1;
                if (!mapped || (upperLayer && (!masked[j] || ancestor < 0))) return;
                const auto channels = upperLayer ? src.pose->AuthoredChannels(i) : Types::AnimationPose::KeyBoth;
                if (!channels) return; // still a usable coordinate anchor for authored descendants
                glm::mat4 candidate;
                if (calibrated)
                {
                    // A reflected or non-rigid target branch is not a quaternion frame: keep bind,
                    // do not "correct" it with guessed hand flips.
                    const auto global = ClipDetail::Calibrated(src,i,ancestor < 0 ? -1 : links.donor[ancestor],
                        rig.worldRest[j],ancestor < 0 ? nullptr : &rig.worldRest[ancestor],
                        ancestor < 0 ? nullptr : &composed[ancestor]);
                    candidate = glm::inverse(parentPose) * global;
                }
                else
                {
                    // Legacy sampled poses with no rest metadata: retain existing same-rig behavior.
                    const int p = parent < 0 ? -1 : links.donor[parent];
                    if (p < 0 && ancestor >= 0)
                    {
                        // An imported rig may insert a helper the sampled clip doesn't name.
                        // Keep its transform; express the child's motion from the last matched
                        // ancestor under the current mixed body, not the donor's world origin.
                        candidate = glm::inverse(parentPose) * composed[ancestor] *
                                    glm::inverse(src.Sample(links.donor[ancestor])) * src.Sample(i);
                    }
                    else
                        candidate = glm::inverse(p < 0 ? parentPose : src.Sample(p)) * src.Sample(i);
                }
                if (channels & Types::AnimationPose::KeyRotation)
                    for (int axis = 0; axis < 3; ++axis) local[j][axis] = candidate[axis];
                if (channels & Types::AnimationPose::KeyTranslation)
                    local[j][3] = candidate[3];
            };
            apply(body,lowerLinks,false);
            apply(overlay,upperLinks,true);
            composed[j] = parentPose * local[j];
        }
        return Evaluate(rig, local);
    }
}
