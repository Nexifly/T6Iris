#pragma once

#include "Components/ActorLogic.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace IWXMVM::T6::NativeDualVisual
{
    // A loaded native dual variant and the exact companion its WeaponDef names.
    struct Variant
    {
        std::string worldModel, companion;
        bool operator==(const Variant&) const = default;
    };
    using NativeVariants = std::map<std::string, Variant, std::less<>>;
    using PairModels = std::map<std::string, std::string, std::less<>>;

    inline void ObserveVariant(NativeVariants& variants, std::string_view name, Variant variant)
    {
        const auto [at, inserted] = variants.try_emplace(std::string(name), std::move(variant));
        if (!inserted && at->second != variant)
            at->second = {};  // Conflicting same-name definitions are not a safe native asset.
    }

    inline PairModels BuildPairs(const NativeVariants& variants)
    {
        PairModels pairs;
        for (const auto& [name, variant] : variants)
        {
            const auto peer = variants.find(variant.companion);
            if (peer == variants.end() || peer->second.companion != name || variant.worldModel.empty() ||
                peer->second.worldModel.empty() || variant.worldModel == peer->second.worldModel)
                continue;

            const auto [at, inserted] = pairs.try_emplace(variant.worldModel, peer->second.worldModel);
            if (!inserted && at->second != peer->second.worldModel)
                at->second.clear();  // More than one world model for the companion: don't pick one by load order.
        }
        return pairs;
    }

    inline bool Requested(std::span<const std::string> attachments)
    {
        // The stock T6 attachment explicitly named `dw`, not Dual Band, Dual Mag, or a model-name suffix.
        return std::ranges::find(attachments, "dw") != attachments.end();
    }

    template <class IsLoaded>
    bool UsesAuthoredLeftSocket(const ActorLogic::TreeWeights& shown, IsLoaded isLoaded, bool upperOverride = false)
    {
        if (upperOverride)
            return false;  // An unrelated upper-body overlay may own the socket instead.
        for (const auto& entry : shown.animations)
        {
            if (!std::isfinite(entry.weight) || entry.weight < 0.0f)
                return false;
            const auto& name = entry.clip ? entry.clip->animation : entry.animation;
            if (entry.weight > 0.0f && !isLoaded(name))
                return false;
        }
        return !ActorLogic::GripsLeftGun(shown);
    }

    inline bool HasUniqueSocket(std::span<const std::uint16_t> boneNames, std::uint16_t socket)
    {
        return socket && std::ranges::count(boneNames, socket) == 1;
    }

    struct Entries
    {
        std::size_t right, left;
    };

    inline bool IncludesRight(std::span<const std::int32_t> built, Entries entries)
    {
        return entries.right > 0 && entries.right < entries.left && entries.right < built.size() &&
               built[0] == 0 && built[entries.right] > 0;
    }

    inline bool IncludesPair(std::span<const std::int32_t> built, Entries entries)
    {
        return IncludesRight(built, entries) && entries.left < built.size() && built[entries.left] > 0;
    }
}
