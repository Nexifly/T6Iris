#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>
#include <glm/glm.hpp>

namespace IWXMVM::UI::ScatterGuide
{
    constexpr std::size_t MaxKnots = 32;
    constexpr std::size_t MaxBrushMarks = 8;
    inline bool Finite(glm::vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

    // Only accept an exact surface triangle facing sufficiently upward, unobstructed by a model.
    // A bounds-only surface estimate is not a point the user actually drew.
    inline std::optional<glm::vec3> FloorPoint(glm::vec3 eye, glm::vec3 ray, bool exact, float distance,
                                                glm::vec3 face, std::optional<float> blockingModel)
    {
        const float rayLength = glm::length(ray), normalLength = glm::length(face);
        if (!exact || !Finite(eye) || !std::isfinite(rayLength) || rayLength < 1e-5f ||
            !std::isfinite(normalLength) || normalLength < 1e-5f || face.z < .35f * normalLength ||
            !std::isfinite(distance) || distance <= 0.f || distance > 8192.f ||
            (blockingModel && (!std::isfinite(*blockingModel) || *blockingModel <= distance + .01f)))
            return {};
        const auto p = eye + (ray / rayLength) * distance;
        return Finite(p) ? std::optional(p) : std::nullopt;
    }

    enum class Append { Added, TooClose, Full, Invalid };
    struct Draft
    {
        std::vector<glm::vec3> knots;
        std::optional<std::uint32_t> owner;
        std::uint32_t loadedEpoch = 0;
        int lastFrame = -1;
        bool drawing = false;
        bool foliage = false;
        float brushSpacing = 32.f;

        std::size_t Capacity() const { return foliage ? MaxBrushMarks : MaxKnots; }
        void SetFoliage(bool use)
        {
            if (foliage != use)
            {
                knots.clear(); // a loaded layout/path does not prove individually clicked floors
                drawing = false;
                foliage = use;
            }
        }

        void Visit(std::uint32_t id, std::uint32_t epoch, int frame)
        {
            if (owner != id || epoch != loadedEpoch)
            {
                knots.clear();
                drawing = false;
                owner = id;
                loadedEpoch = epoch;
            }
            if (lastFrame < frame - 1) drawing = false;
            lastFrame = frame;
        }
        bool Visible(std::optional<std::uint32_t> id, std::uint32_t epoch, int frame) const
        {
            return id && id == owner && epoch == loadedEpoch && lastFrame >= 0 &&
                   lastFrame <= frame && lastFrame >= frame - 1;
        }
        Append Add(glm::vec3 p)
        {
            if (!Finite(p)) return Append::Invalid;
            if (knots.size() >= Capacity()) return Append::Full;
            if (foliage)
            {
                if (!std::isfinite(brushSpacing) || brushSpacing < 1.f || brushSpacing > 4096.f)
                    return Append::Invalid;
                for (const auto previous : knots)
                    if (glm::distance(glm::vec2(p), glm::vec2(previous)) < brushSpacing)
                        return Append::TooClose;
            }
            // A pure vertical/duplicate edge has no useful ground tangent.
            if (!knots.empty() && glm::length(glm::vec2(p - knots.back())) < .25f) return Append::TooClose;
            knots.push_back(p);
            return Append::Added;
        }
    };
    inline Draft draft; // editor render thread only; never serialized into the replay
    inline std::atomic<std::uint32_t> demoEpoch{0};
} // namespace IWXMVM::UI::ScatterGuide
