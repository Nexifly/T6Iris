#pragma once
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace IWXMVM::Types::TrackFolderMembership
{
    inline constexpr std::size_t MaxName = 48;

    // One level inside a native group, never grammar for a path or nesting.
    inline std::optional<std::string> Name(std::string_view name)
    {
        const auto first = name.find_first_not_of(' ');
        if (first == name.npos) return std::string{};
        name = name.substr(first, name.find_last_not_of(' ') - first + 1);
        if (name.size() > MaxName || name.find("##") != name.npos) return std::nullopt;
        for (std::size_t i = 0; i < name.size();)
        {
            const auto lead = static_cast<unsigned char>(name[i++]);
            if (lead < 0x80)
            {
                if (lead < 0x20 || lead == 0x7f) return std::nullopt;
                continue;
            }
            const unsigned n = lead >= 0xc2 && lead <= 0xdf ? 1
                             : lead >= 0xe0 && lead <= 0xef ? 2
                             : lead >= 0xf0 && lead <= 0xf4 ? 3 : 0;
            if (!n || n > name.size() - i) return std::nullopt;
            unsigned cp = lead & ((1u << (6u - n)) - 1u);
            for (unsigned j = 0; j < n; ++j)
            {
                const auto c = static_cast<unsigned char>(name[i++]);
                if ((c & 0xc0) != 0x80) return std::nullopt;
                cp = (cp << 6) | (c & 0x3f);
            }
            if ((cp >= 0x80 && cp <= 0x9f) || (n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) ||
                (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff)
                return std::nullopt;
        }
        return std::string(name);
    }

    template<class Json>
    void Write(Json& node, std::string_view folder)
    {
        if (const auto valid = Name(folder); valid && !valid->empty()) node["timelineFolder"] = *valid;
    }

    template<class Json>
    std::string Read(const Json& node)
    {
        const auto found = node.find("timelineFolder");
        return found == node.end() || !found->is_string() ? std::string{}
            : Name(found->template get_ref<const std::string&>()).value_or(std::string{});
    }

    // Stable member ordering: no changes to the native scene order and no cross-group nesting.
    template<class Row>
    auto Partition(std::span<const Row* const> rows)
    {
        std::map<std::string, std::vector<const Row*>, std::less<>> groups;
        for (const auto* row : rows)
            if (row) groups[row->timelineFolder].push_back(row);
        return groups;
    }
}
