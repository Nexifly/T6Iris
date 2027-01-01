#include "StdInclude.hpp"
#include "Props.hpp"
#include "Nexifly/Components/PropAssemblyScene.hpp"
#include "Nexifly/Components/RushStockGroup.hpp"
#include "Nexifly/Components/VectorAxisMigration.hpp"

#include "Actors.hpp"
#include "Events.hpp"
#include "KeyframeManager.hpp"
#include "Playback.hpp"
#include "UndoHistory.hpp"

namespace IWXMVM::Components::Props
{
    namespace
    {
        std::atomic<std::shared_ptr<const AllKeys>> keysNow;
        std::atomic<std::shared_ptr<const std::set<std::uint32_t>>> keyedNow;
        std::mutex stageMutex;
        std::string stageMap;
        std::vector<MatchObject> stageObjects;
        std::uint32_t nextStageObject = 1;
        constexpr std::size_t STAGE_LIMIT = 24;

        std::mutex heldMutex;
        std::vector<HeldPose> heldPoses;
        std::mutex movesMutex;
        std::vector<KeyedMove> keyedMoves;

        std::mutex previewMutex;
        std::optional<Preview> preview;
        std::uint64_t previewFrame = 0;
        std::atomic<std::uint64_t> frame = 0;

        std::optional<Types::KeyframeablePropertyType> FindProperty(std::uint32_t prop, PropLogic::Channel channel)
        {
            return RuntimeProperties::FindById(PropLogic::GetPropertyId(prop, channel));
        }
    }  // namespace

    bool SetMatchStage(std::string map)
    {
        std::lock_guard lock(stageMutex);
        if (map == stageMap)
            return false;
        stageMap = std::move(map);
        stageObjects.clear();
        return !stageMap.empty();
    }

    bool HasMatchStage()
    {
        std::lock_guard lock(stageMutex);
        return !stageMap.empty();
    }

    std::vector<MatchObject> GetMatchObjects()
    {
        std::lock_guard lock(stageMutex);
        return stageObjects;
    }

    std::uint32_t AddMatchObject(MatchObject object)
    {
        std::lock_guard lock(stageMutex);
        if (stageMap.empty() || object.models.empty() || stageObjects.size() >= STAGE_LIMIT)
            return 0;
        object.id = nextStageObject++;
        stageObjects.push_back(std::move(object));
        return stageObjects.back().id;
    }

    void EditMatchObject(const MatchObject& object)
    {
        std::lock_guard lock(stageMutex);
        const auto found = std::ranges::find(stageObjects, object.id, &MatchObject::id);
        if (found == stageObjects.end())
            return;
        if (!found->placeAtCrosshair && !object.placeAtCrosshair)
            found->position = object.position;
        found->angles = object.angles;
        found->scale = object.scale;
        if (object.placeAtCrosshair)
            found->placeAtCrosshair = true;
    }

    void RemoveMatchObject(std::uint32_t id)
    {
        std::lock_guard lock(stageMutex);
        std::erase_if(stageObjects, [id](const MatchObject& object) { return object.id == id; });
    }

    void PositionMatchObject(std::uint32_t id, glm::vec3 position)
    {
        std::lock_guard lock(stageMutex);
        const auto found = std::ranges::find(stageObjects, id, &MatchObject::id);
        if (found == stageObjects.end() || !found->placeAtCrosshair)
            return;
        found->position = position;
        found->placeAtCrosshair = false;
    }

    void PublishHeldPoses(std::vector<HeldPose> poses)
    {
        std::lock_guard lock(heldMutex);
        heldPoses.swap(poses);
    }

    std::optional<HeldPose> GetHeldPose(std::uint32_t actor, std::size_t slot, std::uint32_t generation,
                                       std::uint32_t actorTick, std::uint32_t timelineTick)
    {
        std::lock_guard lock(heldMutex);
        for (const auto& pose : heldPoses)
            if (pose.actor == actor && pose.slot == slot && pose.generation == generation &&
                pose.actorTick == actorTick && pose.timelineTick == timelineTick)
                return pose;
        return std::nullopt;
    }

    void Initialize()
    {
        keysNow = std::make_shared<const AllKeys>();
        keyedNow = std::make_shared<const std::set<std::uint32_t>>();

        Events::RegisterListener(EventType::OnFrame, [] {
            ++frame;
            auto& keyframeManager = KeyframeManager::Get();
            auto all = std::make_shared<AllKeys>();
            for (const auto& actor : Actors::GetActors())
            {
                if (!actor.placedProp)
                    continue;
                PropLogic::Keys keys;
                auto any = false;
                for (std::size_t i = 0; i < PropLogic::ALL_CHANNELS.size(); ++i)
                {
                    const auto type = FindProperty(actor.placedProp->id, PropLogic::ALL_CHANNELS[i]);
                    if (!type || !keyframeManager.HasProperty(*type))
                        continue;
                    keys[i] = keyframeManager.GetKeyframes(keyframeManager.GetProperty(*type));
                    any = any || !keys[i].empty();
                }
                if (any)
                    all->emplace(actor.placedProp->id, std::move(keys));
            }
            keysNow = std::move(all);

            auto keyed = std::make_shared<std::set<std::uint32_t>>();
            for (const auto type : RuntimeProperties::GetAll())
            {
                if (!RuntimeProperties::IsProp(type) || !keyframeManager.HasProperty(type) ||
                    keyframeManager.GetKeyframes(keyframeManager.GetProperty(type)).empty())
                    continue;
                if (const auto prop = PropLogic::ParseProp(RuntimeProperties::Find(type)->id))
                    keyed->insert(*prop);
            }
            keyedNow = std::move(keyed);
        });

        // a key added on a timeline row without keys takes the prop's value
        KeyframeManager::Get().AddUnkeyedValues(
            [](Types::KeyframeablePropertyType type) -> std::optional<Types::KeyframeValue> {
                const auto description = RuntimeProperties::Find(type);
                if (!description || !RuntimeProperties::IsProp(type))
                    return std::nullopt;
                for (const auto& actor : Actors::GetActors())
                {
                    if (!actor.placedProp)
                        continue;
                    for (const auto channel : PropLogic::ALL_CHANNELS)
                        if (PropLogic::Applies(*actor.placedProp, channel) &&
                            PropLogic::GetPropertyId(actor.placedProp->id, channel) == description->id)
                            return PropLogic::GetValue(actor, channel);
                }
                return std::nullopt;
            });
    }

    const Types::KeyframeableProperty& GetProperty(std::uint32_t prop, PropLogic::Channel channel)
    {
        return KeyframeManager::Get().AddProperty(RuntimeProperties::Register(PropLogic::Describe(prop, channel)));
    }

    std::shared_ptr<const AllKeys> GetKeys()
    {
        return keysNow.load();
    }

    std::shared_ptr<const std::set<std::uint32_t>> GetKeyed()
    {
        return keyedNow.load();
    }

    void CopyKeys(std::uint32_t from, std::uint32_t to, glm::vec3 offset)
    {
        PutKeys(to, TakeKeys(from), 0, offset);
    }

    KeyCopy TakeKeys(std::uint32_t prop)
    {
        auto& keyframeManager = KeyframeManager::Get();
        KeyCopy copy;
        for (const auto channel : PropLogic::ALL_CHANNELS)
        {
            const auto type = FindProperty(prop, channel);
            if (!type || !keyframeManager.HasProperty(*type))
                continue;
            const auto& keys = keyframeManager.GetKeyframes(keyframeManager.GetProperty(*type));
            if (!keys.empty())
                copy.emplace_back(channel, keys);
        }
        return copy;
    }

    void PutKeys(std::uint32_t prop, const KeyCopy& keys, std::int64_t ticks, glm::vec3 offset)
    {
        auto& keyframeManager = KeyframeManager::Get();
        for (const auto& [channel, channelKeys] : keys)
        {
            if (channelKeys.empty())
                continue;
            const auto& property = GetProperty(prop, channel);
            std::vector<Types::Keyframe> copies;
            copies.reserve(channelKeys.size());
            for (const auto& key : channelKeys)
                copies.push_back(PropLogic::CopyKey(key, property, channel, ticks, offset));
            keyframeManager.AddKeyframes(property, std::move(copies));
            keyframeManager.SortAndSaveKeyframes(keyframeManager.GetKeyframes(property));
        }
    }

    std::vector<Types::KeyframeablePropertyType> GetKeyedProperties(std::uint32_t prop)
    {
        auto& keyframeManager = KeyframeManager::Get();
        std::vector<Types::KeyframeablePropertyType> properties;
        for (const auto channel : PropLogic::ALL_CHANNELS)
        {
            const auto type = FindProperty(prop, channel);
            if (type && keyframeManager.HasProperty(*type) &&
                !keyframeManager.GetKeyframes(keyframeManager.GetProperty(*type)).empty())
                properties.push_back(*type);
        }
        return properties;
    }

    Types::Actor WithKeyedPlacement(const Types::Actor& actor, std::uint32_t tick)
    {
        const auto keys = GetKeys();
        if (!actor.placedProp || !keys)
            return actor;
        const auto found = keys->find(actor.placedProp->id);
        return found == keys->end() ? actor : PropLogic::ApplyKeys(actor, found->second, tick);
    }

    PropLogic::Keys ReadKeys(std::uint32_t prop)
    {
        auto& manager = KeyframeManager::Get();
        PropLogic::Keys keys;
        for (std::size_t i = 0; i < PropLogic::ALL_CHANNELS.size(); ++i)
        {
            const auto type = FindProperty(prop, PropLogic::ALL_CHANNELS[i]);
            if (type && manager.HasProperty(*type))
                keys[i] = manager.GetKeyframes(manager.GetProperty(*type));
        }
        return keys;
    }

    Types::Actor WithKeyedPlacementNow(const Types::Actor& actor, std::uint32_t tick)
    {
        return actor.placedProp ? PropLogic::ApplyKeys(actor, ReadKeys(actor.placedProp->id), tick) : actor;
    }

    bool MixedTransformKeys(const Types::ActorPlacedProp& prop)
    {
        using Channel = PropLogic::Channel;
        auto& manager = KeyframeManager::Get();
        const auto has = [&](Channel channel) {
            const auto type = FindProperty(prop.id, channel);
            return type && manager.HasProperty(*type) && !manager.GetKeyframes(manager.GetProperty(*type)).empty();
        };
        const bool position = prop.UsesSeparatePosition()
            ? std::ranges::any_of(PropLogic::POSITION_AXES, has) : has(Channel::Position);
        if (!prop.UsesSeparatePosition())
            return GetKeyedProperties(prop.id).size() == 1;  // legacy behavior, including image props
        return position != has(Channel::Turn);
    }

    static void ChangePositionKey(const Types::KeyframeableProperty& property, std::uint32_t tick,
                                  const Types::KeyframeValue& value, const std::string& label)
    {
        auto& manager = KeyframeManager::Get();
        auto& keys = manager.GetKeyframes(property);
        if (keys.empty()) return;
        const auto at = std::ranges::find(keys, tick, &Types::Keyframe::tick);
        if (at == keys.end())
        {
            manager.AddKeyframe(property, Types::Keyframe(property, tick, value));
            manager.SortAndSaveKeyframes(keys);
        }
        else
        {
            auto replacement = *at;
            replacement.value = value;
            manager.ChangeKeyframes(property, {replacement}, label);
        }
    }

    void EditPosition(Types::Actor& actor, const Types::Actor& evaluated, glm::vec3 position,
                      std::uint32_t tick, const std::string& label)
    {
        if (!actor.placedProp || position == evaluated.position ||
            !std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) return;
        auto& manager = KeyframeManager::Get();
        const auto edit = [&](PropLogic::Channel channel, Types::KeyframeValue value) {
            const auto& property = GetProperty(actor.placedProp->id, channel);
            if (manager.GetKeyframes(property).empty()) PropLogic::SetValue(actor, channel, value);
            else ChangePositionKey(property, tick, value, label);
        };
        if (!actor.placedProp->UsesSeparatePosition())
            edit(PropLogic::Channel::Position, position);
        else
            for (int axis = 0; axis < 3; ++axis)
                if (position[axis] != evaluated.position[axis])
                    edit(PropLogic::POSITION_AXES[axis], position[axis]);
    }

    bool IsInactivePositionProperty(Types::KeyframeablePropertyType type)
    {
        const auto* description = RuntimeProperties::Find(type);
        if (!description || !RuntimeProperties::IsProp(type)) return false;
        const auto propId = PropLogic::ParseProp(description->id);
        if (!propId) return false;
        const auto channel = std::ranges::find_if(PropLogic::ALL_CHANNELS, [&](auto each) {
            return PropLogic::GetPropertyId(*propId, each) == description->id;
        });
        if (channel == PropLogic::ALL_CHANNELS.end() ||
            (*channel != PropLogic::Channel::Position && !PropLogic::PositionAxis(*channel))) return false;
        for (const auto& actor : Actors::GetActors())
            if (actor.placedProp && actor.placedProp->id == *propId)
                return !PropLogic::Applies(*actor.placedProp, *channel);
        return false;
    }

    bool SeparatePosition(const Types::Actor& actor)
    {
        if (!actor.placedProp || !actor.placedProp->SupportsSeparatePosition() ||
            actor.placedProp->UsesSeparatePosition()) return false;
        auto& manager = KeyframeManager::Get();
        if (manager.AreKeyframesBeingModified()) return false;
        const auto id = actor.placedProp->id;
        const auto& legacy = GetProperty(id, PropLogic::Channel::Position);
        const std::array destinations{
            &GetProperty(id, PropLogic::Channel::PositionX), &GetProperty(id, PropLogic::Channel::PositionY),
            &GetProperty(id, PropLogic::Channel::PositionZ)};
        if (std::ranges::any_of(destinations, [&](const auto* axis) { return !manager.GetKeyframes(*axis).empty(); }))
            return false;

        auto split = VectorAxisMigration::Split(manager.GetKeyframes(legacy), destinations);
        if (!split) return false;
        auto changed = actor;
        changed.placedProp->separatePosition = true;
        const auto label = "separate position XYZ of " + actor.name;
        auto& history = UndoHistory::Get();
        history.BeginGroup(label);
        for (std::size_t i = 0; i < destinations.size(); ++i)
            if (!(*split)[i].empty())
            {
                const auto& axis = *destinations[i];
                manager.AddKeyframes(axis, std::move((*split)[i]));
                manager.SortAndSaveKeyframes(manager.GetKeyframes(axis));
            }
        manager.ClearKeyframes(legacy);
        Actors::Update(changed, false, label);
        history.EndGroup();
        return true;
    }

    Types::Actor EvaluateStockPart(const Types::Actor& actor, const std::vector<Types::Actor>& scene,
                                   std::uint32_t tick, std::uint32_t keysTick)
    {
        return PropAssemblyScene::Evaluate(actor, scene, tick, keysTick, WithKeyedPlacement);
    }

    Types::Actor EvaluateStockPartNow(const Types::Actor& actor, const std::vector<Types::Actor>& scene,
                                      std::uint32_t tick, std::uint32_t keysTick)
    {
        return PropAssemblyScene::Evaluate(actor, scene, tick, keysTick, WithKeyedPlacementNow);
    }

    const char* ReparentStockInPlace(Types::Actor& child, const std::vector<Types::Actor>& scene,
                                     std::optional<std::uint32_t> next, std::uint32_t tick, std::uint32_t keysTick)
    {
        if (const auto reason = RushStockGroup::ReparentUnavailable(child, scene, next))
            return reason;
        return PropAssemblyScene::Reparent(child, scene, next, tick, keysTick, WithKeyedPlacementNow,
                                           [](std::uint32_t id) { return !GetKeyedProperties(id).empty(); });
    }

    bool MoveTo(Types::Actor& actor, const Types::Actor& placed, const std::string& step)
    {
        if (!actor.placedProp || !placed.placedProp)
            return false;
        const auto before = actor;
        const auto all = GetKeys();
        const auto found = all ? all->find(actor.placedProp->id) : AllKeys::const_iterator{};
        const auto keyed = [&](PropLogic::Channel channel) {
            return all && found != all->end() && !found->second[static_cast<std::size_t>(channel)].empty();
        };
        // (what it moved from: where its keys have it at the playhead)
        const auto from = WithKeyedPlacement(actor, Playback::GetTimelineTick());
        KeyedMove move{.actor = actor.id, .step = step};
        for (const auto channel : PropLogic::TRANSFORM_CHANNELS)
        {
            const auto value = PropLogic::GetValue(placed, channel);
            if (value.vector3 == PropLogic::GetValue(from, channel).vector3)
                continue;
            if (channel == PropLogic::Channel::Position && actor.placedProp->UsesSeparatePosition())
            {
                for (int axis = 0; axis < 3; ++axis)
                    if (value.vector3[axis] != from.position[axis])
                    {
                        if (keyed(PropLogic::POSITION_AXES[axis])) move.axes[axis] = value.vector3[axis];
                        else actor.position[axis] = value.vector3[axis];
                    }
            }
            else if (keyed(channel))
                (channel == PropLogic::Channel::Position ? move.position : move.turn) = value.vector3;
            else
                PropLogic::SetValue(actor, channel, value);
        }
        if (move.position || move.turn || std::ranges::any_of(move.axes, [](const auto& axis) { return axis.has_value(); }))
        {
            std::lock_guard lock(movesMutex);
            keyedMoves.push_back(std::move(move));
        }
        return actor != before;
    }

    std::vector<KeyedMove> TakeKeyedMoves()
    {
        std::lock_guard lock(movesMutex);
        return std::exchange(keyedMoves, {});
    }

    std::optional<std::uint32_t> FindActor(Types::KeyframeablePropertyType type)
    {
        const auto description = RuntimeProperties::Find(type);
        if (!description || !RuntimeProperties::IsProp(type))
            return std::nullopt;
        for (const auto& actor : Actors::GetActors())
        {
            if (!actor.placedProp)
                continue;
            for (const auto channel : PropLogic::ALL_CHANNELS)
                if (PropLogic::Applies(*actor.placedProp, channel) &&
                    PropLogic::GetPropertyId(actor.placedProp->id, channel) == description->id)
                    return actor.id;
        }
        return std::nullopt;
    }

    std::optional<std::string> GetName(Types::KeyframeablePropertyType type)
    {
        const auto description = RuntimeProperties::Find(type);
        const auto id = FindActor(type);
        const auto actor = id ? Actors::GetActor(*id) : std::nullopt;
        if (!actor)
            return std::nullopt;
        for (const auto channel : PropLogic::ALL_CHANNELS)
            if (PropLogic::GetPropertyId(actor->placedProp->id, channel) == description->id)
                return std::format("{}: {}", actor->name, PropLogic::GetChannelName(channel));
        return std::nullopt;
    }

    void ClearKeys(std::uint32_t prop)
    {
        auto& keyframeManager = KeyframeManager::Get();
        for (const auto channel : PropLogic::ALL_CHANNELS)
        {
            const auto type = FindProperty(prop, channel);
            if (type && keyframeManager.HasProperty(*type))
                keyframeManager.ClearKeyframes(keyframeManager.GetProperty(*type));
        }
    }

    void SetPreview(const Preview& shown)
    {
        std::lock_guard lock(previewMutex);
        preview = shown;
        previewFrame = frame;
    }

    std::optional<Preview> GetPreview()
    {
        std::lock_guard lock(previewMutex);
        if (!preview || frame > previewFrame + 1)
            return std::nullopt;
        return preview;
    }

    namespace
    {
        std::optional<EffectPreview> effectPreview;
        std::uint64_t effectPreviewFrame = 0;
    }  // namespace

    void SetEffectPreview(const EffectPreview& shown)
    {
        std::lock_guard lock(previewMutex);
        effectPreview = shown;
        effectPreviewFrame = frame;
    }

    std::optional<EffectPreview> GetEffectPreview()
    {
        std::lock_guard lock(previewMutex);
        if (!effectPreview || frame > effectPreviewFrame + 1)
            return std::nullopt;
        return effectPreview;
    }

    namespace
    {
        std::mutex animationPreviewMutex;
        std::string animationPreview;
        std::uint64_t animationPreviewFrame = 0;
    }  // namespace

    void SetAnimationPreview(const std::string& animation)
    {
        std::lock_guard lock(animationPreviewMutex);
        animationPreview = animation;
        animationPreviewFrame = frame;
    }

    std::optional<std::string> GetAnimationPreview()
    {
        std::lock_guard lock(animationPreviewMutex);
        if (animationPreview.empty() || frame > animationPreviewFrame + 1)
            return std::nullopt;
        return animationPreview;
    }
}  // namespace IWXMVM::Components::Props
