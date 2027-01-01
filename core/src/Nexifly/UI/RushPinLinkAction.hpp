#pragma once
#include "Nexifly/Components/RushPinLinks.hpp"
#include "Nexifly/Components/LinkedStockOffset.hpp"
#include "Components/Actors.hpp"
#include "Components/Props.hpp"
#include "Components/Playback.hpp"
#include "Components/CaptureManager.hpp"
#include "Components/UndoHistory.hpp"
#include "Mod.hpp"
#include "UI/Toasts.hpp"
#include <limits>

namespace IWXMVM::UI::RushPinLinkAction
{
    namespace Pin = Components::RushPinLinks;
    inline Pin::Pose PoseOf(glm::vec3 p, glm::vec3 a, float scale)
    {
        return {{p.x,p.y,p.z}, {a.x,a.y,a.z}, scale};
    }
    inline Pin::Pose SavedRest(const Types::BakedPropSource& s)
    {
        return s.originalPose ? PoseOf(s.position,s.originalPose->angles,s.originalPose->scale) :
                                PoseOf(s.position,{},std::numeric_limits<float>::quiet_NaN());
    }

    // No scene or suggested identities survive the click. Prepare every edit on a
    // private snapshot and let the normal scene Undo group own the completed batch.
    inline void LinkPickedPins(std::uint32_t bodyId)
    {
        auto* game = Mod::GetGameInterface();
        const auto ready = [&] {
            return game && game->GetGameState() == Types::GameState::InDemo &&
                   Components::Playback::IsPaused() && !game->IsDemoSeeking() &&
                   !Components::CaptureManager::Get().IsCapturing();
        };
        if (!ready()) { Toasts::Show("Pause the replay before linking pins."); return; }
        const auto film = game->GetDemoInfo().path;
        if (film.empty()) { Toasts::Show("Replay unavailable. No links changed."); return; }
        const auto frame = Components::Playback::GetTimelineTick();
        const auto tick = Components::Playback::TimelineToActorTick(frame);
        const auto scene = Components::Actors::GetActors();
        std::vector<Pin::Candidate> picked;
        std::vector<std::size_t> owners;
        for (std::size_t i = 0; i < scene.size(); ++i) {
            const auto& a = scene[i]; const auto& p = a.placedProp;
            if (!p || !p->replacesMapProp) continue;
            const auto& s = *p->replacesMapProp;
            const auto rest = SavedRest(s);
            picked.push_back({a.id,s.index,s.world,s.model,rest,s.parentIndex,
                !a.hidden && p->model == s.model && !p->IsImage() && p->externalObj.empty() &&
                tick >= p->start && tick < p->end &&
                (a.id == bodyId || Pin::Matches(PoseOf(a.position,{p->pitch,a.yaw,p->roll},p->scale),rest))});
            owners.push_back(i);
        }
        const auto verify = [&](const Pin::Candidate& c) {
            const auto& p = *scene[owners[static_cast<std::size_t>(&c-picked.data())]].placedProp;
            if (!Components::Props::GetKeyedProperties(p.id).empty()) return false;
            const auto& s = *p.replacesMapProp;
            // Existing supported resolver checks the exact world, live index, original
            // model and origin. Also compare live native angles/scale to saved rest.
            const auto pose = game->GetOriginalMapPropPose(s);
            return pose && Pin::Matches(PoseOf(s.position,pose->angles,pose->scale),c.rest);
        };
        const auto result = Pin::Resolve(picked,bodyId,verify);
        if (result.error) { Toasts::Show(result.error); return; }
        const auto body = std::ranges::find(picked,bodyId,&Pin::Candidate::actorId);
        if (body == picked.end()) return;
        std::vector<Types::Actor> edits;
        for (std::size_t n = 0; n < result.count; ++n) {
            auto a = scene[owners[result.pins[n]]];
            if (a.placedProp->replacesMapProp->parentIndex == body->drawId) continue;
            if (const auto* why = Components::Props::ReparentStockInPlace(a,scene,body->drawId,tick,frame)) {
                Toasts::Show(why); return;
            }
            // Explicit "follow" uses the stock spacing even when the body already moved.
            // Validate the newly formed chain on the scratch copy; never commit a partial group.
            if (const auto* why = Components::LinkedStockOffset::UseMapOffset(
                    a, scene, tick, frame, Components::Props::WithKeyedPlacementNow,
                    [](std::uint32_t id) { return !Components::Props::GetKeyedProperties(id).empty(); },
                    [&](const Types::BakedPropSource& source) {
                        const auto pose = game->GetOriginalMapPropPose(source);
                        return pose && Pin::Matches(PoseOf(source.position,pose->angles,pose->scale),SavedRest(source));
                    })) {
                Toasts::Show(why); return;
            }
            edits.push_back(std::move(a));
        }
        if (edits.empty()) { Toasts::Show("These pins are already linked."); return; }
        if (!ready() || game->GetDemoInfo().path != film || Components::Playback::GetTimelineTick() != frame ||
            Components::Actors::GetActors() != scene) {
            Toasts::Show("The replay or selection changed. No links changed."); return;
        }
        // Recheck native identity after preparation, before any write.
        if (!verify(*body)) { Toasts::Show("Stock body changed. No links changed."); return; }
        for (std::size_t n = 0; n < result.count; ++n)
            if (!verify(picked[result.pins[n]])) { Toasts::Show("A stock pin changed. No links changed."); return; }
        auto& undo = Components::UndoHistory::Get();
        undo.BeginGroup("Link ground pins");
        for (const auto& a : edits) Components::Actors::Update(a,false,"Link ground pin");
        undo.EndGroup();
        Toasts::Show(std::format("{} ground pins linked.",edits.size()),true);
    }
}

