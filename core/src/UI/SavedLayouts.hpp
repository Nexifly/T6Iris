#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include "UI/LayoutMath.hpp"

namespace IWXMVM::UI::SavedLayouts
{
    using ShortcutOverrides = std::map<std::string, std::vector<int>, std::less<>>;

    struct Profile
    {
        LayoutMath::Sizes sizes;
        // No value leaves the active bindings alone. An empty snapshot explicitly restores defaults.
        std::optional<ShortcutOverrides> shortcuts;

        Profile() = default;
        Profile(LayoutMath::Sizes sizes) : sizes(sizes) {}
        Profile(float panel, float timeline, float graph, bool vegas = false)
            : sizes{panel, timeline, graph, vegas} {}
        bool operator==(const Profile&) const = default;
    };

    using Collection = std::map<std::string, Profile, std::less<>>;
    inline constexpr std::size_t MAX_LAYOUTS = 32;
    inline constexpr std::size_t MAX_NAME_BYTES = 64;
    inline constexpr std::size_t MAX_SHORTCUTS = 512;
    inline constexpr std::size_t MAX_CHORDS = 16;

    inline LayoutMath::Sizes DefaultGeometry(LayoutMath::Sizes current)
    {
        LayoutMath::Sizes defaults;
        defaults.vegasTimeline = current.vegasTimeline;
        return defaults;
    }

    struct ShortcutSummary
    {
        std::size_t customized = 0, unbound = 0, chords = 0;
        bool operator==(const ShortcutSummary&) const = default;
    };

    inline std::optional<ShortcutSummary> Summarize(const Profile& profile)
    {
        if (!profile.shortcuts) return std::nullopt;
        ShortcutSummary result;
        result.customized = profile.shortcuts->size();
        for (const auto& entry : *profile.shortcuts)
        {
            result.chords += entry.second.size();
            if (entry.second.empty()) ++result.unbound;
        }
        return result;
    }

    inline std::optional<ShortcutOverrides> ReadShortcuts(const nlohmann::json& value)
    {
        if (!value.is_object() || value.size() > MAX_SHORTCUTS)
            return std::nullopt;
        ShortcutOverrides result;
        for (const auto& [id, chords] : value.items())
        {
            if (id.empty() || id.size() > 128 || !std::ranges::all_of(id, [](char c) {
                    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                           c == '_' || c == '-' || c == '.';
                }) || !chords.is_array() || chords.size() > MAX_CHORDS)
                return std::nullopt;
            auto& keys = result[id];
            for (const auto& chord : chords)
            {
                if (!chord.is_number_integer() || chord < 1 || chord > 65535)
                    return std::nullopt;
                const auto key = chord.get<int>();
                if (std::ranges::find(keys, key) != keys.end())
                    return std::nullopt;
                keys.push_back(key);
            }
        }
        return result;
    }

    inline const char* NameError(std::string_view name)
    {
        if (name.empty() || name.front() == ' ' || name.back() == ' ')
            return "Enter a name without leading or trailing spaces.";
        if (name.size() > MAX_NAME_BYTES)
            return "This name is too long.";
        // Dear ImGui interprets ## in widget labels as a hidden ID.
        if (name.find("##") != std::string_view::npos ||
            std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; }))
            return "Remove control characters and double # signs.";
        return nullptr;
    }

    inline bool ValidSizes(const LayoutMath::Sizes& sizes)
    {
        const auto valid = [](float size) { return std::isfinite(size) && size > 0 && size <= 10000; };
        return valid(sizes.panel) && valid(sizes.timeline) && valid(sizes.timelineWithGraph);
    }

    enum class MergeResult { Saved, Conflict, Full };

    // Apply only this editor's changed names to the latest disk snapshot under the store lock.
    inline MergeResult Merge(const Collection& base, const Collection& desired, Collection& current)
    {
        std::set<std::string> names;
        for (const auto& entry : base)
            names.insert(entry.first);
        for (const auto& entry : desired)
            names.insert(entry.first);
        const auto get = [](const Collection& data, const std::string& key) -> std::optional<Profile> {
            const auto found = data.find(key);
            return found == data.end() ? std::nullopt : std::optional{found->second};
        };
        auto merged = current;
        for (const auto& name : names)
        {
            const auto before = get(base, name);
            const auto after = get(desired, name);
            if (before == after)
                continue;
            const auto latest = get(current, name);
            if (latest != before && latest != after)
                return MergeResult::Conflict;
            if (after)
                merged.insert_or_assign(name, *after);
            else
                merged.erase(name);
        }
        if (merged.size() > MAX_LAYOUTS)
            return MergeResult::Full;
        current.swap(merged);
        return MergeResult::Saved;
    }

    inline Collection Read(const nlohmann::json& layout)
    {
        Collection result;
        const auto saved = layout.find("saved");
        if (saved == layout.end() || !saved->is_object())
            return result;
        for (auto entry = saved->begin(); entry != saved->end(); ++entry)
        {
            if (result.size() == MAX_LAYOUTS)
                break;
            const auto& value = entry.value();
            if (NameError(entry.key()) || !value.is_object())
                continue;
            const auto number = [&](const char* key) {
                const auto it = value.find(key);
                return it != value.end() && it->is_number() ? it->get<float>() : 0.0f;
            };
            const LayoutMath::Sizes sizes{number("panel"), number("timeline"), number("timelineWithGraph"),
                                          value.contains("vegasTimeline") && value["vegasTimeline"] == true};
            if (!ValidSizes(sizes))
                continue;
            Profile profile{sizes};
            if (const auto shortcuts = value.find("shortcuts"); shortcuts != value.end())
                profile.shortcuts = ReadShortcuts(*shortcuts);
            result.emplace(entry.key(), std::move(profile));
        }
        return result;
    }

    inline nlohmann::json Write(const Collection& layouts)
    {
        auto out = nlohmann::json::object();
        for (const auto& [name, profile] : layouts)
        {
            const auto& sizes = profile.sizes;
            auto& saved = out[name];
            saved = {{"panel", sizes.panel}, {"timeline", sizes.timeline},
                     {"timelineWithGraph", sizes.timelineWithGraph}, {"vegasTimeline", sizes.vegasTimeline}};
            if (profile.shortcuts)
                saved["shortcuts"] = *profile.shortcuts;
        }
        return out;
    }
}  // namespace IWXMVM::UI::SavedLayouts
