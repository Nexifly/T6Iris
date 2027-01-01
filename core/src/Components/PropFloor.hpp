#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <glm/glm.hpp>

namespace IWXMVM::Components::PropFloor
{
    inline bool Finite(glm::vec3 p)
    {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    }
    struct Box
    {
        glm::vec3 lo{}, hi{};
    };
    struct BoundsBuilder
    {
        glm::vec3 lo{std::numeric_limits<float>::max()}, hi{std::numeric_limits<float>::lowest()};
        bool any{}, bad{};
        void Add(glm::vec3 p)
        {
            if (!Finite(p))
            {
                bad = true;
                return;
            }
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
            any = true;
        }
        std::optional<Box> Get() const
        {
            return any && !bad ? std::optional<Box>{{lo, hi}} : std::nullopt;
        }
    };
    using Corners = std::array<glm::vec3, 8>;
    inline std::optional<Corners> Offsets(const Box& local, glm::mat3 orientation, float scale)
    {
        if (!Finite(local.lo) || !Finite(local.hi) || glm::any(glm::greaterThan(local.lo, local.hi)) ||
            !std::isfinite(scale) || scale <= 0)
            return {};
        Corners out;
        for (int i = 0; i < 8; ++i)
        {
            glm::vec3 p{i & 1 ? local.hi.x : local.lo.x, i & 2 ? local.hi.y : local.lo.y,
                        i & 4 ? local.hi.z : local.lo.z};
            out[i] = orientation * (p * scale);
            if (!Finite(out[i]))
                return {};
        }
        return out;
    }
    enum class Issue
    {
        None,
        Invalid,
        MissingFloor,
        Uneven,
        Steep,
        NotPickedLevel
    };
    struct Result
    {
        glm::vec3 origin{};
        Issue issue = Issue::Invalid;
    };
    inline Result KeepHeight(glm::vec3 source, glm::vec3 picked)
    {
        return Finite(source) && Finite(picked) ? Result{{picked.x, picked.y, source.z}, Issue::None} : Result{};
    }
    // One explicit horizontal reference, not a claim that map collision was located.
    inline Result MatchOriginalBase(glm::vec3 current, const Corners& shape, glm::vec3 original, const Corners& old)
    {
        if (!Finite(current) || !Finite(original))
            return {};
        float z = old[0].z, newZ = shape[0].z;
        for (int i = 0; i < 8; ++i)
        {
            if (!Finite(old[i]) || !Finite(shape[i]))
                return {};
            z = std::min(z, old[i].z);
            newZ = std::min(newZ, shape[i].z);
        }
        current.z = original.z + z - newZ;
        return Finite(current) ? Result{current, Issue::None} : Result{};
    }
    // The downward sampler must return the actual surface's Z, never a fallback or AABB pick.
    // A footprint that spans a ledge or multiple stair treads is not treated as one floor plane.
    template <class Probe>
    Result Rest(glm::vec3 target, const Corners& shape, float castZ, bool requirePickedLevel, Probe probe)
    {
        if (!Finite(target) || !std::isfinite(castZ))
            return {};
        glm::vec2 low(shape[0]), high(shape[0]);
        for (auto p : shape)
        {
            if (!Finite(p))
                return {};
            low = glm::min(low, glm::vec2(p));
            high = glm::max(high, glm::vec2(p));
        }
        const auto center = glm::vec2(target) + (low + high) * .5f;
        const auto half = glm::max(glm::vec2(.5f), (high - low) * .5f);
        const std::array<glm::vec2, 5> uv{{center - half, center + glm::vec2(half.x, -half.y),
                                           center + glm::vec2(-half.x, half.y), center + half, center}};
        if (!Finite({center.x, center.y, castZ}) || !Finite({half.x, half.y, 0.f}))
            return {};
        std::array<float, 5> z{};
        for (int i = 0; i < 5; ++i)
        {
            auto h = probe(glm::vec3(uv[i], castZ));
            if (!h || !std::isfinite(*h) || *h > castZ + .01f)
                return {{}, Issue::MissingFloor};
            z[i] = *h;
        }
        const float a = ((z[1] - z[0]) + (z[3] - z[2])) / (4.f * half.x);
        const float b = ((z[2] - z[0]) + (z[3] - z[1])) / (4.f * half.y);
        if (!std::isfinite(a) || !std::isfinite(b) || a * a + b * b > 1.f)
            return {{}, Issue::Steep};
        const auto floor = [&](glm::vec2 p) {
            const auto d = p - center;
            return z[4] + a * d.x + b * d.y;
        };
        for (int i = 0; i < 4; ++i)
            if (std::abs(floor(uv[i]) - z[i]) > .25f)
                return {{}, Issue::Uneven};
        if (requirePickedLevel && std::abs(floor(glm::vec2(target)) - target.z) > 1.f)
            return {{}, Issue::NotPickedLevel};
        // For a sloped plane, the support point isn't necessarily the lowest world-Z corner.
        float result = std::numeric_limits<float>::lowest();
        for (auto offset : shape)
            result = std::max(result, floor(glm::vec2(target + offset)) - offset.z);
        return std::isfinite(result) ? Result{{target.x, target.y, result}, Issue::None} : Result{};
    }
}  // namespace IWXMVM::Components::PropFloor
