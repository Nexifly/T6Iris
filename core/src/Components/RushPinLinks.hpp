#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace IWXMVM::Components::RushPinLinks
{
    // Editor suggestions for measured placements only. These are rest-pose fingerprints,
    // not engine relationships. Never derive a runtime draw ID from a map-export index.
    inline constexpr std::string_view World = "maps/mp/mp_paintball.d3dbsp";
    inline constexpr std::string_view Pin = "p6_pai_sandbag_anchor";
    struct Pose { std::array<float,3> position{}, angles{}; float scale = 1.0f; };
    struct Pattern { std::string_view model; Pose body; std::size_t count; std::array<Pose,6> pins; };
    inline constexpr Pattern Measured[] = {
        // On this Can the two strap tips touch the owner's exported LOD0 skin within
        // 0.7 map units; two other ground pins touch the adjacent Cluster instead.
        {"p6_pai_sandbag_can_64x96", {{-1047.1f,89.74f,-1.f},{0.f,-30.f,0.f},1.f}, 2, {{
            {{-1054.88f,121.47f,10.f},{32.5f,101.f,-.0001f},1.f},
            {{-1081.16f,83.51f,10.f},{32.5f,-169.f,0.f},1.f}
        }}},
        {"p6_pai_sandbag_cluster_01", {{-1221.0000f, -684.0000f, 0.0000f}, {0.0000f, -30.0000f, 0.0000f}, 1.0f}, 6, {{
            {{-1234.8101f, -640.1700f, 5.7500f}, {16.8000f, 104.8000f, 0.0000f}, 1.0f},
            {{-1249.6899f, -723.3300f, 5.7500f}, {16.8000f, -75.2000f, 0.0000f}, 1.0f},
            {{-1174.6899f, -727.8300f, 5.7500f}, {16.8000f, -75.2000f, 0.0000f}, 1.0f},
            {{-1272.3101f, -640.1700f, 5.7500f}, {16.8000f, 104.8000f, 0.0000f}, 1.0f},
            {{-1151.6700f, -687.6900f, 5.7500f}, {16.8000f, 14.8000f, 0.0000f}, 1.0f},
            {{-1302.8300f, -692.8100f, 5.7500f}, {16.8000f, -165.2000f, 0.0000f}, 1.0f}
        }}},
        {"p6_pai_sandbag_cluster_01", {{-961.8900f, 45.8900f, 0.0000f}, {0.0000f, 147.6000f, 0.0000f}, 1.0f}, 6, {{
            {{-950.0000f, 1.5000f, 5.5000f}, {16.8000f, -77.3000f, 0.0000f}, 1.0f},
            {{-931.5000f, 83.5000f, 5.5000f}, {16.8000f, 102.7000f, -0.0001f}, 1.0f},
            {{-1006.5000f, 91.5000f, 5.5000f}, {16.8000f, 102.7000f, -0.0001f}, 1.0f},
            {{-912.5000f, 0.0000f, 5.5000f}, {16.8000f, -77.3000f, 0.0000f}, 1.0f},
            {{-1031.0000f, 53.0000f, 5.5000f}, {16.8000f, -167.3000f, 0.0000f}, 1.0f},
            {{-880.0000f, 51.0000f, 5.5000f}, {16.8000f, 12.7000f, 0.0000f}, 1.0f}
        }}},
        {"p6_pai_sandbag_triangle", {{-811.0000f, -545.0000f, 0.0000f}, {0.0000f, -74.9000f, 0.0000f}, 1.0f}, 3, {{
            {{-887.0000f, -525.0000f, 6.0000f}, {16.8000f, 165.6000f, -0.0001f}, 1.0f},
            {{-791.0000f, -621.0000f, 6.0000f}, {16.8000f, -75.2000f, -0.0001f}, 1.0f},
            {{-755.0000f, -489.0000f, 6.0000f}, {16.8000f, 45.2000f, -0.0001f}, 1.0f}
        }}},
        {"p6_pai_sandbag_triangle", {{-817.5700f, -97.4500f, 0.0000f}, {0.0000f, 45.0000f, 0.0000f}, 1.0f}, 3, {{
            {{-797.3300f, -173.3000f, 6.0000f}, {16.8000f, -75.2000f, -0.0001f}, 1.0f},
            {{-762.0000f, -42.0000f, 6.0000f}, {16.8000f, 45.2000f, -0.0001f}, 1.0f},
            {{-893.3000f, -77.3400f, 6.0000f}, {16.8000f, 165.6000f, -0.0001f}, 1.0f}
        }}},
        // Additional measured Box/Can sets. Inner strap caps touch one body; unrelated
        // and ambiguous goal-area contacts are deliberately not assigned.
        {"p6_pai_sandbag_box_96x48", {{-1209.9600f, 43.9300f, 0.0900f}, {0.0000f, -150.0000f, 0.0000f}, 1.0f}, 4, {{
            {{-1177.0000f, 86.0000f, 6.0000f}, {16.8000f, 75.1000f, -0.0001f}, 1.0f},
            {{-1243.0000f, 1.0000f, 6.0000f}, {16.8000f, -104.9000f, -0.0001f}, 1.0f},
            {{-1157.0000f, 51.0000f, 6.0000f}, {16.8000f, -14.9000f, 0.0000f}, 1.0f},
            {{-1263.0000f, 37.0000f, 6.0000f}, {16.8000f, 165.1000f, 0.0000f}, 1.0f}
        }}},
        {"p6_pai_sandbag_box_96x48", {{-1361.6801f, -122.8400f, 0.0000f}, {0.0000f, 75.0000f, 0.0000f}, 1.0f}, 2, {{
            {{-1329.0200f, -80.3600f, 5.7500f}, {16.8000f, 29.9000f, 0.0000f}, 1.0f},
            {{-1368.6400f, -69.7700f, 5.7500f}, {16.8000f, 119.9000f, 0.0000f}, 1.0f}
        }}},
        {"p6_pai_sandbag_box_96x48", {{-1042.8700f, -734.1200f, 0.0000f}, {0.0000f, 30.4000f, 0.0000f}, 1.0f}, 4, {{
            {{-1096.0000f, -741.5000f, 6.0000f}, {16.8000f, 165.1000f, 0.0000f}, 1.0f},
            {{-1075.5000f, -777.0000f, 6.0000f}, {16.8000f, -104.9000f, -0.0001f}, 1.0f},
            {{-996.4000f, -734.5000f, 6.0000f}, {16.8000f, -59.5000f, -0.0001f}, 1.0f},
            {{-1020.6000f, -693.5000f, 6.0000f}, {16.8000f, 120.5000f, -0.0001f}, 1.0f}
        }}},
        {"p6_pai_sandbag_box_96x48", {{-699.9500f, -320.1700f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, 1.0f}, 4, {{
            {{-660.0000f, -296.0000f, 6.0000f}, {16.8000f, 90.0000f, -0.0001f}, 1.0f},
            {{-749.0000f, -299.0000f, 6.0000f}, {16.8000f, 135.3000f, -0.0001f}, 1.0f},
            {{-749.0000f, -341.0000f, 6.0000f}, {16.8000f, -134.7000f, -0.0001f}, 1.0f},
            {{-660.0000f, -344.0000f, 6.0000f}, {16.8000f, -90.0000f, -0.0001f}, 1.0f}
        }}},
        {"p6_pai_sandbag_box_96x48", {{-1348.0000f, -320.0000f, 0.0000f}, {0.0000f, 90.0000f, 0.0000f}, 1.0f}, 4, {{
            {{-1324.0000f, -280.5000f, 6.0000f}, {16.8000f, 0.0000f, -0.0001f}, 1.0f},
            {{-1324.0000f, -359.5000f, 6.0000f}, {16.8000f, 0.0000f, -0.0001f}, 1.0f},
            {{-1372.5000f, -280.5000f, 6.0000f}, {16.8000f, -180.0000f, -0.0001f}, 1.0f},
            {{-1372.5000f, -359.5000f, 6.0000f}, {16.8000f, -180.0000f, -0.0001f}, 1.0f}
        }}},
        {"p6_pai_sandbag_box_96x48", {{-1361.4200f, -517.1700f, 0.0000f}, {0.0000f, 105.0000f, 0.0000f}, 1.0f}, 2, {{
            {{-1368.1500f, -570.2300f, 5.7500f}, {16.8000f, -120.4000f, 0.0000f}, 1.0f},
            {{-1328.7700f, -559.6500f, 5.7500f}, {16.8000f, -30.4000f, 0.0000f}, 1.0f}
        }}},
        {"p6_pai_sandbag_box_96x48", {{-954.8800f, -682.1300f, 0.0000f}, {0.0000f, -149.6000f, 0.0000f}, 1.0f}, 4, {{
            {{-1001.1000f, -682.0000f, 6.0000f}, {16.8000f, 120.5000f, -0.0001f}, 1.0f},
            {{-976.9000f, -723.0000f, 6.0000f}, {16.8000f, -59.5000f, -0.0001f}, 1.0f},
            {{-922.5000f, -639.5000f, 6.0000f}, {16.8000f, 75.1000f, -0.0001f}, 1.0f},
            {{-902.0000f, -674.5000f, 6.0000f}, {16.8000f, -14.9000f, -0.0001f}, 1.0f}
        }}},
        {"p6_pai_sandbag_can_64x96", {{-1421.8101f, -174.1800f, 0.0000f}, {0.0000f, -75.0000f, 0.0000f}, 1.0f}, 4, {{
            {{-1400.0000f, -150.0000f, 10.0000f}, {32.5000f, 45.0000f, 0.0000f}, 1.0f},
            {{-1447.0000f, -151.0000f, 10.0000f}, {32.5000f, 135.0000f, 0.0000f}, 1.0f},
            {{-1400.0000f, -201.0000f, 10.0000f}, {32.5000f, -45.0000f, 0.0000f}, 1.0f},
            {{-1447.0000f, -198.0000f, 10.0000f}, {32.5000f, -135.0000f, 0.0000f}, 1.0f}
        }}},
        {"p6_pai_sandbag_can_64x96", {{-1421.8101f, -465.8200f, 0.0000f}, {0.0000f, -105.0000f, 0.0000f}, 1.0f}, 4, {{
            {{-1399.0000f, -443.0000f, 10.0000f}, {32.5000f, 45.0000f, 0.0000f}, 1.0f},
            {{-1400.0000f, -494.0000f, 10.0000f}, {32.5000f, -45.0000f, 0.0000f}, 1.0f},
            {{-1447.0000f, -489.0000f, 10.0000f}, {32.5000f, -135.0000f, 0.0000f}, 1.0f},
            {{-1447.0000f, -444.0000f, 10.0000f}, {32.5000f, 135.0000f, 0.0000f}, 1.0f}
        }}}
    };

    inline std::string_view Name(std::string_view s)
    {
        if (s.starts_with("mlv/")) s.remove_prefix(4);
        return s;
    }
    inline bool Matches(const Pose& actual, const Pose& measured)
    {
        // Compare the individual measured placement, not nearest-in-radius from the body.
        // Tolerances cover map serialization/angle representation, not artistic edits.
        double d2 = 0.0;
        for (std::size_t i = 0; i < 3; ++i)
        {
            const double d = static_cast<double>(actual.position[i]) - measured.position[i];
            d2 += d*d;
            if (!(std::abs(std::remainder(static_cast<double>(actual.angles[i])-measured.angles[i],360.0)) <= .15))
                return false;
        }
        return d2 <= .1*.1 && std::abs(actual.scale-measured.scale) <= .001f;
    }
    inline const Pattern* Identify(std::string_view world, std::string_view model, const Pose& pose)
    {
        if (world != World) return nullptr;
        for (const auto& item : Measured)
            if (Name(model) == item.model && Matches(pose,item.body)) return &item;
        return nullptr;
    }
    struct Candidate {
        std::uint32_t actorId, drawId; std::string_view world, model; Pose rest;
        std::optional<std::uint32_t> parent;
        bool usable;
    };
    struct Result {
        std::array<std::size_t,6> pins{};
        std::size_t count = 0; const char* error = nullptr;
    };
    template<class Verify>
    Result Resolve(const std::vector<Candidate>& list, std::uint32_t selected, Verify&& live)
    {
        auto fail = [](const char* s) { Result r; r.error = s; return r; };
        const Candidate* body = nullptr;
        for (const auto& item : list)
            if (item.actorId == selected) {
                if (body) return fail("Duplicate scene selection. No links changed.");
                body = &item;
            }
        const auto* pat = body ? Identify(body->world,body->model,body->rest) : nullptr;
        if (!pat || !body->usable || body->parent || !live(*body))
            return fail("Select a visible, unlinked Rush inflatable. No links changed.");
        const auto unique = [&](const Candidate& src) {
            unsigned count = 0;
            for (const auto& item : list)
                if (item.actorId == src.actorId || (item.world == src.world && item.drawId == src.drawId)) ++count;
            return count == 1;
        };
        if (!unique(*body)) return fail("Duplicate stock instance. No links changed.");
        for (const auto& other : list)
            if (&other != body && Identify(other.world,other.model,other.rest) == pat)
                return fail("More than one matching body. No links changed.");
        Result result;
        for (std::size_t i = 0; i < pat->count; ++i) {
            std::optional<std::size_t> found;
            for (std::size_t j = 0; j < list.size(); ++j) {
                const auto& c = list[j];
                if (c.world != body->world || Name(c.model) != Pin || !Matches(c.rest,pat->pins[i])) continue;
                if (found) return fail("More than one pin matches. No links changed.");
                found = j;
            }
            if (!found) return fail("Open each ground pin with Edit Here first. No links changed.");
            const auto& c = list[*found];
            if (!unique(c) || !c.usable || (c.parent && c.parent != body->drawId) || !live(c))
                return fail("A pin is edited, linked elsewhere, or no longer matches the map. No links changed.");
            for (std::size_t n = 0; n < result.count; ++n)
                if (result.pins[n] == *found) return fail("One pin matched two slots. No links changed.");
            result.pins[result.count++] = *found;
        }
        return result;
    }
}
