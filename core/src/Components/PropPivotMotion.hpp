#pragma once

#include "PropSurfaceBasis.hpp"

#include <algorithm>
#include <cstdint>
#include <numbers>
#include <vector>

namespace IWXMVM::Components::PropPivotMotion
{
    using PropSurfaceBasis::Basis;
    using PropSurfaceBasis::Vector;

    struct Pose
    {
        Vector origin;
        Basis basis;
        float scale = 1.0f;
    };

    struct Sample
    {
        std::uint32_t tick;
        Vector origin;
        Basis basis;
    };

    inline bool Finite(const Vector& v)
    {
        return std::ranges::all_of(v, [](float x) { return std::isfinite(x); });
    }

    inline Vector Apply(const Basis& basis, const Vector& vector)
    {
        Vector out{};
        for (std::size_t i = 0; i < out.size(); ++i)
            for (std::size_t j = 0; j < vector.size(); ++j)
                out[i] += basis[j][i] * vector[j];  // columns are the model's axes in world space
        return out;
    }

    // Sample an eased rotation about a point in model-local coordinates. Each sample compensates the
    // model origin so the pivot stays fixed in world space. Store the result in ordinary motion keys.
    inline std::vector<Sample> Bake(const Pose& start, Vector pivot, const Vector& direction, float degrees,
                                    std::uint32_t first, std::uint32_t last)
    {
        const auto axis = PropSurfaceBasis::Unit(direction);
        if (!axis || !Finite(pivot) || !Finite(start.origin) || !std::ranges::all_of(start.basis, Finite) ||
            !std::isfinite(start.scale) || start.scale <= 0.0f || !std::isfinite(degrees) ||
            degrees == 0.0f || std::abs(degrees) > 179.0f || last <= first)
            return {};

        for (auto& component : pivot)
            component *= start.scale;
        const auto initialOffset = Apply(start.basis, pivot);
        if (!Finite(initialOffset))
            return {};

        const auto ticks = last - first;
        // At most 2 degrees of baked rotation per sample, even halfway through the ease.
        const auto steps = std::min(ticks, std::max(4u, static_cast<unsigned>(std::ceil(std::abs(degrees) * 0.75f))));
        std::vector<Sample> samples;
        samples.reserve(static_cast<std::size_t>(steps) + 1);
        samples.push_back({first, start.origin, start.basis});
        for (std::uint32_t i = 1; i <= steps; ++i)
        {
            const auto elapsed = static_cast<std::uint32_t>(std::uint64_t(ticks) * i / steps);
            const auto u = static_cast<float>(elapsed) / static_cast<float>(ticks);
            const auto angle = degrees * (std::numbers::pi_v<float> / 180.f) * u * u * (3.f - 2.f * u);
            const auto c = std::cos(angle);
            const auto s = std::sin(angle);

            Sample sample{first + elapsed, start.origin, {}};
            for (std::size_t j = 0; j < sample.basis.size(); ++j)
            {
                Vector local{};
                local[j] = 1.0f;
                const auto cross = PropSurfaceBasis::Cross(*axis, local);
                for (std::size_t k = 0; k < local.size(); ++k)
                    local[k] = local[k] * c + cross[k] * s + (*axis)[k] * (*axis)[j] * (1.0f - c);
                sample.basis[j] = Apply(start.basis, local);
            }
            const auto movedOffset = Apply(sample.basis, pivot);
            for (std::size_t j = 0; j < sample.origin.size(); ++j)
                sample.origin[j] += initialOffset[j] - movedOffset[j];
            if (!Finite(sample.origin))
                return {};
            samples.push_back(sample);
        }
        return samples;
    }
}  // namespace IWXMVM::Components::PropPivotMotion
