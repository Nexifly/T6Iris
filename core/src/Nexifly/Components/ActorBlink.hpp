#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <cstdint>
#include <optional>

namespace IWXMVM::ActorBlink
{
    struct Settings
    {
        std::uint8_t strength = 100;
        // Actor IDs are reassigned on load. An edited actor keeps the previewed phase.
        std::optional<std::uint32_t> seed;
        bool operator==(const Settings&) const = default;
    };

    constexpr void SetStrength(Settings& blink, std::uint32_t actor, int percent)
    {
        const auto amount = static_cast<std::uint8_t>(std::clamp(percent, 0, 100));
        if (amount == blink.strength)
            return;
        blink.strength = amount;
        if (!blink.seed)
            blink.seed = actor;
    }

    template<class Rig>
    constexpr bool HasProceduralLids(const Rig* rig)
    {
        return rig && rig->head >= 0 && (rig->lidTop[0] >= 0 || rig->lidTop[1] >= 0 ||
                                       rig->lidBottom[0] >= 0 || rig->lidBottom[1] >= 0);
    }

    // Only the four actual eyelids mix with the procedural blink. Unrelated facial
    // channels, duplicate bone entries and unnamed joints cannot spend that share.
    struct AuthoredLids
    {
        std::array<std::uint16_t, 4> names{};
        std::array<float, 4> weights{};

        void Add(std::span<const std::uint16_t> tracks, float weight)
        {
            if (!std::isfinite(weight) || weight <= 0.0f)
                return;
            for (std::size_t i = 0; i < names.size(); ++i)
                if (names[i] && weights[i] < 1.0f && std::ranges::find(tracks, names[i]) != tracks.end())
                    weights[i] = std::min(1.0f, weights[i] + weight);
        }
    };

    enum class LidBase { Unchanged, Carried, Authored };

    struct LidStep
    {
        LidBase base;
        float shut;
    };

    // Never interpolate the native pose a second time. Rotate its remaining unclaimed
    // procedural share, while retaining its native position and authored rotation.
    constexpr LidStep PlanLid(bool carried, float generated, float authoredWeight)
    {
        if (carried)
            return {LidBase::Carried, generated};
        const float residual = authoredWeight > 0.0f ? generated * (1.0f - authoredWeight) : 0.0f;
        return residual > 0.0f ? LidStep{LidBase::Authored, residual} : LidStep{LidBase::Unchanged, 0.0f};
    }

    // The existing blink schedule, evaluated within its block so a late timeline tick
    // cannot overflow the absolute start or end. No frame-rate or wall clock dependency.
    constexpr float Amount(std::uint32_t actor, std::uint32_t tick, const Settings& blink = {})
    {
        if (!blink.strength)
            return 0.0f;
        constexpr std::uint32_t BLOCK = 4500, LENGTH = 240, LEAD = 300;
        const auto seed = blink.seed.value_or(actor);
        const auto inBlock = tick % BLOCK;
        std::uint32_t h = (tick / BLOCK) * 2654435761u ^ (seed + 1) * 40503u;
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        const auto start = LEAD + h % (BLOCK - LEAD - LENGTH);
        if (inBlock < start || inBlock >= start + LENGTH)
            return 0.0f;
        const float p = static_cast<float>(inBlock - start) / LENGTH;
        const float shut = p < 0.3f ? p / 0.3f : 1.0f - (p - 0.3f) / 0.7f;
        return shut * shut * (3.0f - 2.0f * shut) * (std::min<unsigned>(blink.strength, 100) / 100.0f);
    }
}
