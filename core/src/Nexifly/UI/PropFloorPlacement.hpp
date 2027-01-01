#pragma once
#include "Components/Actors.hpp"
#include "Components/ExternalPropPath.hpp"
#include "Components/ExternalPropRenderer.hpp"
#include "Components/KeyframeManager.hpp"
#include "Nexifly/Components/PropFloor.hpp"
#include "Components/Props.hpp"
#include "Components/UndoHistory.hpp"
#include "Mod.hpp"
#include "Utilities/MathUtils.hpp"

namespace IWXMVM::UI::PropFloorPlacement
{
    namespace F = Components::PropFloor;
    constexpr int MaxGroundCopies = 8;  // one user click, five exact geometry probes per footprint

    inline std::optional<F::Box> NativeBox(const std::string& model)
    {
        if (model.empty())
            return {};
        const auto mesh = Mod::GetGameInterface()->GetModelMesh(model);
        if (!mesh)
            return {};
        F::BoundsBuilder b;
        for (const auto& surface : mesh->surfaces)
            for (const auto v : surface.positions)
                b.Add(v);
        return b.Get();
    }
    inline std::optional<F::Box> LocalBox(const Types::ActorPlacedProp& prop)
    {
        if (prop.IsImage() || !prop.baseClip.empty() || !prop.upperClip.empty())
            return {};
        if (prop.externalObj.empty())
            return NativeBox(prop.model);
        const auto film = Mod::GetGameInterface()->GetDemoInfo().path;
        return Components::ExternalPropRenderer::LocalBounds(
            Components::ExternalPropPath::Resolve(film, prop.externalObj));
    }
    inline std::optional<F::Corners> Shape(const Types::Actor& pose, const F::Box& local)
    {
        const auto& p = *pose.placedProp;
        return F::Offsets(local, MathUtils::AnglesToAxis({p.pitch, pose.yaw, p.roll}), p.scale);
    }
    inline std::optional<glm::vec3> Pick(glm::vec3 origin, glm::vec3 direction)
    {
        const float len = glm::length(direction);
        if (!F::Finite(origin) || !std::isfinite(len) || len < .001f)
            return {};
        const auto unit = direction / len;
        const auto hit = Mod::GetGameInterface()->InspectMapSurface(origin, unit);
        if (!hit || !hit->triangleHit || !std::isfinite(hit->distance) || hit->distance < 0.f || hit->distance > 8192.f)
            return {};
        const auto point = origin + unit * hit->distance;
        return F::Finite(point) ? std::optional<glm::vec3>(point) : std::nullopt;
    }
    inline F::Result OnFloor(glm::vec3 target, const F::Corners& shape, bool picked)
    {
        // Deliberately start just above the requested level, not above the whole map:
        // a failed near-floor trace is preferable to placing a prop on an upstairs ceiling.
        return F::Rest(target, shape, target.z + 16.f, picked, [](glm::vec3 start) -> std::optional<float> {
            if (const auto p = Pick(start, {0, 0, -1}))
                return p->z;
            return {};
        });
    }
    inline const char* Reason(F::Issue issue)
    {
        switch (issue)
        {
            case F::Issue::MissingFloor:
                return "No complete floor footprint on stock map triangles. Try a visible floor.";
            case F::Issue::Uneven:
                return "The footprint spans uneven surfaces or stair treads. Choose a flatter spot.";
            case F::Issue::Steep:
                return "That footprint is too steep for floor placement.";
            case F::Issue::NotPickedLevel:
                return "The picked point isn't on the floor beneath the prop. Choose a floor, not a wall.";
            default:
                return "This prop or placement has invalid bounds.";
        }
    }
    inline void Commit(Types::Actor& actor, const Types::Actor& pose, glm::vec3 position, std::uint32_t tick)
    {
        if (pose.position == position || !F::Finite(position))
            return;
        const auto label = "place " + actor.name;
        auto& history = Components::UndoHistory::Get();
        if (actor.placedProp->UsesSeparatePosition())
        {
            history.BeginGroup(label);
            Components::Props::EditPosition(actor, pose, position, tick, label);
            Components::Actors::Update(actor, false, label);
            history.EndGroup();
            return;
        }
        auto& manager = Components::KeyframeManager::Get();
        const auto& property =
            Components::Props::GetProperty(actor.placedProp->id, Components::PropLogic::Channel::Position);
        auto& track = manager.GetKeyframes(property);
        history.BeginGroup(label);
        if (track.empty())
        {
            actor.position = position;
            Components::Actors::Update(actor, false, label);
        }
        else
        {
            const auto at = std::ranges::find(track, tick, &Types::Keyframe::tick);
            if (at == track.end())
            {
                manager.AddKeyframe(property, Types::Keyframe(property, tick, Types::KeyframeValue(position)));
                manager.SortAndSaveKeyframes(track);
            }
            else
            {
                auto replacement = *at;
                replacement.value = Types::KeyframeValue(position);
                manager.ChangeKeyframes(property, {replacement}, label);
            }
        }
        history.EndGroup();
    }
}  // namespace IWXMVM::UI::PropFloorPlacement
