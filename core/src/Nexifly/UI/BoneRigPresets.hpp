#pragma once

#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <nlohmann/json.hpp>
#include "Types/BoneCamera.hpp"

namespace IWXMVM::UI::BoneRigPresets
{
    // Portable framing, not a scene binding: target, bone, turn mode and steady settings belong to the shot.
    struct Rig
    {
        glm::vec3 offset{}, rotation{};
        float fov{};
        bool operator==(const Rig&) const = default;
    };

    inline constexpr std::array builtin{
        std::pair{"Close follow", Rig{{-24, 0, 8}, {8, 0, 0}, 75}},
        std::pair{"Left shoulder", Rig{{-48, 16, 12}, {12, -18, 0}, 65}},
        std::pair{"Right shoulder", Rig{{-48, -16, 12}, {12, 18, 0}, 65}},
        std::pair{"Wide rear follow", Rig{{-116, 0, 32}, {14, 0, 0}, 82}},
    };

    inline Types::BoneCameraSettings Apply(Types::BoneCameraSettings base, const Rig& rig)
    {
        base.positionOffset = rig.offset;
        base.rotationOffset = rig.rotation;
        base.fov = rig.fov;
        return base;
    }

    inline Rig Capture(const Types::BoneCameraSettings& settings)
    {
        return {settings.positionOffset, settings.rotationOffset, settings.fov};
    }

    inline bool Valid(const Rig& rig)
    {
        const auto finite = [](const glm::vec3& v) {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        };
        // Keep authored full turns and offsets (not just the display knobs' ranges), but reject unusable fields.
        return finite(rig.offset) && finite(rig.rotation) && std::isfinite(rig.fov) && rig.fov >= 1.f && rig.fov <= 160.f;
    }

    inline std::optional<Rig> Decode(const nlohmann::json& entry)
    {
        if (!entry.is_object())
            return {};
        const auto triples = [&](const char* key) -> std::optional<glm::vec3> {
            const auto it = entry.find(key);
            if (it == entry.end() || !it->is_array() || it->size() != 3)
                return {};
            glm::vec3 values{};
            for (int i = 0; i < 3; ++i)
            {
                if (!(*it)[i].is_number())
                    return {};
                values[i] = (*it)[i].get<float>();
            }
            return values;
        };
        const auto offset = triples("offset"), rotation = triples("rotation");
        const auto fov = entry.find("fov");
        if (!offset || !rotation || fov == entry.end() || !fov->is_number())
            return {};
        const Rig rig{*offset, *rotation, fov->get<float>()};
        return Valid(rig) ? std::optional(rig) : std::nullopt;
    }

    inline nlohmann::json Encode(const Rig& rig)
    {
        return {{"offset", {rig.offset.x, rig.offset.y, rig.offset.z}},
                {"rotation", {rig.rotation.x, rig.rotation.y, rig.rotation.z}},
                {"fov", rig.fov}};
    }

    inline std::optional<std::string> Name(std::string_view input)
    {
        constexpr std::string_view white = " \r\n\t";
        const auto start = input.find_first_not_of(white);
        if (start == std::string_view::npos)
            return {};
        input = input.substr(start, input.find_last_not_of(white) + 1 - start);
        if (input.size() > 63)
            return {};
        // No ImGui ID suffixes, broken UTF-8 or control characters in the visible labels.
        for (unsigned char c : input)
            if (c == '#' || c < 32 || c == 127)
                return {};
        const auto encoded = nlohmann::json(input).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        if (nlohmann::json::parse(encoded).get<std::string>() != input)
            return {};
        return std::string(input);
    }

    inline bool SameName(std::string_view a, std::string_view b)
    {
        if (a.size() != b.size())
            return false;
        const auto lower = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
        for (std::size_t i = 0; i < a.size(); ++i)
            if (lower(a[i]) != lower(b[i]))
                return false;
        return true;
    }

    inline bool Taken(const nlohmann::json& collection, std::string_view name)
    {
        for (const auto& [label, _] : builtin)
            if (SameName(label, name))
                return true;
        if (collection.is_object())
            for (const auto& [label, _] : collection.items())
                if (SameName(label, name))
                    return true;
        return false;
    }
}
