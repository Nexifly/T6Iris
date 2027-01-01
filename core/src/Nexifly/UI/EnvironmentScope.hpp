#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

namespace IWXMVM::UI::EnvironmentScope
{
    inline constexpr float DEFAULT_ROOF_PROTECTION = 1.0f;

    template <typename Weather>
    inline Weather DefaultWeather()
    {
        Weather weather{};
        weather.shelter = DEFAULT_ROOF_PROTECTION;
        return weather;
    }

    // The length prefix keeps map and replay names unambiguous without rewriting existing paths.
    inline std::string DemoKey(std::string_view map, std::string_view replay)
    {
        if (map.empty() || replay.empty()) return {};
        return std::to_string(map.size()) + ':' + std::string(map) + std::string(replay);
    }

    inline const nlohmann::json* SavedLook(const nlohmann::json& weather, const std::string& key)
    {
        if (key.empty() || !weather.is_object()) return nullptr;
        const auto environment = weather.find("environment");
        if (environment == weather.end() || !environment->is_object()) return nullptr;
        const auto looks = environment->find("baseByReplay");
        if (looks == environment->end() || !looks->is_object()) return nullptr;
        const auto look = looks->find(key);
        return look != looks->end() && look->is_object() ? &*look : nullptr;
    }

    inline float LayerWeight(std::uint32_t tick, std::uint32_t start, std::uint32_t end, float fadeSeconds)
    {
        if (tick < start || tick >= end || end <= start) return 0.0f;
        if (!std::isfinite(fadeSeconds)) fadeSeconds = 0.0f;
        const float fade = std::min(std::clamp(fadeSeconds, 0.0f, 5.0f) * 1000.0f,
                                    static_cast<float>(end - start) * 0.5f);
        if (fade <= 0.0f) return 1.0f;
        return std::clamp(static_cast<float>(std::min(tick - start, end - tick)) / fade, 0.0f, 1.0f);
    }

    struct LayerRange
    {
        std::uint32_t start;
        std::uint32_t end;
        float fadeSeconds;
        bool operator==(const LayerRange&) const = default;
    };

    inline std::optional<LayerRange> ReadLayerRange(const nlohmann::json& layer)
    {
        if (!layer.is_object() || !layer.contains("start") || !layer.contains("end") ||
            !layer["start"].is_number_unsigned() || !layer["end"].is_number_unsigned())
            return std::nullopt;
        const auto start = layer["start"].get<std::uint64_t>(), end = layer["end"].get<std::uint64_t>();
        if (end <= start || end > std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
        auto fade = layer.contains("fade") && layer["fade"].is_number() ? layer["fade"].get<float>() : 0.0f;
        if (!std::isfinite(fade)) fade = 0.0f;
        return LayerRange{static_cast<std::uint32_t>(start), static_cast<std::uint32_t>(end),
                          std::clamp(fade, 0.0f, 5.0f)};
    }

    inline std::uint32_t FadeInEnd(LayerRange range)
    {
        return range.start + std::min((range.end - range.start) / 2,
                                      static_cast<std::uint32_t>(std::lround(range.fadeSeconds * 1000.0f)));
    }

    inline std::optional<LayerRange> DuplicateAt(LayerRange source, std::uint32_t at, std::uint32_t limit)
    {
        if (source.end <= source.start || at >= limit || source.end - source.start > limit - at)
            return std::nullopt;
        return LayerRange{at, at + (source.end - source.start), source.fadeSeconds};
    }

    inline bool CanJump(bool capturing, bool restarting, bool rewinding, bool forwardSeeking)
    {
        return !capturing && !restarting && !rewinding && !forwardSeeking;
    }

    inline bool CanPreview(bool paused, bool capturing, bool restarting, bool rewinding,
                           bool forwardSeeking = false)
    {
        return paused && CanJump(capturing, restarting, rewinding, forwardSeeking);
    }

    inline float MixAngle(float from, float to, float weight)
    {
        const float mixed = std::fmod(from + std::remainder(to - from, 360.0f) * weight, 360.0f);
        return mixed < 0 ? mixed + 360.0f : mixed;
    }
}
