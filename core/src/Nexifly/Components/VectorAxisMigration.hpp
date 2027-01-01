#pragma once
#include "Components/KeyframeLogic.hpp"
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <vector>

namespace IWXMVM::Components::VectorAxisMigration
{
    // Translation only. A rotation requires unwrap
    // before splitting. Campath CameraData is intentionally not a supported input.
    using Keys = std::vector<Types::Keyframe>;
    using Axes = std::array<Keys, 3>;
    using Property = Types::KeyframeableProperty;
    using Type = Types::KeyframeValueType;

    inline constexpr std::size_t MaxVectorKeys = 16384;

    inline std::optional<Axes> Split(std::span<const Types::Keyframe> source,
                                     const std::array<const Property*, 3>& destinations)
    {
        if (source.size() > MaxVectorKeys)
            return std::nullopt;
        for (std::size_t axis = 0; axis < destinations.size(); ++axis)
        {
            if (!destinations[axis] || destinations[axis]->valueType != Type::FloatingPoint)
                return std::nullopt;
            for (std::size_t previous = 0; previous < axis; ++previous)
                if (destinations[axis]->type == destinations[previous]->type)
                    return std::nullopt;
        }
        for (std::size_t i = 0; i < source.size(); ++i)
        {
            const auto& key = source[i];
            if (key.property.get().valueType != Type::Vector3 ||
                key.property.get().type != source.front().property.get().type ||
                (i > 0 && source[i - 1].tick >= key.tick) ||
                !std::isfinite(key.easeIn) || !std::isfinite(key.easeOut))
                return std::nullopt;
            const auto validHandle = [](const auto& h) {
                return !h.set || (std::isfinite(h.influence) && std::isfinite(h.slope[0]) &&
                    std::isfinite(h.slope[1]) && std::isfinite(h.slope[2]));
            };
            if (!validHandle(key.handleIn) || !validHandle(key.handleOut))
                return std::nullopt;
            const auto v = key.value.vector3;
            if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
                return std::nullopt;
        }

        Axes tracks;
        for (std::size_t axis = 0; axis < destinations.size(); ++axis)
        {
            auto& keys = tracks[axis];
            keys.reserve(source.size());
            for (const auto& key : source)
            {
                const float value = key.value.vector3[static_cast<glm::length_t>(axis)];
                auto& copy = keys.emplace_back(*destinations[axis], key.tick, Types::KeyframeValue(value));
                copy.interpolation = key.interpolation;
                copy.easeIn = key.easeIn;
                copy.easeOut = key.easeOut;
                copy.autoEaseIn = key.autoEaseIn;
                copy.autoEaseOut = key.autoEaseOut;
                const auto transfer = [axis](const auto& from, auto& to) {
                    to.set = from.set;
                    to.influence = from.influence;
                    to.slope[0] = from.slope[axis];
                };
                transfer(key.handleIn, copy.handleIn);
                transfer(key.handleOut, copy.handleOut);
            }
        }
        return tracks;
    }

    inline glm::vec3 Evaluate(glm::vec3 basePosition, const Axes& tracks, double tick)
    {
        for (std::size_t axis = 0; axis < tracks.size(); ++axis)
            if (!tracks[axis].empty())
                basePosition[static_cast<glm::length_t>(axis)] =
                    KeyframeLogic::Evaluate(Type::FloatingPoint, tracks[axis], tick).floatingPoint;
        return basePosition;
    }
}
