#pragma once
#include "LookVariant.hpp"
#include <algorithm>
#include <array>
#include <cstdint>

namespace IWXMVM::UI::LookEditHistory
{
    struct Scope
    {
        std::string replay;
        std::string film;
        std::uint64_t epoch;
    };

    inline bool SameReplay(const Scope& expected, const Scope& actual)
    {
        return !expected.replay.empty() && !expected.film.empty() && expected.replay == actual.replay &&
               expected.film == actual.film && expected.epoch == actual.epoch;
    }

    struct Change
    {
        nlohmann::json before;
        nlohmann::json after;
    };

    inline std::optional<Change> ScreenChange(const nlohmann::json& current, const nlohmann::json& saved,
                                              std::string_view replay, std::string_view map, bool includeDryZone)
    {
        if (!VariantScreenLook::Validate({{"replay", replay}, {"state", saved}}, replay, map))
            return std::nullopt;
        Change changed{{{"weather", nlohmann::json::object()}, {"light", nlohmann::json::object()}},
                        {{"weather", nlohmann::json::object()}, {"light", nlohmann::json::object()}}};
        for (const char* group : {"weather", "light"})
            for (const auto& [name, value] : saved.at(group).items())
            {
                if (!includeDryZone && std::string_view(name).starts_with("dry"))
                    continue;
                if (const auto old = current.at(group).find(name); old != current.at(group).end() && *old != value)
                {
                    changed.before[group][name] = *old;
                    changed.after[group][name] = value;
                }
            }
        return changed;
    }

    inline nlohmann::json WithScreenChanges(nlohmann::json current, const nlohmann::json& change)
    {
        for (const char* group : {"weather", "light"})
            current.at(group).update(change.at(group));
        return current;
    }

    inline bool ValidFogSettings(const nlohmann::json& settings)
    {
        if (!settings.is_object() || !settings.contains("on") || !settings["on"].is_boolean() ||
            !settings.contains("set") || !settings["set"].is_boolean())
            return false;
        constexpr std::array fields{"start", "halfDistance", "baseHeight", "halfHeight", "sunPitch", "sunYaw",
            "sunInnerAngle", "sunOuterAngle", "opacity", "sunOpacity", "brightness", "sunBrightness"};
        const auto finite = [](const auto& value) {
            return value.is_number() && std::isfinite(value.template get<float>());
        };
        for (const auto name : fields)
        {
            const auto found = settings.find(name);
            if (found == settings.end() || !finite(*found))
                return false;
        }
        for (const auto name : {"color", "sunColor"})
        {
            const auto found = settings.find(name);
            if (found == settings.end() || !found->is_array() || found->size() != 3 ||
                !std::ranges::all_of(*found, finite))
                return false;
        }
        return true;
    }

    inline constexpr std::size_t MAX_LAYERS = 64;

    // Read/publish exactly one entry; the caller supplies its owning replay key.
    inline const nlohmann::json* ReadLayers(const nlohmann::json& films, const std::string& film)
    {
        static const auto empty = nlohmann::json::array();
        if (!films.is_object() || film.empty())
            return nullptr;
        const auto found = films.find(film);
        if (found == films.end())
            return &empty;
        if (!found->is_array() || found->size() > MAX_LAYERS)
            return nullptr;
        return &*found;
    }

    // Old entries identify only a file path, not a map. Keep them available for
    // explicit recovery, never as a fallback while rendering a different map.
    inline constexpr char TIMED_LOOKS[] = "layersByReplay";
    inline const nlohmann::json* FindTimedLayers(const nlohmann::json& edit, const std::string& replay)
    {
        if (!edit.is_object() || replay.empty()) return nullptr;
        const auto entries = edit.find(TIMED_LOOKS);
        return entries == edit.end() ? nullptr : ReadLayers(*entries, replay);
    }

    inline const nlohmann::json* LegacyLayersForImport(const nlohmann::json& edit, const Scope& scope)
    {
        if (!edit.is_object() || scope.replay.empty() || scope.film.empty()) return nullptr;
        const auto scoped = edit.find(TIMED_LOOKS);
        if (scoped != edit.end() && (!scoped->is_object() || scoped->contains(scope.replay)))
            return nullptr;
        const auto legacy = edit.find("films");
        const auto* rows = legacy != edit.end() ? ReadLayers(*legacy, scope.film) : nullptr;
        return rows && !rows->empty() ? rows : nullptr;
    }

    inline bool ReplaceLayers(nlohmann::json& films, const std::string& film, const nlohmann::json& layers)
    {
        if (!films.is_object() || film.empty() || !layers.is_array() || layers.size() > MAX_LAYERS)
            return false;
        if (layers.empty()) films.erase(film);
        else films[film] = layers;
        return true;
    }
}
