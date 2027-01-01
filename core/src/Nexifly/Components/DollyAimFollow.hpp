#pragma once

#include <glm/glm.hpp>
#include <cmath>
#include <cstdint>
#include <optional>

// An optional, single-camera session constraint. No persistent references to replay actors.
namespace IWXMVM::Components::DollyAimFollow
{
    struct Source
    {
        std::uint32_t actor{}, prop{}, start{}, end{}, generation{};
        std::uint64_t replay{};
        glm::vec3 origin{};
        bool separatePosition = false;
    };

    inline bool Current(const Source& source, unsigned cameras, std::uint64_t replay, std::uint32_t generation,
                        std::uint32_t actorTick)
    {
        return cameras == 1 && source.replay == replay && source.generation == generation &&
               actorTick >= source.start && actorTick < source.end;
    }

    inline bool HasDirection(const glm::vec3& view, const glm::vec3& point)
    {
        const auto length = std::hypot(double(point.x) - view.x, double(point.y) - view.y, double(point.z) - view.z);
        return std::isfinite(length) && length >= 0.0001;
    }

    // Editor thread: Set binds only a visible free-standing prop in the current scene, not an engine object.
    bool Set(std::uint32_t actor);
    void Clear();
    std::optional<std::uint32_t> GetActorId();

    // Either view consumer can ask at a timeline tick. Unavailable targets yield to the authored Dolly Aim lane.
    std::optional<glm::vec3> Point(std::uint32_t tick, unsigned cameras);
}
