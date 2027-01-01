#pragma once
#include <cmath>
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace IWXMVM::UI::VariantScreenLook
{
    // A scene variant carries the existing weather and screen-light controls; autonomous
    // engine DVARs, game fog and authored timed layers are outside this transaction.
    inline bool Validate(const nlohmann::json& look, std::string_view expectedReplay, std::string_view expectedMap)
    {
        if (expectedReplay.empty() || expectedMap.empty() || !look.is_object()) return false;
        const auto identity = look.find("replay");
        if (identity == look.end() || !identity->is_string() ||
            identity->get_ref<const std::string&>() != expectedReplay) return false;
        const auto state = look.find("state");
        if (state == look.end() || !state->is_object()) return false;
        const auto sky = state->find("weather"), light = state->find("light");
        if (sky == state->end() || !sky->is_object() || sky->empty() || sky->size() > 64 ||
            light == state->end() || !light->is_object() || light->empty() || light->size() > 24) return false;
        for (const auto& [name, value] : sky->items())
        {
            if (name == "round")
            {
                if (!value.is_boolean()) return false;
            }
            else if (name == "dryMap")
            {
                if (!value.is_string() || (!value.get_ref<const std::string&>().empty() &&
                    value.get_ref<const std::string&>() != expectedMap)) return false;
            }
            else if (!value.is_number() || !std::isfinite(value.get<float>())) return false;
        }
        for (const auto& [name, value] : light->items())
            if (!value.is_number() || !std::isfinite(value.get<float>())) return false;
        return true;
    }
}

namespace IWXMVM::UI
{
    std::optional<nlohmann::json> CaptureVariantLook(std::string_view replayKey);
    bool ValidateVariantLook(const nlohmann::json&, std::string_view replayKey, std::string_view map);
    bool ApplyVariantLook(std::string_view replayKey, const nlohmann::json&);
}

