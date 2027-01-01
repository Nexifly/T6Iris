#pragma once

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

namespace IWXMVM::UI::TimelineFolderStyle
{
    inline constexpr std::size_t MAX_NAME = 48;
    inline constexpr std::array<std::string_view, 5> KNOWN{"actors", "killstreaks", "effects", "props", "lights"};
    using Color = std::array<int, 3>;
    struct Style
    {
        std::string name;
        std::optional<Color> color;
        bool collapsed = false;
        bool operator==(const Style&) const = default;
    };
    using Collection = std::map<std::string, Style, std::less<>>;

    inline bool ValidName(std::string_view name)
    {
        return name.size() <= MAX_NAME && name.find("##") == std::string_view::npos &&
               (name.empty() || (name.front() != ' ' && name.back() != ' ')) &&
               std::ranges::none_of(name, [](unsigned char c) { return c < 32 || c == 127; });
    }

    inline std::optional<Collection> Read(const nlohmann::json& document)
    {
        if (!document.is_object() || !document.contains("version") || document["version"] != 1 ||
            !document.contains("folders") || !document["folders"].is_object())
            return std::nullopt;
        Collection out;
        for (const auto key : KNOWN)
        {
            auto it = document["folders"].find(std::string(key));
            if (it == document["folders"].end() || !it->is_object()) continue;
            Style style;
            if (const auto name = it->find("name"); name != it->end() && name->is_string())
            {
                const auto& value = name->get_ref<const std::string&>();
                if (ValidName(value)) style.name = value;
            }
            if (const auto color = it->find("color"); color != it->end() && color->is_array() && color->size() == 3 &&
                std::ranges::all_of(*color, [](const auto& c) { return c.is_number_integer() && c >= 0 && c <= 255; }))
                style.color = color->get<Color>();
            if (const auto collapsed = it->find("collapsed"); collapsed != it->end() && collapsed->is_boolean())
                style.collapsed = collapsed->get<bool>();
            if (style != Style{}) out.emplace(key, std::move(style));
        }
        return out;
    }

    inline nlohmann::json Set(nlohmann::json document, const std::string& key, const Style& style)
    {
        // Merge only fields this build understands; preserve unfamiliar fields in existing folders.
        auto& folders = document.at("folders");
        auto entry = nlohmann::json::object();
        if (const auto existing = folders.find(key); existing != folders.end() && existing->is_object())
            entry = *existing;
        if (!style.name.empty()) entry["name"] = style.name;
        else entry.erase("name");
        if (style.color) entry["color"] = *style.color;
        else entry.erase("color");
        if (style.collapsed) entry["collapsed"] = true;
        else entry.erase("collapsed");
        if (entry.empty()) folders.erase(key);
        else folders[key] = std::move(entry);
        return document;
    }

    inline nlohmann::json Empty()
    {
        return {{"version", 1}, {"folders", nlohmann::json::object()}};
    }
}
