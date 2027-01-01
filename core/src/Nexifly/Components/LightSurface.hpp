#pragma once
#include <cmath>
#include <optional>
#include <glm/glm.hpp>

namespace IWXMVM::Components::LightSurface
{
    struct Mount
    {
        glm::vec3 position;
        glm::vec3 forward;
    };

    inline bool Finite(glm::vec3 v)
    {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }

    // Use the clicked side of the actual face (including two-sided glass), not the model pivot or camera direction.
    inline glm::vec3 FaceNormal(glm::vec3 edgeA, glm::vec3 edgeB, glm::vec3 ray)
    {
        const auto face = glm::cross(edgeA, edgeB);
        const float length = glm::length(face);
        if (!std::isfinite(length) || length <= 1.e-8f || !Finite(ray))
            return {};
        return (glm::dot(face, ray) > 0.f ? -face : face) / length;
    }

    inline std::optional<Mount> AtHit(glm::vec3 origin, glm::vec3 direction, float distance, glm::vec3 face)
    {
        const auto d = glm::length(direction);
        const auto n = glm::length(face);
        if (!Finite(origin) || !std::isfinite(d) || d < 1.e-5f || !std::isfinite(n) || n < 1.e-5f ||
            !std::isfinite(distance) || distance <= 0.f || distance > 8192.f)
            return {};
        const auto ray = direction / d;
        const auto outward = (glm::dot(face, ray) > 0.f ? -face : face) / n;
        // One editor unit clears the fixture face. A spotlight points away from that face (down for ceiling lights).
        const auto position = origin + ray * distance + outward;
        return Finite(position) ? std::optional<Mount>({position, outward}) : std::nullopt;
    }
}
