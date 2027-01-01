#pragma once
#include <array>
#include <string_view>

namespace IWXMVM::Components::Markers
{
    enum class Category { General, Shot, Action, Audio, Review };
    inline constexpr std::array CATEGORIES{Category::General, Category::Shot, Category::Action, Category::Audio,
                                           Category::Review};
    inline constexpr std::string_view CategoryName(Category category)
    {
        switch (category)
        {
            case Category::Shot: return "Shot";
            case Category::Action: return "Action";
            case Category::Audio: return "Audio";
            case Category::Review: return "Review";
            default: return "General";
        }
    }
    inline constexpr Category CategoryFromName(std::string_view name)
    {
        for (const auto category : CATEGORIES)
            if (CategoryName(category) == name) return category;
        return Category::General;
    }
}
