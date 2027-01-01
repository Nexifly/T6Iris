#include "StdInclude.hpp"
#include <charconv>
#include <ranges>
#include "PropLogic.hpp"

#include "KeyframeLogic.hpp"
#include "ActorLogic.hpp"

namespace IWXMVM::Components::PropLogic
{
    namespace
    {
        constexpr std::array<std::string_view, ALL_CHANNELS.size()> CHANNEL_KEYS =
            {"position", "turn", "image-opacity", "position-x", "position-y", "position-z"};
        constexpr std::array<std::string_view, ALL_CHANNELS.size()> CHANNEL_NAMES =
            {"Position", "Turn", "Opacity", "Position X", "Position Y", "Position Z"};
        // the graph's range for a position: the campaign's levels go well past the multiplayer maps'
        constexpr float MAX_POSITION = 131072.0f;
        constexpr std::string_view PREFIX = "prop/";

        std::size_t IndexOf(Channel channel)
        {
            return static_cast<std::size_t>(channel);
        }

        // an angle moved by whole turns to be as near another as it can be (190 for -170 to be near 170)
        float Nearest(float angle, float to)
        {
            return to + std::remainder(angle - to, 360.0f);
        }

        glm::vec3 Nearest(glm::vec3 turn, glm::vec3 to)
        {
            return {Nearest(turn.x, to.x), Nearest(turn.y, to.y), Nearest(turn.z, to.z)};
        }

        std::string Lower(std::string_view text)
        {
            std::string lower(text);
            std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return std::tolower(c); });
            return lower;
        }
    }  // namespace

    std::string GetPropertyId(std::uint32_t prop, Channel channel)
    {
        return std::format("prop/{}/{}", prop, CHANNEL_KEYS[IndexOf(channel)]);
    }

    std::string_view GetChannelName(Channel channel)
    {
        return CHANNEL_NAMES[IndexOf(channel)];
    }

    std::optional<std::uint32_t> ParseProp(std::string_view propertyId)
    {
        if (!propertyId.starts_with(PREFIX))
            return std::nullopt;
        const auto digits = propertyId.substr(PREFIX.size());
        std::uint32_t prop = 0;
        const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), prop);
        if (error != std::errc{} || end == digits.data() || end == digits.data() + digits.size() || *end != '/')
            return std::nullopt;
        return prop;
    }

    RuntimeProperties::Description Describe(std::uint32_t prop, Channel channel)
    {
        RuntimeProperties::Description description;
        description.id = GetPropertyId(prop, channel);
        description.name = std::format("Prop {}: {}", prop, CHANNEL_NAMES[IndexOf(channel)]);
        if (channel == Channel::ImageOpacity)
            return description; // scalar in [0, 1]
        if (PositionAxis(channel))
        {
            description.min = -MAX_POSITION;
            description.max = MAX_POSITION;
            return description;
        }
        description.valueType = Types::KeyframeValueType::Vector3;
        if (channel == Channel::Position)
        {
            description.min = -MAX_POSITION;
            description.max = MAX_POSITION;
            description.valueNames = {"X", "Y", "Z"};
        }
        else
        {
            description.min = -360.0f;
            description.max = 360.0f;
            description.valueNames = {"Pitch", "Yaw", "Roll"};
        }
        return description;
    }

    Types::KeyframeValue GetValue(const Types::Actor& actor, Channel channel)
    {
        if (const auto axis = PositionAxis(channel))
            return actor.position[*axis];
        if (channel == Channel::ImageOpacity)
            return actor.placedProp && Applies(*actor.placedProp, channel) ? actor.placedProp->imageOpacity : 1.0f;
        if (!actor.placedProp)
            return glm::vec3(0.0f);
        if (channel == Channel::Position)
            return actor.position;
        return glm::vec3(actor.placedProp->pitch, actor.yaw, actor.placedProp->roll);
    }

    void SetValue(Types::Actor& actor, Channel channel, const Types::KeyframeValue& value)
    {
        if (!actor.placedProp || !Applies(*actor.placedProp, channel))
            return;
        if (channel == Channel::ImageOpacity)
        {
            if (std::isfinite(value.floatingPoint))
                actor.placedProp->imageOpacity = std::clamp(value.floatingPoint, 0.0f, 1.0f);
            return;
        }
        if (const auto axis = PositionAxis(channel))
        {
            if (std::isfinite(value.floatingPoint)) actor.position[*axis] = value.floatingPoint;
            return;
        }
        if (channel == Channel::Position)
        {
            actor.position = value.vector3;
            return;
        }
        actor.placedProp->pitch = value.vector3.x;
        actor.yaw = value.vector3.y;
        actor.placedProp->roll = value.vector3.z;
    }

    Types::Keyframe CopyKey(const Types::Keyframe& key, const Types::KeyframeableProperty& destination,
                            Channel channel, std::int64_t ticks, glm::vec3 offset)
    {
        const auto tick = static_cast<std::int64_t>(key.tick);
        const auto shift = std::clamp(ticks, -tick, std::int64_t{UINT32_MAX} - tick);
        auto value = key.value;
        if (const auto axis = PositionAxis(channel))
            value.floatingPoint += offset[*axis];
        else if (channel == Channel::Position)
            value.vector3 += offset;
        Types::Keyframe copy(destination, static_cast<std::uint32_t>(tick + shift), value);
        copy.interpolation = key.interpolation;
        copy.easeIn = key.easeIn;
        copy.easeOut = key.easeOut;
        copy.handleIn = key.handleIn;
        copy.handleOut = key.handleOut;
        return copy;
    }

    std::uint32_t MakeId(const std::vector<Types::Actor>& scene, const std::set<std::uint32_t>& keyed)
    {
        std::uint32_t id = keyed.empty() ? 0 : *keyed.rbegin();
        for (const auto& actor : scene)
            if (actor.placedProp)
                id = std::max(id, actor.placedProp->id);
        return id + 1;
    }

    AxisSamples PreparePositionSamples(const Keys& keys)
    {
        AxisSamples samples;
        for (std::size_t axis = 0; axis < samples.size(); ++axis)
            samples[axis] = KeyframeLogic::GetValues(keys[IndexOf(POSITION_AXES[axis])], 0, false);
        return samples;
    }

    glm::vec3 EvaluateSeparatePosition(glm::vec3 base, const Keys& keys, double tick, const AxisSamples* prepared)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            const auto& track = keys[IndexOf(POSITION_AXES[axis])];
            if (track.empty()) continue;
            const auto v = prepared ? KeyframeLogic::Evaluate(track, prepared->at(axis), tick, true, 0)
                                    : KeyframeLogic::Evaluate(track, 0, false, tick);
            if (std::isfinite(v)) base[axis] = v;
        }
        return base;
    }

    glm::vec3 EvaluatePosition(glm::vec3 base, bool separate, const Keys& keys, double tick)
    {
        if (separate)
            return EvaluateSeparatePosition(base, keys, tick);
        const auto& position = keys[IndexOf(Channel::Position)];
        return position.empty() ? base : KeyframeLogic::Evaluate(Types::KeyframeValueType::Vector3, position, tick).vector3;
    }

    Types::Actor ApplyKeys(Types::Actor actor, const Keys& keys, double tick)
    {
        if (actor.placedProp)
            actor.position = EvaluatePosition(actor.position, actor.placedProp->UsesSeparatePosition(), keys, tick);
        if (const auto& turn = keys[IndexOf(Channel::Turn)]; !turn.empty())
            SetValue(actor, Channel::Turn,
                     KeyframeLogic::Evaluate(Types::KeyframeValueType::Vector3, UnwrapTurn(turn), tick));
        if (actor.placedProp && Applies(*actor.placedProp, Channel::ImageOpacity))
            if (const auto& opacity = keys[IndexOf(Channel::ImageOpacity)]; !opacity.empty())
                SetValue(actor, Channel::ImageOpacity,
                         KeyframeLogic::Evaluate(Types::KeyframeValueType::FloatingPoint, opacity, tick));
        return actor;
    }

    Keys MakeHingeSwing(const Types::Actor& pose, glm::vec2 hinge, float degrees, std::uint32_t start,
                       std::uint32_t end, const Types::KeyframeableProperty& position,
                       const Types::KeyframeableProperty& turn)
    {
        Keys keys;
        if (!pose.placedProp || end <= start || !std::isfinite(degrees) || degrees == 0.0f ||
            std::abs(degrees) > 180.0f || !std::isfinite(hinge.x) || !std::isfinite(hinge.y))
            return keys;

        const auto duration = end - start;
        const auto segments = std::min(duration, std::max(4u, static_cast<unsigned>(std::ceil(std::abs(degrees) / 3.0f))));
        const glm::vec2 offset = glm::vec2(pose.position) - hinge;
        const auto startTurn = GetValue(pose, Channel::Turn).vector3;
        for (std::uint32_t sample = 0; sample <= segments; ++sample)
        {
            const auto tick = start + static_cast<std::uint32_t>(std::uint64_t{duration} * sample / segments);
            const auto fraction = static_cast<float>(tick - start) / static_cast<float>(duration);
            const auto swing = degrees * fraction * fraction * (3.0f - 2.0f * fraction);
            const auto radians = glm::radians(swing);
            const auto cosine = std::cos(radians);
            const auto sine = std::sin(radians);
            const glm::vec2 xy = hinge + glm::vec2(offset.x * cosine - offset.y * sine,
                                                  offset.x * sine + offset.y * cosine);

            auto& positionKey = keys[0].emplace_back(position, tick, Types::KeyframeValue(glm::vec3(xy, pose.position.z)));
            auto& turnKey = keys[1].emplace_back(turn, tick,
                Types::KeyframeValue(startTurn + glm::vec3(0.0f, swing, 0.0f)));
            positionKey.interpolation = Types::KeyInterpolation::Linear;
            turnKey.interpolation = Types::KeyInterpolation::Linear;
        }
        return keys;
    }

    std::vector<Types::Keyframe> UnwrapTurn(std::vector<Types::Keyframe> keys)
    {
        for (std::size_t i = 1; i < keys.size(); ++i)
            keys[i].value.vector3 = Nearest(keys[i].value.vector3, keys[i - 1].value.vector3);
        return keys;
    }

    glm::vec3 GetTurnForKey(const std::vector<Types::Keyframe>& keys, std::uint32_t tick, glm::vec3 turn)
    {
        const auto unwrapped = UnwrapTurn(keys);
        const auto before = std::ranges::find_if(unwrapped | std::views::reverse,
                                                 [&](const Types::Keyframe& key) { return key.tick < tick; });
        const auto after = std::ranges::find_if(unwrapped, [&](const Types::Keyframe& key) { return key.tick > tick; });
        if (before != std::ranges::end(unwrapped | std::views::reverse))
            return Nearest(turn, before->value.vector3);
        if (after != unwrapped.end())
            return Nearest(turn, after->value.vector3);
        return {std::remainder(turn.x, 360.0f), std::remainder(turn.y, 360.0f), std::remainder(turn.z, 360.0f)};
    }

    std::string_view GetGroupName(Group group)
    {
        switch (group)
        {
            case Group::Map:
                return "This map's";
            case Group::Props:
                return "Props";
            case Group::Vehicles:
                return "Vehicles";
            case Group::Foliage:
                return "Foliage";
            case Group::Destructibles:
                return "Destructibles";
            case Group::Weapons:
                return "Weapons";
            case Group::GameModes:
                return "Game modes";
            case Group::Other:
                return "Other";
        }
        return "";
    }

    std::string_view GetGroupKey(Group group)
    {
        constexpr std::array<std::string_view, ALL_GROUPS.size()> KEYS = {
            "map", "props", "vehicles", "foliage", "destructibles", "weapons", "gamemodes", "other"};
        return KEYS[static_cast<std::size_t>(group)];
    }

    bool IsListed(std::string_view model)
    {
        const auto name = Lower(model);
        if (name.empty() || name.find("viewmodel") != std::string::npos ||
            name.find("viewhands") != std::string::npos || name.starts_with("c_"))
            return false;
        // (a model named by a hash, which the game keeps for one with no name of its own)
        const bool hashed = name.size() >= 6 && std::ranges::all_of(name, [](char c) {
                                return std::isdigit(static_cast<unsigned char>(c)) || (c >= 'a' && c <= 'f');
                            });
        return !hashed;
    }

    Group GetKind(std::string_view model)
    {
        const auto name = Lower(model);
        if (name.starts_with("t5_veh") || name.starts_with("veh"))
            return Group::Vehicles;
        if (name.starts_with("dest_"))
            return Group::Destructibles;
        if (name.starts_with("t5_weapon") || name.starts_with("weapon_"))
            return Group::Weapons;

        constexpr std::array<std::string_view, 15> foliage{
            "foliage", "tree", "trees", "ivy", "vine", "vines", "bush", "bushes",
            "shrub", "shrubs", "grass", "fern", "plant", "plants", "hedgerow"};
        for (const auto part : std::string_view(name) | std::views::split('_'))
        {
            const std::string_view token(part.begin(), part.end());
            if (std::ranges::find(foliage, token) != foliage.end())
                return Group::Foliage;
        }
        if (name.starts_with("p_"))
            return Group::Props;
        if (name.starts_with("mp_"))
            return Group::GameModes;
        return Group::Other;
    }

    std::vector<std::string> GetShown(const std::vector<std::string>& models, const std::vector<std::string>& mapModels,
                                      Group group, std::string_view search)
    {
        std::vector<std::string> words;
        {
            std::string word;
            for (const auto c : std::string(search) + " ")
            {
                if (c != ' ')
                    word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                else if (!word.empty())
                    words.push_back(std::exchange(word, {}));
            }
        }
        std::vector<std::string> shown;
        for (const auto& model : models)
        {
            if (!IsListed(model))
                continue;
            if (!words.empty())
            {
                const auto asset = Lower(model);
                const auto label = Lower(ActorLogic::GetPropBaseName(model));
                if (std::ranges::all_of(words, [&](const std::string& word) {
                        return asset.find(word) != std::string::npos || label.find(word) != std::string::npos;
                    }))
                    shown.push_back(model);
                continue;
            }
            const bool inGroup =
                group == Group::Map ? std::ranges::binary_search(mapModels, model) : GetKind(model) == group;
            if (inGroup)
                shown.push_back(model);
        }
        return shown;
    }

    std::array<std::size_t, ALL_GROUPS.size()> CountGroups(const std::vector<std::string>& models,
                                                           const std::vector<std::string>& mapModels)
    {
        std::array<std::size_t, ALL_GROUPS.size()> counts{};
        for (const auto& model : models)
        {
            if (!IsListed(model))
                continue;
            if (std::ranges::binary_search(mapModels, model))
                ++counts[static_cast<std::size_t>(Group::Map)];
            ++counts[static_cast<std::size_t>(GetKind(model))];
        }
        return counts;
    }
}  // namespace IWXMVM::Components::PropLogic
