#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace IWXMVM::UI::ActorPresetNaming
{
    // The editor's fixed-size UTF-8 name field reserves its last byte for '\0'.
    inline constexpr std::size_t MAX_NAME = 63;

    inline bool Valid(std::string_view value)
    {
        return !value.empty() && value.size() <= MAX_NAME && value.front() != ' ' && value.back() != ' ' &&
               value.find("##") == value.npos &&
               std::ranges::none_of(value, [](unsigned char c){ return c < 32 || c == 127; });
    }

    inline std::string Suggest(std::string_view actor, bool look, const std::vector<std::string>& existing)
    {
        const std::string base(Valid(actor) ? actor : (look ? "Actor look" : "Animation clips"));
        if (std::ranges::find(existing, base) == existing.end()) return base;
        for (std::size_t i = 2;; ++i)
        {
            const auto suffix = " " + std::to_string(i);
            auto end = std::min(base.size(), MAX_NAME - suffix.size());
            while (end < base.size() && end && (static_cast<unsigned char>(base[end]) & 0xc0) == 0x80)
                --end;
            const auto candidate = base.substr(0,end) + suffix;
            if (std::ranges::find(existing,candidate) == existing.end()) return candidate;
        }
    }

    inline bool CanSave(bool look, bool hasBody, bool hasFace) { return look || hasBody || hasFace; }
    inline bool Submit(std::string_view name, bool exists, bool clicked, bool entered)
    {
        return Valid(name) && (clicked || (entered && !exists));
    }
}
