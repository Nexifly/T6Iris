#pragma once
#include <cmath>
#include <optional>
#include <glm/glm.hpp>

namespace IWXMVM::Components::PropAssemblyMotion
{
    // Coordinates of an authored part, or of its stock parent before and after edits.
    struct Pose
    {
        glm::vec3 position;
        glm::mat3 axes;
        float scale;
    };

    inline bool Valid(const Pose& p)
    {
        if (!std::isfinite(p.scale) || p.scale <= 0.f)
            return false;
        for (int i = 0; i < 3; ++i)
        {
            if (!std::isfinite(p.position[i]))
                return false;
            for (int j = 0; j < 3; ++j)
                if (!std::isfinite(p.axes[i][j]))
                    return false;
        }
        return true;
    }

    // Move the child through the same rigid motion (plus uniform scale) as its parent.
    // Parent axes come from AnglesToAxis and are orthonormal. Swapping from/to computes
    // the inverse: this is how a new bind keeps the child's displayed world placement.
    inline std::optional<Pose> Remap(const Pose& child, const Pose& from, const Pose& to)
    {
        if (!Valid(child) || !Valid(from) || !Valid(to))
            return {};
        Pose out = child;
        if (from.axes == to.axes && from.scale == to.scale)
            out.position += to.position - from.position;
        else
        {
            const float ratio = to.scale / from.scale;
            const glm::mat3 rotation = from.axes == to.axes ? glm::mat3(1.f) : to.axes * glm::transpose(from.axes);
            out.position = to.position + rotation * ((child.position - from.position) * ratio);
            out.axes = from.axes == to.axes ? child.axes : rotation * child.axes;
            out.scale = child.scale * ratio;
        }
        return Valid(out) ? std::optional<Pose>(out) : std::nullopt;
    }
}  // namespace IWXMVM::Components::PropAssemblyMotion
