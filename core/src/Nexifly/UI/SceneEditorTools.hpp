#pragma once

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace IWXMVM::UI::SceneEditorTools
{
    // Everything here is local editor state. The scene note, in contrast, is part of the prop's saved data.
    inline std::optional<std::uint32_t> viewportSelectionLock;
    inline std::optional<std::uint32_t> axisLockProp;
    inline std::array<bool, 3> axisLocks{};

    inline bool AllowsViewportPick(std::uint32_t actor)
    {
        return !viewportSelectionLock || *viewportSelectionLock == actor;
    }

    inline bool AxisLocked(std::uint32_t prop, int axis)
    {
        return axisLockProp == prop && axis >= 0 && axis < static_cast<int>(axisLocks.size()) && axisLocks[axis];
    }

    inline void ClearTransientSelection()
    {
        viewportSelectionLock.reset();
        axisLockProp.reset();
        axisLocks = {};
    }

    struct Transform
    {
        std::array<float, 3> position;
        std::array<float, 3> angles;
        float scale;
        bool operator==(const Transform&) const = default;
    };

    inline constexpr std::string_view TRANSFORM_HEADER = "T6Iris Prop Transform 1";

    inline bool ReadFinite(std::string_view& text, float& value)
    {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == text.npos)
            return false;
        text.remove_prefix(first);
        const auto last = text.find_first_of(" \t\r\n");
        const auto token = text.substr(0, last);
        const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), value);
        if (error != std::errc{} || end != token.data() + token.size() || !std::isfinite(value))
            return false;
        text.remove_prefix(token.size());
        return true;
    }

    inline bool ReadLabel(std::string_view& text, std::string_view label)
    {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == text.npos)
            return false;
        text.remove_prefix(first);
        if (!text.starts_with(label))
            return false;
        text.remove_prefix(label.size());
        return !text.empty() && (text.front() == ' ' || text.front() == '\t');
    }

    inline std::optional<Transform> ParseTransform(std::string_view text, float minScale, float maxScale)
    {
        if (text.size() > 512 || !text.starts_with(TRANSFORM_HEADER))
            return std::nullopt;
        text.remove_prefix(TRANSFORM_HEADER.size());
        if (text.empty() || (text.front() != '\n' && text.front() != '\r'))
            return std::nullopt;
        Transform result{};
        if (!ReadLabel(text, "Position XYZ:"))
            return std::nullopt;
        for (auto& value : result.position)
            if (!ReadFinite(text, value) || std::abs(value) > 1048576.0f)
                return std::nullopt;
        if (!ReadLabel(text, "Rotation Pitch Yaw Roll:"))
            return std::nullopt;
        for (auto& value : result.angles)
            if (!ReadFinite(text, value) || std::abs(value) > 100000.0f)
                return std::nullopt;
        if (!ReadLabel(text, "Scale:") || !ReadFinite(text, result.scale) ||
            result.scale < minScale || result.scale > maxScale || text.find_first_not_of(" \t\r\n") != text.npos)
            return std::nullopt;
        return result;
    }

}  // namespace IWXMVM::UI::SceneEditorTools
