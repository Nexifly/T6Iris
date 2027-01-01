#pragma once
#include <array>
#include <cstddef>
#include <utility>
#include <string_view>

namespace IWXMVM::Components::SurfaceTextureSuggestions
{
    // These ranks describe likely appearance, not GPU compatibility. Only rank names from
    // the current map's editable catalog; the caller must check the channel, SRV and device.
    enum class Rank { Same, Alternative, Skip };
    enum class Role { Unspecified, Floor, Wall, Trim, Pipe, Door, Sign, Screen, Roof, Window, Pad, Prop, Unsupported };
    enum class Finish { Unknown, Glass, Turf, Ground, Concrete, Asphalt, Tile, Brick, Stone, Metal, Wood, Plastic, Fabric };
    struct Profile { Role role{}; Finish finish{}; bool damaged{}; };
    using enum Role;

    constexpr Profile Describe(std::string_view name)
    {
        Profile p{};
        if (!name.starts_with("wpc/") || name.size() > 128)
            return {Unsupported};
        name.remove_prefix(4);
        if (name.empty() || name.front() == '$' || name.find_first_of("\0\r\n", 0, 3) != name.npos)
            return {Unsupported};
        // The same names are evaluated for both channels. Asset tokens, not arbitrary
        // substrings, keep e.g. 'fiberglass' and 'wallpaper' out of the glass/pipe sets.
        Role type = Unspecified, plane = Unspecified;
        bool trim = false, model = false, isGlass = false;
        const auto setRole = [](Role& current, Role next) {
            current = current == Unspecified || current == next ? next : Unsupported;
        };
        for (std::size_t i = 0; i < name.size();)
        {
            const auto end = name.find_first_of("_-/ .", i);
            auto t = name.substr(i, end - i);
            while (!t.empty() && t.back() >= '0' && t.back() <= '9') t.remove_suffix(1);
            i = (end == name.npos) ? name.size() : end + 1;
            if (t == "ao" || t == "decal" || t == "decals" || t == "fx" || t == "sky" ||
                t == "atlas" || t == "hud" || t == "emissive" || t == "lightmap" || t == "mask" || t == "grate" ||
                t == "chainlink" || t == "fence") return {Unsupported};

            if (t == "floor" || t == "ground" || t == "walkway" || t == "pavement") setRole(plane, Floor);
            else if (t == "wall" || t == "walls" || t == "facade") setRole(plane, Wall);
            else if (t == "pipe" || t == "pipes" || t == "piping") setRole(type, Pipe);
            else if (t == "door" || t == "doors") setRole(type, Door);
            else if (t == "sign" || t == "signs" || t == "banner" || t == "poster") setRole(type, Sign);
            else if (t == "screen" || t == "monitor" || t == "display") setRole(type, Screen);
            else if (t == "roof" || t == "ceiling") setRole(type, Roof);
            else if (t == "window" || t == "windows") setRole(type, Window);
            else if (t == "padding" || t == "pad" || t == "inflatable") setRole(type, Pad);
            else if (t == "trim" || t == "edge" || t == "frame" || t == "border") trim = true;
            else if (t == "prop" || t == "model") model = true;

            // Glass is optically different even when its shader resource format matches.
            if (t == "glass") isGlass = true;
            else if (t == "shatter" || t == "shattered" || t == "broken" || t == "cracked") p.damaged = true;
            else if (p.finish == Finish::Unknown)
            {
                if (t == "turf" || t == "astroturf" || t == "grass") p.finish = Finish::Turf;
                else if (t == "dirt" || t == "gravel" || t == "soil" || t == "sand") p.finish = Finish::Ground;
                else if (t == "concrete" || t == "cement") p.finish = Finish::Concrete;
                else if (t == "asphalt" || t == "tarmac") p.finish = Finish::Asphalt;
                else if (t == "tile" || t == "tiles") p.finish = Finish::Tile;
                else if (t == "brick" || t == "bricks") p.finish = Finish::Brick;
                else if (t == "stone") p.finish = Finish::Stone;
                else if (t == "metal" || t == "steel" || t == "iron") p.finish = Finish::Metal;
                else if (t == "wood" || t == "wooden") p.finish = Finish::Wood;
                else if (t == "plastic" || t == "rubber") p.finish = Finish::Plastic;
                else if (t == "fabric" || t == "cloth" || t == "canvas") p.finish = Finish::Fabric;
            }
        }
        if (type == Unsupported || plane == Unsupported) return {Unsupported};
        if (isGlass) p.finish = Finish::Glass;
        else if (name.find("glass") != name.npos) return {Unsupported};
        if (trim) p.role = Trim;
        else if (type != Unspecified) p.role = type;
        else if (model && !isGlass) p.role = Prop;
        else if (plane != Unspecified) p.role = plane;
        else if (p.finish == Finish::Turf || p.finish == Finish::Ground || p.finish == Finish::Asphalt) p.role = Floor;
        return p;
    }

    constexpr bool Planar(Role r) { return r == Floor || r == Wall; }
    constexpr Rank Suitability(Profile target, Profile donor)
    {
        if (target.role == Unsupported || donor.role == Unsupported) return Rank::Skip;
        if (target.finish == Finish::Glass || donor.finish == Finish::Glass)
        {
            if (target.finish != donor.finish) return Rank::Skip;
            // Bare panes and standalone windows may share images. Frames, signs, etc. may not.
            const auto pane = [](Role r){ return r == Unspecified || r == Window; };
            if (target.role != donor.role && !(pane(target.role) && pane(donor.role))) return Rank::Skip;
            return target.damaged == donor.damaged ? Rank::Same : Rank::Alternative;
        }
        if (target.role == donor.role)
        {
            if (target.finish != Finish::Unknown && target.finish == donor.finish) return Rank::Same;
            // Only explicitly planar assets mix finishes. Unknown props/signs may be atlased.
            if (Planar(target.role) && donor.finish != Finish::Unknown) return Rank::Alternative;
        }
        // A generic masonry image is a useful suggestion for planar surfaces. Never widen
        // this to unclassified plastic/metal/wood: they frequently belong to modeled props.
        const auto masonry = [](Profile p){ return p.role == Unspecified &&
            (p.finish == Finish::Concrete || p.finish == Finish::Stone || p.finish == Finish::Brick ||
             p.finish == Finish::Tile); };
        if ((Planar(target.role) && masonry(donor)) || (masonry(target) && Planar(donor.role)))
            return Rank::Alternative;
        return Rank::Skip;
    }

    // Compact labels for known Rush glass variants. Full names and IDs remain searchable.
    constexpr std::string_view ShortSwatchName(std::string_view id, std::string_view fallback)
    {
        constexpr std::array ids{std::pair{"wpc/glass_clear", "Clear"},
            std::pair{"wpc/glass_clear_reinforced", "Reinforced"},
            std::pair{"wpc/mag_glass_clear_reinforced_2", "Reinforced 2"},
            std::pair{"wpc/ap_glass_sanded_opaque", "Sanded"},
            std::pair{"wpc/pai_glass_clear_model", "Arena"},
            std::pair{"wpc/pai_glass_clear_shatter_model", "Shattered"}};
        for (const auto& [asset, label] : ids) if (id == asset) return label;
        return fallback;
    }
}
