#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <nlohmann/json.hpp>

namespace IWXMVM::Components::KeyReadValidation
{
    inline std::optional<std::uint32_t> Tick(const nlohmann::json& object)
    {
        if (!object.is_object()) return {};
        const auto at = object.find("tick");
        if (at == object.end() || !at->is_number_integer() || *at < 0 ||
            *at > std::numeric_limits<std::uint32_t>::max())
            return {};
        return at->get<std::uint32_t>();
    }

    inline bool Numbers(const nlohmann::json& values, std::size_t expected)
    {
        return values.is_array() && values.size() >= expected &&
               std::all_of(values.begin(), values.begin() + expected,
                           [](const auto& value) { return value.is_number() && std::isfinite(value.template get<float>()); });
    }
}
