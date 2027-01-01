#pragma once

#include <filesystem>
#include <string_view>
#include "nlohmann/json.hpp"

namespace IWXMVM::Components::ReplayTimelineOwnership
{
    inline constexpr std::string_view IdentityField = "replayIdentity";

    inline std::filesystem::path CanonicalFilm(const std::filesystem::path& film)
    {
        if (film.empty())
            return {};
        std::error_code error;
        auto normalized = std::filesystem::canonical(film, error);
        if (error)
            return {};
        return normalized.make_preferred();
    }

    inline bool Matches(const nlohmann::json& document, std::string_view identity)
    {
        const auto found = document.find(IdentityField);
        return !identity.empty() && found != document.end() && found->is_string() &&
               found->get_ref<const std::string&>() == identity;
    }
}
