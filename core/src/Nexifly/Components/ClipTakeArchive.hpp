#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>
#include "Nexifly/Types/ClipTakeChoice.hpp"

namespace IWXMVM::ClipTakeArchive
{
    inline constexpr std::size_t MaxClipChoices = 12;
    inline constexpr std::size_t MaxSceneChoices = 1024;
    inline constexpr std::size_t MaxAnimationName = 256;
    inline constexpr double MaxOffsetSeconds = 7.0 * 24.0 * 60.0 * 60.0;
    inline constexpr auto ScopeField = "clipTakeScope";
    inline constexpr auto TakeField = "alternateAnimationTakes";

    enum class Track { Body, Face };

    using Choice = Types::ClipTakeChoice;

    // Limit recovered/serialized alternates independently of the number of authored actors and clips in the scene.
    struct Budget
    {
        std::size_t remaining = MaxSceneChoices;

        bool Take()
        {
            if (!remaining) return false;
            --remaining;
            return true;
        }
    };

    inline bool ValidName(std::string_view name)
    {
        // Archive engine/catalog identifiers, not arbitrary labels or ImGui ID suffixes.
        return !name.empty() && name.size() <= MaxAnimationName && name.find("##") == name.npos &&
               std::ranges::all_of(name, [](unsigned char c) { return c > 32 && c < 127; });
    }

    inline bool ValidOffset(double seconds)
    {
        return std::isfinite(seconds) && seconds >= 0.0 && seconds <= MaxOffsetSeconds;
    }

    inline bool ValidChoice(const Choice& choice)
    {
        return ValidName(choice.animation) && ValidOffset(choice.offset);
    }

    // A scope token for one local replay, not a security/authentication primitive. Callers supply the verified game,
    // normalized local replay path and a stable identity for the recording that excludes mutable scene trailers.
    // Never fall back to a display name, process id or unresolved path. No private paths are written by this helper.
    inline std::string ReplayKey(std::string_view game, std::string_view normalizedPath,
                                 std::string_view sourceSignature)
    {
        if (game.empty() || normalizedPath.empty() || sourceSignature.empty()) return {};
        std::uint64_t hash = 14695981039346656037ull;
        const auto append = [&](std::string_view value) {
            auto length = static_cast<std::uint64_t>(value.size());
            for (int i = 0; i < 8; ++i, length >>= 8)
                hash = (hash ^ (length & 255u)) * 1099511628211ull;
            for (const unsigned char c : value)
                hash = (hash ^ c) * 1099511628211ull;
        };
        append(game);
        append(normalizedPath);
        append(sourceSignature);
        std::string key(16, '0');
        for (auto it = key.rbegin(); it != key.rend(); ++it, hash >>= 4)
            *it = "0123456789abcdef"[hash & 15u];
        return key;
    }

    inline bool ValidKey(std::string_view key)
    {
        return key.size() == 16 && std::ranges::all_of(key, [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
    }

    inline bool HasVersionOne(const nlohmann::json& node)
    {
        const auto version = node.find("version");
        return node.is_object() && version != node.end() && version->is_number_integer() && *version == 1;
    }

    inline void StampScope(nlohmann::json& scene, std::string_view key)
    {
        if (!scene.is_object()) return;
        if (ValidKey(key))
            scene[ScopeField] = {{"version", 1}, {"replay", key}};
        else
            scene.erase(ScopeField);
    }

    inline bool ScopeMatches(const nlohmann::json& scene, std::string_view expected)
    {
        if (!scene.is_object() || !ValidKey(expected)) return false;
        const auto scope = scene.find(ScopeField);
        if (scope == scene.end() || !HasVersionOne(*scope)) return false;
        const auto key = scope->find("replay");
        return key != scope->end() && key->is_string() && key->get_ref<const std::string&>() == expected;
    }

    inline std::string_view StoredKey(const nlohmann::json& scene)
    {
        if (!scene.is_object()) return {};
        const auto scope = scene.find(ScopeField);
        if (scope == scene.end() || !HasVersionOne(*scope)) return {};
        const auto key = scope->find("replay");
        if (key == scope->end() || !key->is_string()) return {};
        const auto& value = key->get_ref<const std::string&>();
        return ValidKey(value) ? std::string_view(value) : std::string_view();
    }

    inline void StripFromScene(nlohmann::json& scene)
    {
        if (!scene.is_object()) return;
        scene.erase(ScopeField);
        const auto actors = scene.find("actors");
        if (actors == scene.end() || !actors->is_array()) return;
        for (auto& actor : *actors)
        {
            if (!actor.is_object()) continue;
            for (const auto field : {"clips", "faceClips"})
            {
                const auto clips = actor.find(field);
                if (clips == actor.end() || !clips->is_array()) continue;
                for (auto& clip : *clips)
                    if (clip.is_object()) clip.erase(TakeField);
            }
        }
    }

    inline std::string_view TrackName(Track track)
    {
        return track == Track::Body ? "body" : "face";
    }

    // Alternates are attached to the authored clip JSON node in the owning actor's body/face array. Actor IDs are
    // remapped on load and clip IDs are assigned on normalization, so neither is a persistent sidecar lookup key.
    // Never write active animation/offset/loop, track timing or other clip fields through this helper.
    inline void Write(nlohmann::json& clip, Track track, std::string_view active,
                      std::span<const Choice> choices, Budget& budget)
    {
        if (!clip.is_object()) return;
        clip.erase(TakeField);
        if (choices.size() > MaxClipChoices) return;
        auto rows = nlohmann::json::array();
        std::vector<std::string_view> names;
        for (const auto& choice : choices)
        {
            if (choice.animation == active || !ValidChoice(choice) ||
                std::ranges::find(names, choice.animation) != names.end())
                continue;
            if (!budget.Take()) break;
            names.emplace_back(choice.animation);
            rows.push_back({{"animation", choice.animation}, {"offset", choice.offset}, {"loop", choice.loop}});
        }
        if (!rows.empty())
            clip[TakeField] = {{"version", 1}, {"track", TrackName(track)}, {"choices", std::move(rows)}};
    }

    // A mismatched or unknown scope leaves the active clip untouched. Wrong node type, version or track drops the
    // optional archive; individual invalid rows do not disable valid siblings. This consumes only bounded DOM rows.
    inline std::vector<Choice> Read(const nlohmann::json& clip, bool scopeMatches, Track track,
                                    std::string_view active, Budget& budget)
    {
        std::vector<Choice> result;
        if (!scopeMatches || !budget.remaining || !clip.is_object()) return result;
        const auto archive = clip.find(TakeField);
        if (archive == clip.end() || !HasVersionOne(*archive)) return result;
        const auto storedTrack = archive->find("track"), choices = archive->find("choices");
        if (storedTrack == archive->end() || !storedTrack->is_string() ||
            storedTrack->get_ref<const std::string&>() != TrackName(track) ||
            choices == archive->end() || !choices->is_array() || choices->size() > MaxClipChoices)
            return result;
        for (const auto& row : *choices)
        {
            if (!row.is_object()) continue;
            const auto animation = row.find("animation"), offset = row.find("offset"), loop = row.find("loop");
            if (animation == row.end() || !animation->is_string() ||
                offset == row.end() || !offset->is_number() || loop == row.end() || !loop->is_boolean())
                continue;
            const auto& name = animation->get_ref<const std::string&>();
            const auto seconds = offset->get<double>();
            if (name == active || !ValidName(name) || !ValidOffset(seconds) ||
                std::ranges::find(result, name, &Choice::animation) != result.end())
                continue;
            if (!budget.Take()) break;
            result.push_back({name, static_cast<float>(seconds), loop->get<bool>()});
        }
        return result;
    }

    struct Selection
    {
        Choice selected;
        std::vector<Choice> alternates;
    };

    // Only an explicit UI selection may change these three source fields. The caller separately proves that the
    // chosen animation is compatible; clone/split/retime policies belong to the authored clip editor.
    inline std::optional<Selection> Select(const Choice& current, std::span<const Choice> prior,
                                           std::string_view wanted, bool defaultLoop)
    {
        if (wanted == current.animation || !ValidName(wanted) || prior.size() > MaxClipChoices) return std::nullopt;
        Selection outcome{{std::string(wanted), 0.0f, defaultLoop}, {}};
        if (ValidChoice(current)) outcome.alternates.push_back(current);
        bool hadSavedChoice = false;
        for (const auto& old : prior)
        {
            if (!ValidChoice(old) || old.animation == current.animation) continue;
            if (old.animation == wanted)
            {
                if (!hadSavedChoice) outcome.selected = old;
                hadSavedChoice = true;
            }
            else if (outcome.alternates.size() < MaxClipChoices &&
                     std::ranges::find(outcome.alternates, old.animation, &Choice::animation) ==
                         outcome.alternates.end())
                outcome.alternates.push_back(old);
        }
        return outcome;
    }
}
