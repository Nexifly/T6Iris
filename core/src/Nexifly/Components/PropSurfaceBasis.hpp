#pragma once

#include <array>
#include <cmath>
#include <optional>

namespace IWXMVM::Components::PropSurfaceBasis
{
    using Vector = std::array<float, 3>;
    using Basis = std::array<Vector, 3>;  // local +X forward, +Y left, +Z up

    inline float Dot(const Vector& a, const Vector& b)
    {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    inline Vector Cross(const Vector& a, const Vector& b)
    {
        return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    }

    inline std::optional<Vector> Unit(Vector vector)
    {
        const auto length2 = Dot(vector, vector);
        if (!std::isfinite(length2) || length2 < 1e-8f)
            return std::nullopt;
        const auto length = std::sqrt(length2);
        for (auto& component : vector)
            component /= length;
        return vector;
    }

    // Local Z follows the hit normal; preserve the current heading in the tangent plane.
    // A vertical/parallel heading falls back to the flattest world axis, deterministically.
    inline std::optional<Basis> Align(const Vector& normal, const Vector& forward)
    {
        const auto up = Unit(normal);
        if (!up)
            return std::nullopt;
        const auto project = [&](Vector axis) {
            const auto along = Dot(axis, *up);
            for (std::size_t i = 0; i < axis.size(); ++i)
                axis[i] -= (*up)[i] * along;
            return Unit(axis);
        };
        auto tangent = project(forward);
        if (!tangent)
        {
            std::size_t least = 0;
            for (std::size_t i = 1; i < up->size(); ++i)
                if (std::abs((*up)[i]) < std::abs((*up)[least]))
                    least = i;
            Vector axis{};
            axis[least] = 1;
            tangent = project(axis);
        }
        if (!tangent)
            return std::nullopt;
        const auto left = Unit(Cross(*up, *tangent));
        if (!left)
            return std::nullopt;
        return Basis{*tangent, *left, *up};
    }
}  // namespace IWXMVM::Components::PropSurfaceBasis
