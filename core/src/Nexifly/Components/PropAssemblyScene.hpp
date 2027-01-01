#pragma once
#include "Components/ActorLogic.hpp"
#include "PropAssemblyMotion.hpp"
#include "StockAssemblyGraph.hpp"
#include "Utilities/MathUtils.hpp"

namespace IWXMVM::Components::PropAssemblyScene
{
    // The renderer supplies its immutable per-frame key snapshot; an edit supplies the live
    // main-thread sampler. Neither this solver nor its tests need a running game or a UI.
    using Sampler = Types::Actor (*)(const Types::Actor&, std::uint32_t);
    using HasKeys = bool (*)(std::uint32_t);

    inline std::vector<StockAssemblyGraph::Item> Describe(const std::vector<Types::Actor>& scene)
    {
        std::vector<StockAssemblyGraph::Item> result(scene.size());
        for (std::size_t i = 0; i < scene.size(); ++i)
        {
            const auto& p = scene[i].placedProp;
            if (!p || !p->replacesMapProp)
                continue;
            const auto& source = *p->replacesMapProp;
            result[i] = {StockAssemblyGraph::StockKey{source.world, source.index}, source.parentIndex,
                         source.originalPose.has_value() && !p->IsImage() && p->externalObj.empty()};
        }
        return result;
    }

    namespace Detail
    {
        using AssemblyPose = PropAssemblyMotion::Pose;
        inline AssemblyPose GetAssemblyPose(const Types::Actor& a)
        {
            const auto& p = *a.placedProp;
            return {a.position, MathUtils::AnglesToAxis({p.pitch, a.yaw, p.roll}), p.scale};
        }

        struct Binding
        {
            AssemblyPose original, current;
            bool hidden;
            std::uint32_t rootActor;
        };
        inline std::optional<Binding> FindBinding(const Types::Actor& child, std::uint32_t index,
                                                  const std::vector<Types::Actor>& scene, std::uint32_t tick,
                                                  std::uint32_t keysTick, Sampler sample)
        {
            const auto& source = *child.placedProp->replacesMapProp;
            if (source.world.empty() || index == source.index)
                return {};
            // Common one-level link: only scan the scene; no graph allocation when it is not necessary.
            const Types::Actor* direct = nullptr;
            std::size_t selfMatches = 0;
            for (const auto& a : scene)
            {
                const auto& p = a.placedProp;
                if (!p || !p->replacesMapProp)
                    continue;
                const auto& id = *p->replacesMapProp;
                if (id.world != source.world)
                    continue;
                if (id.index == source.index)
                {
                    // Draw index alone does not identify an authored scene row. Editor
                    // callers may hold a selection snapshot across an undo or scene swap.
                    if (++selfMatches > 1 || a.id != child.id || p->id != child.placedProp->id ||
                        !id.Matches(source) || id.originalPose != source.originalPose)
                        return {};
                }
                if (id.index == index)
                {
                    if (direct)
                        return {};
                    direct = &a;
                }
            }
            if (!direct || selfMatches != 1)
                return {};
            auto read = [&](const Types::Actor& parent) -> std::optional<Binding> {
                const auto& p = *parent.placedProp;
                const auto& id = *p.replacesMapProp;
                if (!id.originalPose || p.IsImage() || !p.externalObj.empty() || tick < p.start || tick >= p.end)
                    return {};
                const auto sampled = sample(parent, keysTick);
                const auto& rest = *id.originalPose;
                Binding b{{id.position, MathUtils::AnglesToAxis(rest.angles), rest.scale},
                          GetAssemblyPose(sampled),
                          sampled.hidden, parent.id};
                return PropAssemblyMotion::Valid(b.original) && PropAssemblyMotion::Valid(b.current)
                           ? std::optional<Binding>{b}
                           : std::nullopt;
            };
            if (!direct->placedProp->replacesMapProp->parentIndex)
                return read(*direct);
            const auto items = Describe(scene);
            const auto chain = StockAssemblyGraph::Index(items).Walk({source.world, source.index}, index);
            if (chain.end != StockAssemblyGraph::End::Root)
                return {};
            std::optional<Binding> resolved;
            for (auto i = chain.items.rbegin(); i != chain.items.rend(); ++i)
            {
                auto own = read(scene[*i]);
                if (!own)
                    return {};
                if (resolved)
                {
                    // Each recorded base is in original map world space. Apply the immediately
                    // higher part's original-to-evaluated delta once, never all deltas again.
                    const auto world = PropAssemblyMotion::Remap(own->current, resolved->original, resolved->current);
                    if (!world)
                        return {};
                    own->current = *world;
                    own->hidden = own->hidden || resolved->hidden;
                    own->rootActor = resolved->rootActor;
                }
                resolved = *own;
            }
            return resolved;
        }

        inline void StoreAssemblyPose(Types::Actor& a, const AssemblyPose& p)
        {
            auto& prop = *a.placedProp;
            const auto before = glm::vec3(prop.pitch, a.yaw, prop.roll);
            if (MathUtils::AnglesToAxis(before) != p.axes)
            {
                const auto angle = MathUtils::NearestAngles(p.axes, before);
                prop.pitch = angle.x;
                a.yaw = angle.y;
                prop.roll = angle.z;
            }
            a.position = p.position;
            prop.scale = p.scale;
        }
    }  // namespace Detail

    inline Types::Actor Evaluate(const Types::Actor& actor, const std::vector<Types::Actor>& scene, std::uint32_t tick,
                                 std::uint32_t keysTick, Sampler sample)
    {
        using namespace Detail;
        auto result = sample(actor, keysTick);
        if (!result.placedProp)
            return result;
        const auto& prop = *result.placedProp;
        const auto& source = prop.replacesMapProp;
        if (!source || !source->parentIndex || prop.IsImage() || !prop.externalObj.empty())
            return result;
        const auto parent = FindBinding(result, *source->parentIndex, scene, tick, keysTick, sample);
        if (!parent)
            return result;
        // Visibility and placement are separate: an in-memory pose copy or layout
        // keeps the same world location even when an ancestor is temporarily hidden.
        result.hidden = result.hidden || parent->hidden;
        if (const auto world =
                     PropAssemblyMotion::Remap(GetAssemblyPose(result), parent->original, parent->current))
            StoreAssemblyPose(result, *world);
        return result;
    }

    // Pick only an existing, fully bound assembly. No new pin link or native
    // instance claim is created by choosing a root for the existing move gizmo.
    inline std::optional<std::uint32_t> MoveRoot(const Types::Actor& clicked,
                                                  const std::vector<Types::Actor>& scene, std::uint32_t tick,
                                                  std::uint32_t keysTick, Sampler sample)
    {
        if (!clicked.placedProp) return {};
        const auto& p = *clicked.placedProp;
        if (!p.replacesMapProp || !p.replacesMapProp->parentIndex || p.IsImage() || !p.externalObj.empty() ||
            clicked.hidden || tick < p.start || tick >= p.end)
            return {};
        // This is selection, not a reparent draft. A same-ID scene restore must
        // not take a right-click on the previous attachment to another owner.
        const auto witness = std::ranges::find(scene, clicked.id, &Types::Actor::id);
        if (witness == scene.end() || *witness != clicked ||
            std::ranges::count(scene, clicked.id, &Types::Actor::id) != 1)
            return {};
        const auto sampled = sample(clicked, keysTick);
        if (sampled.hidden || !PropAssemblyMotion::Valid(Detail::GetAssemblyPose(sampled)))
            return {};
        const auto binding = Detail::FindBinding(sampled, *p.replacesMapProp->parentIndex, scene, tick, keysTick, sample);
        if (!binding || binding->hidden || !binding->rootActor ||
            std::ranges::count(scene, binding->rootActor, &Types::Actor::id) != 1)
            return {};
        const auto root = std::ranges::find(scene, binding->rootActor, &Types::Actor::id);
        if (root == scene.end() || root->movement == Types::ActorMovement::Attached)
            return {};  // this kind does not expose a move gizmo
        return root->id;
    }

    // A snapshot owns its presentation, not the source's map-instance claim or motion tracks.
    // The supplied pose is already evaluated in world space; native Add allocates new editor IDs.
    inline Types::Actor DetachedCopy(Types::Actor pose)
    {
        pose.id = 0;
        if (pose.placedProp)
        {
            pose.placedProp->id = 0;
            pose.placedProp->replacesMapProp.reset();
        }
        return pose;
    }

    // Timeline bars copy authored motion, not a sampled pose. A root/unlinked prop's
    // keys still apply after dropping its native identity. A linked child's parent
    // motion cannot be detached without baking the whole range into world space.
    inline std::optional<Types::Actor> PrepareTimelineBarCopy(Types::Actor source)
    {
        if (!source.placedProp) return source;
        const auto& stock = source.placedProp->replacesMapProp;
        if (stock && stock->parentIndex) return std::nullopt;
        return DetachedCopy(std::move(source));
    }

    // Freeze the same parent binding for drawing the handles and converting this frame's edit.
    // The native key writer consumes authored coordinates, never the composed world transform.
    struct GizmoFrame
    {
        glm::vec3 position, turn;
        float scale;
        std::optional<Detail::Binding> parent;
    };

    inline std::optional<GizmoFrame> MakeGizmoFrame(const Types::Actor& sampled,
                                                     const std::vector<Types::Actor>& scene, std::uint32_t tick,
                                                     std::uint32_t keysTick, Sampler sample)
    {
        if (!sampled.placedProp)
            return {};
        const auto& p = *sampled.placedProp;
        GizmoFrame frame{sampled.position, {p.pitch, sampled.yaw, p.roll}, p.scale, {}};
        if (!p.replacesMapProp || !p.replacesMapProp->parentIndex)
            return frame;
        if (p.IsImage() || !p.externalObj.empty() || sampled.hidden || tick < p.start || tick >= p.end)
            return {};
        frame.parent = Detail::FindBinding(sampled, *p.replacesMapProp->parentIndex, scene, tick, keysTick, sample);
        if (!frame.parent || frame.parent->hidden)
            return {};
        const auto authored = Detail::GetAssemblyPose(sampled);
        const auto world = PropAssemblyMotion::Remap(authored, frame.parent->original, frame.parent->current);
        if (!world)
            return {};
        frame.position = world->position;
        frame.scale = world->scale;
        if (world->axes != authored.axes)
            frame.turn = MathUtils::NearestAngles(world->axes, frame.turn);
        return frame;
    }

    // The current rotation center in the same world frame the handles draw in.
    inline std::optional<glm::vec3> GizmoPivot(const GizmoFrame& frame, const Types::Actor& sampled)
    {
        if (!sampled.placedProp || sampled.placedProp->IsImage())
            return {};
        const auto local = sampled.placedProp->rotationPivot;
        if (local == glm::vec3(0.0f) || !Types::ActorPlacedProp::ValidGizmoPivot(local) ||
            !std::isfinite(frame.scale) || frame.scale <= 0.f)
            return {};
        const auto pivot = frame.position + MathUtils::AnglesToAxis(frame.turn) * (local * frame.scale);
        return std::isfinite(pivot.x) && std::isfinite(pivot.y) && std::isfinite(pivot.z)
            ? std::optional{pivot} : std::nullopt;
    }

    // Compensate for rotation by moving the origin, never moving the held point or changing scale.
    inline std::optional<glm::vec3> OriginForGizmoTurn(const GizmoFrame& frame, const Types::Actor& sampled,
                                                      glm::vec3 worldPivot, glm::vec3 turn)
    {
        if (turn == frame.turn)
            return frame.position;
        const auto origin = worldPivot - MathUtils::AnglesToAxis(turn) *
            (sampled.placedProp->rotationPivot * frame.scale);
        return std::isfinite(origin.x) && std::isfinite(origin.y) && std::isfinite(origin.z)
            ? std::optional{origin} : std::nullopt;
    }


    // Apply only the channel the handle actually moved. A translation must not author rotation
    // (or vice versa), including across Euler wraps and under rotated/scaled grandparents.
    inline bool ApplyGizmo(const GizmoFrame& frame, glm::vec3 position, glm::vec3 turn, Types::Actor& sampled)
    {
        const bool moving = position != frame.position, turning = turn != frame.turn;
        if ((!moving && !turning) || !sampled.placedProp)
            return false;
        for (int i = 0; i < 3; ++i)
            if (!std::isfinite(position[i]) || !std::isfinite(turn[i]))
                return false;
        if (frame.parent)
        {
            const auto& p = *frame.parent;
            auto edited = Detail::AssemblyPose{position, MathUtils::AnglesToAxis(turn), 1.f};
            const auto local = PropAssemblyMotion::Remap(edited, p.current, p.original);
            if (!local)
                return false;
            if (moving)
                position = local->position;
            if (turning && p.current.axes != p.original.axes)
                turn = MathUtils::NearestAngles(local->axes,
                            {sampled.placedProp->pitch, sampled.yaw, sampled.placedProp->roll});
        }
        if (moving)
            sampled.position = position;
        if (turning)
        {
            sampled.placedProp->pitch = turn.x;
            sampled.yaw = turn.y;
            sampled.placedProp->roll = turn.z;
        }
        return true;
    }


    // Resolve a clicked world-space point back into this part's authored coordinate system.
    // Takes a placement already sampled at keysTick, just as the subsequent editor move does.
    inline std::optional<glm::vec3> PositionForWorldHit(const Types::Actor& sampled, glm::vec3 point,
                                                        const std::vector<Types::Actor>& scene, std::uint32_t tick,
                                                        std::uint32_t keysTick, Sampler sample)
    {
        if (!sampled.placedProp || !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
            return {};
        const auto& p = *sampled.placedProp;
        if (!p.replacesMapProp || !p.replacesMapProp->parentIndex)
            return point;
        if (p.IsImage() || !p.externalObj.empty() || sampled.hidden || tick < p.start || tick >= p.end)
            return {};
        const auto parent = Detail::FindBinding(sampled, *p.replacesMapProp->parentIndex, scene, tick, keysTick, sample);
        if (!parent || parent->hidden)
            return {};
        auto pose = Detail::GetAssemblyPose(sampled);
        const auto displayed = PropAssemblyMotion::Remap(pose, parent->original, parent->current);
        if (!displayed)
            return {};
        if (point == displayed->position)
            return sampled.position; // An unchanged world position must not write a key through roundoff.
        auto moved = *displayed;
        moved.position = point;
        const auto authored = PropAssemblyMotion::Remap(moved, parent->current, parent->original);
        return authored ? std::optional{authored->position} : std::nullopt;
    }

    inline const char* Reparent(Types::Actor& child, const std::vector<Types::Actor>& scene,
                                std::optional<std::uint32_t> next, std::uint32_t tick, std::uint32_t keysTick,
                                Sampler sample, HasKeys hasKeys)
    {
        using namespace Detail;
        auto& p = child.placedProp;
        if (!p || !p->replacesMapProp || p->IsImage() || !p->externalObj.empty())
            return "Only a stock model can be linked to a stock assembly.";
        auto& source = *p->replacesMapProp;
        if (source.parentIndex == next)
            return nullptr;
        if (tick < p->start || tick >= p->end || child.hidden)
            return "Choose a tick where this part is visible.";
        if (hasKeys(p->id))
            return "This part has motion keys. Its binding was left unchanged.";
        std::optional<AssemblyPose> placement = GetAssemblyPose(child);
        if (source.parentIndex)
        {
            const auto old = FindBinding(child, *source.parentIndex, scene, tick, keysTick, sample);
            if (!old || old->hidden)
                return "The old parent is unavailable at this tick.";
            placement = PropAssemblyMotion::Remap(*placement, old->original, old->current);
        }
        if (placement && next)
        {
            const auto target = FindBinding(child, *next, scene, tick, keysTick, sample);
            if (!target || target->hidden)
                return "Choose a visible parent with a complete, unique, cycle-free chain at this tick.";
            placement = PropAssemblyMotion::Remap(*placement, target->current, target->original);
        }
        if (!placement || !PropAssemblyMotion::Valid(*placement) || placement->scale < ActorLogic::MIN_PROP_SCALE ||
            placement->scale > ActorLogic::MAX_PROP_SCALE)
            return "Keeping this pose would exceed the supported transform range.";
        StoreAssemblyPose(child, *placement);
        source.parentIndex = next;  // written with base pose in the same native scene undo
        return nullptr;
    }
}  // namespace IWXMVM::Components::PropAssemblyScene
