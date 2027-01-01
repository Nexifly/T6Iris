#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "Components/KeyframeLogic.hpp"

namespace IWXMVM::UI::GraphEasePreset
{
    using Curve = std::array<float, 4>;

    // Use the same representable handle range for the canvas, preset tiles and authored curve.
    inline std::optional<Curve> Normalize(Curve curve)
    {
        if (!std::ranges::all_of(curve, [](float n) { return std::isfinite(n); })) return std::nullopt;
        curve[0] = std::clamp(curve[0], .01f, .99f);
        curve[2] = std::clamp(curve[2], .01f, .99f);
        curve[1] = std::clamp(curve[1], -1.f, 2.f);
        curve[3] = std::clamp(curve[3], -1.f, 2.f);
        return curve;
    }

    inline bool SelectsStretch(std::span<const Types::Keyframe> keys, const std::set<std::int32_t>& ids,
                               std::size_t k)
    {
        return keys.size() >= 2 && k < keys.size() - 1 && ids.contains(keys[k].id) &&
               (ids.size() == 1 || ids.contains(keys[k + 1].id));
    }

    inline bool ValidComponents(std::span<const Types::Keyframe> keys,
                                std::span<const std::vector<float>> componentValues)
    {
        return !componentValues.empty() && componentValues.size() <= Types::Keyframe::Handle{}.slope.size() &&
               std::ranges::all_of(componentValues, [&](const auto& values) { return values.size() == keys.size(); });
    }

    struct Readback
    {
        std::uint32_t tick;
        Curve curve;
    };

    // Read the earliest eligible changing stretch in timeline order, not key ID order.
    inline std::optional<Readback> ReadTrack(std::span<const Types::Keyframe> keys, const std::set<std::int32_t>& ids,
                                            std::span<const std::vector<float>> componentValues)
    {
        if (!ValidComponents(keys, componentValues)) return std::nullopt;
        for (std::size_t k = 0; k + 1 < keys.size(); ++k)
        {
            if (!SelectsStretch(keys, ids, k) || keys[k].tick >= keys[k + 1].tick) continue;
            const double span = double(keys[k + 1].tick) - keys[k].tick;
            for (std::size_t c = 0; c < componentValues.size(); ++c)
            {
                const auto& values = componentValues[c];
                const double change = double(values[k + 1]) - values[k];
                if (!std::isfinite(change) || std::abs(change) < 1e-6) continue;
                const auto outgoing = KeyframeLogic::GetHandle(keys, values, k, static_cast<std::uint32_t>(c), false);
                const auto incoming = KeyframeLogic::GetHandle(keys, values, k + 1, static_cast<std::uint32_t>(c), true);
                const double y1 = outgoing.slope * outgoing.influence * span / change;
                const double y2 = 1.0 - incoming.slope * incoming.influence * span / change;
                if (!std::isfinite(y1) || !std::isfinite(y2)) continue;
                const auto curve = Normalize({static_cast<float>(outgoing.influence),
                    static_cast<float>(std::clamp(y1, -1.0, 2.0)), static_cast<float>(1.0 - incoming.influence),
                    static_cast<float>(std::clamp(y2, -1.0, 2.0))});
                if (curve) return Readback{keys[k].tick, *curve};
            }
        }
        return std::nullopt;
    }

    // No writes until the complete selection stages. A single selected key owns its outgoing stretch.
    inline std::optional<std::vector<Types::Keyframe>> StageTrack(
        std::span<const Types::Keyframe> keys, const std::set<std::int32_t>& ids,
        std::span<const std::vector<float>> componentValues, Curve input)
    {
        const auto curve = Normalize(input);
        if (!curve || !ValidComponents(keys, componentValues)) return std::nullopt;

        std::map<std::int32_t, Types::Keyframe> changed;
        const auto take = [&](std::size_t k) -> Types::Keyframe& {
            return changed.try_emplace(keys[k].id, keys[k]).first->second;
        };
        for (std::size_t k = 0; k + 1 < keys.size(); ++k)
        {
            if (!SelectsStretch(keys, ids, k)) continue;
            const double span = static_cast<double>(keys[k + 1].tick) - keys[k].tick;
            if (span <= 0.0) return std::nullopt;

            const auto outInfluence = (*curve)[0], inInfluence = 1.f - (*curve)[2];
            auto& from = take(k);
            auto& to = take(k + 1);
            from.handleOut.set = to.handleIn.set = true;
            from.handleOut.influence = outInfluence;
            to.handleIn.influence = inInfluence;
            for (std::size_t c = 0; c < componentValues.size(); ++c)
            {
                const auto& values = componentValues[c];
                const double change = double(values[k + 1]) - values[k];
                const double outgoing = double((*curve)[1]) * change / (outInfluence * span);
                const double incoming = (1.0 - (*curve)[3]) * change / (inInfluence * span);
                if (!std::isfinite(outgoing) || !std::isfinite(incoming) ||
                    std::max(std::abs(outgoing), std::abs(incoming)) > std::numeric_limits<float>::max())
                    return std::nullopt;
                from.handleOut.slope[c] = static_cast<float>(outgoing);
                to.handleIn.slope[c] = static_cast<float>(incoming);
            }
            from.easeOut = to.easeIn = 0.f;
            from.autoEaseOut = to.autoEaseIn = false;
            if (from.interpolation == Types::KeyInterpolation::Hold)
                from.interpolation = Types::KeyInterpolation::Smooth;
        }

        std::vector<Types::Keyframe> result;
        result.reserve(changed.size());
        for (auto& [id, key] : changed)
            result.push_back(std::move(key));
        return result;
    }
}
