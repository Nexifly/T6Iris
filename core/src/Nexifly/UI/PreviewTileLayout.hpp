#pragma once

#include <algorithm>
#include <cmath>

namespace IWXMVM::UI::PreviewTileLayout
{
    struct Grid { int columns; float image; };

    inline Grid Fit(float available, float preferred, float gap, float padding, int limit)
    {
        if (!std::isfinite(available) || !std::isfinite(preferred)) return {1, 1.0f};
        available = std::max(available, 1.0f);
        preferred = std::max(preferred, 1.0f);
        gap = std::isfinite(gap) ? std::max(gap, 0.0f) : 0.0f;
        padding = std::isfinite(padding) ? std::max(padding, 0.0f) : 0.0f;
        limit = std::clamp(limit, 1, 16);
        const auto guess = (static_cast<double>(available) + gap) / (static_cast<double>(preferred) + gap + padding);
        const int columns = static_cast<int>(std::clamp(guess, 1.0, static_cast<double>(limit)));
        const auto pixels = (available - static_cast<double>(gap) * (columns - 1)) / columns - padding;
        return {columns, static_cast<float>(std::clamp(std::floor(pixels), 1.0, static_cast<double>(preferred)))};
    }

    enum class ImageState { Visible, PendingOrMissing, Unavailable };

    inline ImageState GetImageState(bool hasImage, bool previewPossible)
    {
        return hasImage ? ImageState::Visible :
               previewPossible ? ImageState::PendingOrMissing : ImageState::Unavailable;
    }
}
