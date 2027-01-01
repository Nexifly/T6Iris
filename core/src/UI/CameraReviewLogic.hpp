#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace IWXMVM::UI::CameraReviewLogic
{
    struct Guide
    {
        float left, top, width, height;
    };

    // Center a guide of the requested display ratio inside the existing picture.
    inline std::optional<Guide> FitGuide(float width, float height, float aspect)
    {
        if (!(width > 0 && height > 0 && aspect > 0) ||
            !std::isfinite(width) || !std::isfinite(height) || !std::isfinite(aspect))
            return std::nullopt;
        const auto insideWidth = std::min(width, height * aspect);
        const auto insideHeight = std::min(height, width / aspect);
        return Guide{0.5f * (width - insideWidth), 0.5f * (height - insideHeight), insideWidth, insideHeight};
    }

    inline bool IsInHold(std::uint32_t tick, std::uint32_t first, std::uint32_t next)
    {
        return tick >= first && tick < next;
    }

    enum class CutSide { Outgoing, Edge, Incoming };

    inline CutSide SideOf(std::uint32_t tick, std::uint32_t cut)
    {
        return tick < cut ? CutSide::Outgoing : tick == cut ? CutSide::Edge : CutSide::Incoming;
    }

    inline std::uint32_t TickDistance(std::uint32_t a, std::uint32_t b)
    {
        return std::max(a, b) - std::min(a, b);
    }

    // A readout near an actual change of camera, not a claim about which frames are rendered.
    inline bool NearShutterEdge(std::uint32_t tick, std::uint32_t cut, float seconds, int fps, int maxFrames)
    {
        if (!(seconds > 0.0f) || !std::isfinite(seconds) || fps <= 0 || maxFrames <= 0)
            return false;
        const auto frameMs = std::max(1000 / fps, 1);
        const double exposureMs = std::min(1000.0 * seconds, static_cast<double>(frameMs) * maxFrames);
        return static_cast<double>(TickDistance(tick, cut)) <= std::max(1.0, std::round(exposureMs));
    }

    struct ShotDuration
    {
        double seconds;
        std::optional<double> nominalFrames;
    };

    inline std::optional<ShotDuration> Duration(std::uint32_t first, std::uint32_t last, int fps)
    {
        if (last <= first)
            return std::nullopt;
        const double seconds = static_cast<double>(last - first) / 1000.0;
        return ShotDuration{seconds, fps > 0 ? std::optional<double>{seconds * fps} : std::nullopt};
    }

    inline bool ValidFov(float fov)
    {
        return fov >= 1.0f && fov <= 179.0f;
    }
}
