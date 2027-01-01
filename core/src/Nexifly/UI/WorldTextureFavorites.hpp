#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace IWXMVM::UI::WorldTextureFavorites
{
    inline std::string Key(std::string_view map, std::string_view channel, std::string_view texture)
    {
        return std::to_string(map.size()) + ':' + std::string(map) + std::to_string(channel.size()) + ':' +
               std::string(channel) + std::string(texture);
    }

    inline bool Contains(const std::vector<std::string>& favorites, const std::string& key)
    {
        return std::ranges::find(favorites, key) != favorites.end();
    }

    inline void Toggle(std::vector<std::string>& favorites, std::string key)
    {
        if (std::erase(favorites, key)) return;
        constexpr std::size_t limit = 256;
        if (favorites.size() >= limit)
            favorites.resize(limit - 1);
        favorites.insert(favorites.begin(), std::move(key));
    }
}
