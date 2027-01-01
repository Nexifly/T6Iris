#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>

namespace IWXMVM::Components::SceneVariantTransaction
{
    enum class Part { Props, WorldMaterials, BaseLook };
    enum class Result { Applied, Invalid, RolledBack, RollbackIncomplete, ReplayChanged };
    inline constexpr std::array ORDER{Part::Props, Part::WorldMaterials, Part::BaseLook};

    // The editor supplies already-owned before/after mementos. Validation never writes. Both a refused
    // operation and an exception restore the attempted range in reverse (including the failed part).
    template<class Key, class Snapshot, class Current, class Validate, class Publish>
    Result Apply(const Key& key, const Snapshot& before, const Snapshot& next,
                 Current current, Validate validate, Publish publish)
    {
        if (current() != key)
            return Result::ReplayChanged;
        try
        {
            for (const auto part : ORDER)
                if (!validate(next, part))
                    return Result::Invalid;
        }
        catch (...)
        {
            return Result::Invalid;
        }
        if (current() != key)
            return Result::ReplayChanged;

        std::size_t attempted = 0;
        try
        {
            while (attempted < ORDER.size())
            {
                if (current() != key)
                    return Result::ReplayChanged;  // don't restore an old replay's data into its successor
                const auto part = ORDER[attempted++];
                if (!publish(next, part))
                    break;
                if (attempted == ORDER.size())
                    return current() == key ? Result::Applied : Result::ReplayChanged;
            }
        }
        catch (...)
        {
        }
        bool restored = true;
        while (attempted != 0)
        {
            if (current() != key)
                return Result::ReplayChanged;
            try
            {
                restored = publish(before, ORDER[--attempted]) && restored;
            }
            catch (...)
            {
                restored = false;
            }
        }
        return restored ? Result::RolledBack : Result::RollbackIncomplete;
    }

    inline bool InBounds(const nlohmann::json& value, double low, double high)
    {
        if (!value.is_number())
            return false;
        const auto number = value.get<double>();
        return std::isfinite(number) && low <= number && number <= high;
    }

    // LoadJson on the ordinary material path is intentionally tolerant. A combined variant instead
    // needs a strict check of every stored row before any of its parts are published.
    template<class IsMaterial, class IsLocalFile, class IsGlass>
    bool ValidWorldMaterials(const nlohmann::json& value, std::string_view map,
                             IsMaterial isMaterial, IsLocalFile isLocalFile, IsGlass isGlass)
    {
        if (!value.is_object())
            return false;
        if (value.empty())
            return true;  // intentional restore of all world texture overrides
        if (value.size() != 2 || !value.contains("map") || !value["map"].is_string() ||
            value["map"].get_ref<const std::string&>() != map ||
            !value.contains("slots") || !value["slots"].is_array() || value["slots"].empty() ||
            value["slots"].size() > 384)
            return false;
        std::map<std::string, std::set<unsigned>, std::less<>> seen;
        for (const auto& row : value["slots"])
        {
            if (!row.is_object() || row.size() != 3 || !row.contains("material") || !row["material"].is_string())
                return false;
            const auto& material = row["material"].get_ref<const std::string&>();
            if (!isMaterial(material))
                return false;
            auto& channels = seen[material];
            if (seen.size() > 128)
                return false;
            if (row.contains("semantic"))
            {
                if (!row["semantic"].is_number_unsigned() || !row.contains("replacement") ||
                    !row["replacement"].is_string())
                    return false;
                const auto channel = row["semantic"].get<std::uint64_t>();
                const auto& replacement = row["replacement"].get_ref<const std::string&>();
                if ((channel != 2 && channel != 5) || !channels.insert(static_cast<unsigned>(channel)).second ||
                    replacement == material ||
                    !(isLocalFile(replacement) || (isMaterial(replacement) && isGlass(material) == isGlass(replacement))))
                    return false;
            }
            else
            {
                if (!isGlass(material) || !channels.insert(0).second || !row.contains("tint") ||
                    !row["tint"].is_array() || row["tint"].size() != 3 || !row.contains("opacity") ||
                    !InBounds(row["opacity"], 0, 1))
                    return false;
                for (const auto& component : row["tint"])
                    if (!InBounds(component, 0, 1))
                        return false;
            }
        }
        return true;
    }

    inline constexpr std::size_t MAX_PROPS = 2048;
    inline constexpr unsigned VERSION = 2;

    inline bool ValidEnvelope(const nlohmann::json& root, std::string_view replay, std::string_view map)
    {
        if (replay.empty() || map.empty() || !root.is_object() || !root.contains("variantVersion") ||
            !root["variantVersion"].is_number_integer() || root["variantVersion"] != VERSION ||
            !root.contains("variantReplay") || !root["variantReplay"].is_string() ||
            root["variantReplay"].get_ref<const std::string&>() != replay ||
            !root.contains("variantMap") || !root["variantMap"].is_string() ||
            root["variantMap"].get_ref<const std::string&>() != map ||
            !root.contains("viewLook") || !root["viewLook"].is_object() ||
            !root.contains("worldMaterials") || !root["worldMaterials"].is_object() ||
            !root.contains("actors") || !root["actors"].is_array() || root["actors"].size() > MAX_PROPS)
            return false;
        std::set<std::uint32_t> ids;
        for (const auto& actor : root["actors"])
        {
            if (!actor.is_object() || !actor.contains("placedProp") || !actor["placedProp"].is_object())
                return false;
            const auto& prop = actor["placedProp"];
            if (!prop.contains("id") || !prop["id"].is_number_unsigned())
                return false;
            const auto id = prop["id"].get<std::uint64_t>();
            if (id == 0 || id > UINT32_MAX || !ids.insert(static_cast<std::uint32_t>(id)).second)
                return false;
        }
        return true;
    }
}  // namespace IWXMVM::Components::SceneVariantTransaction
