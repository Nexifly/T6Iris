#include "StdInclude.hpp"
#include "DollyCamera.hpp"

#include "Mod.hpp"
#include "Components/Rewinding.hpp"
#include "Components/Playback.hpp"
#include "Components/Actors.hpp"
#include "Nexifly/Components/DollyAimFollow.hpp"
#include "Components/FrozenSpans.hpp"
#include "Components/Props.hpp"
#include "Events.hpp"

namespace IWXMVM::Components
{
    namespace DollyAimFollow
    {
        namespace
        {
            std::atomic<std::shared_ptr<const Source>> target;
            std::atomic<std::uint64_t> replay{0};
            // Optional frozen actor tick, plus one to reserve zero. Read Playback's editor state on its own thread.
            std::atomic<std::uint64_t> frozenClock{0};

            std::shared_ptr<const Source> Snapshot(std::uint32_t id, std::uint32_t generation, std::uint64_t epoch)
            {
                const auto actor = Actors::GetActor(id);
                if (!actor || actor->hidden || !actor->placedProp || actor->movement == Types::ActorMovement::Attached)
                    return {};
                const auto& prop = *actor->placedProp;
                if (prop.id == 0 || prop.replacesMapProp || prop.IsImage() || prop.end <= prop.start ||
                    (prop.model.empty() && prop.externalObj.empty()))
                    return {};
                return std::make_shared<const Source>(
                    Source{id, prop.id, prop.start, prop.end, generation, epoch, actor->position,
                           prop.UsesSeparatePosition()});
            }

            bool InScene()
            {
                const auto game = Mod::GetGameInterface();
                return game && game->GetGameState() == Types::GameState::InDemo && !Actors::IsSceneLoadPending();
            }

            void ResetReplay()
            {
                ++replay;
                Clear();
                frozenClock.store(0);
            }

            void Refresh()
            {
                auto before = target.load();
                if (!before)
                    return;
                const auto frozen = Playback::GetFrozenTick();
                frozenClock.store(frozen ? std::uint64_t(*frozen) + 1 : 0);
                const auto epoch = replay.load();
                if (before->replay != epoch || !InScene() || KeyframeManager::Get().GetCameraCount() != 1)
                {
                    target.compare_exchange_strong(before, {});
                    return;
                }
                const auto generation = Actors::GetGeneration();
                if (before->generation == generation)
                    return;
                auto after = Snapshot(before->actor, generation, epoch);
                // A retained scene row can be repurposed with a new native prop. Never inherit its motion track.
                if (after && after->prop != before->prop)
                    after.reset();
                // A concurrently edited scene must not publish a target from a different actor snapshot.
                if (generation != Actors::GetGeneration() || epoch != replay.load())
                    return;
                // Hidden or deleted props no longer drive the camera; no matching by names, so no rebinding.
                target.compare_exchange_strong(before, std::move(after));
            }
        }

        bool Set(std::uint32_t id)
        {
            if (!InScene() || KeyframeManager::Get().GetCameraCount() != 1)
                return false;
            const auto epoch = replay.load();
            const auto generation = Actors::GetGeneration();
            auto expected = target.load();
            auto next = Snapshot(id, generation, epoch);
            if (!next || !InScene() || epoch != replay.load() || generation != Actors::GetGeneration())
                return false;
            if (!Current(*next, 1, epoch, generation, Playback::GetActorTick()))
                return false;
            const auto frozen = Playback::GetFrozenTick();
            frozenClock.store(frozen ? std::uint64_t(*frozen) + 1 : 0);
            return target.compare_exchange_strong(expected, std::move(next)) && epoch == replay.load();
        }

        void Clear()
        {
            target.store(nullptr);
        }

        std::optional<std::uint32_t> GetActorId()
        {
            const auto current = target.load();
            return current && current->replay == replay.load() ? std::optional(current->actor) : std::nullopt;
        }

        std::optional<glm::vec3> Point(std::uint32_t tick, unsigned cameras)
        {
            const auto current = target.load();
            if (!current)
                return {};
            const auto frozen = frozenClock.load();
            const auto actorTick = FrozenSpans::ToActors(*Playback::GetFrozenSpans(), tick,
                frozen ? std::optional(static_cast<std::uint32_t>(frozen - 1)) : std::nullopt);
            if (!Current(*current, cameras, replay.load(), Actors::GetGeneration(), actorTick))
                return {};
            auto origin = current->origin;
            if (const auto keys = Props::GetKeys())
                if (const auto found = keys->find(current->prop); found != keys->end())
                    // The prop's lifespan runs on actor time; its placement keys run on the editor clock.
                    origin = PropLogic::EvaluatePosition(origin, current->separatePosition, found->second, tick);
            if (target.load() != current || !Current(*current, cameras, replay.load(), Actors::GetGeneration(), actorTick))
                return {};
            return origin;
        }
    }

    void DollyCamera::Initialize()
    {
        Events::RegisterListener(EventType::PreDemoLoad, DollyAimFollow::ResetReplay);
        Events::RegisterListener(EventType::PostDemoLoad, DollyAimFollow::ResetReplay);
        Events::RegisterListener(EventType::OnFrame, DollyAimFollow::Refresh);
    }

    void DollyCamera::Update()
    {
        if (Rewinding::IsRewinding() )
            return;

        const auto tick = Playback::GetTimelineTick();
        // (the camera the cuts have playing at this tick, else the edited camera's path)
        const auto value = KeyframeManager::Get().EvaluateCampath(tick);
        if (!value)
            return;

        // (looking at its target when the dolly has one: the angles of the nodes otherwise)
        auto pose = *value;
        KeyframeManager::Get().ApplyDollyAim(pose, tick);

        this->GetPosition() = pose.position;
        this->GetRotation() = pose.rotation;
        this->GetFov() = pose.fov;
    }
}  // namespace IWXMVM::Components
