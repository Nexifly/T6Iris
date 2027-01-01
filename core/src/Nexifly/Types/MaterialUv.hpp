#pragma once
#include <array>
#include <cmath>
#include <map>
#include <string>

namespace IWXMVM::Types::MaterialUv
{
    // Artist UV space: U right / V up, repeats and signed offsets in texture tiles.
    using Mapping = std::array<float, 4>;
    using Overrides = std::map<std::string, Mapping>;
    inline constexpr Mapping identity{1.f, 1.f, 0.f, 0.f};
    inline constexpr float minRepeat = .01f, maxRepeat = 128.f, maxOffset = 128.f;

    inline bool Valid(const Mapping& uv)
    {
        return std::isfinite(uv[0]) && std::isfinite(uv[1]) && std::isfinite(uv[2]) && std::isfinite(uv[3]) &&
               uv[0] >= minRepeat && uv[0] <= maxRepeat && uv[1] >= minRepeat && uv[1] <= maxRepeat &&
               std::abs(uv[2]) <= maxOffset && std::abs(uv[3]) <= maxOffset;
    }

    template<class Json> Overrides Read(const Json& obj)
    {
        Overrides out;
        if (!obj.is_object() || obj.size() > 128) return out;
        for (const auto& item : obj.items())
        {
            const auto& raw = item.value();
            if (item.key().size() > 512 || !raw.is_array() || raw.size() != 4) continue;
            Mapping value{};
            bool ok = true;
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                if (!raw[i].is_number()) { ok = false; break; }
                value[i] = raw[i].template get<float>();
            }
            if (ok && value != identity && Valid(value)) out.emplace(item.key(),value);
        }
        return out;
    }
}
