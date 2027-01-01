#pragma once

#include "UI/SavedLayouts.hpp"
#include <format>

namespace IWXMVM::UI::WorkspacePicker
{
    // Opens the same editor window from View or Preferences.
    void OpenManager(bool createNew);

    // A compact preview drawn only inside the existing manager or hovered workspace menu row.
    void DrawPreview(const SavedLayouts::Profile& profile);
    void DrawPreviewTooltip(const SavedLayouts::Profile& profile);

    struct PreviewFractions
    {
        float viewRight;
        float panelRight;
        float timelineTop;
    };

    inline std::optional<PreviewFractions> MeasurePreview(const LayoutMath::Layout& layout, float railWidth)
    {
        const auto width = layout.viewWidth + layout.panelWidth + railWidth;
        const auto height = layout.viewHeight + layout.timelineHeight;
        if (!std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0)
            return std::nullopt;
        return PreviewFractions{std::clamp(layout.viewWidth / width, 0.0f, 1.0f),
                                std::clamp((layout.viewWidth + layout.panelWidth) / width, 0.0f, 1.0f),
                                std::clamp(layout.viewHeight / height, 0.0f, 1.0f)};
    }

    inline constexpr LayoutMath::Sizes VEGAS{28.f, 27.f, 34.f, true};
    inline constexpr LayoutMath::Sizes EDITING{32.f, 22.f, 30.f};
    inline constexpr LayoutMath::Sizes WATCHING{LayoutMath::MIN_PANEL, LayoutMath::MIN_TIMELINE,
                                               LayoutMath::DEFAULT_TIMELINE_WITH_GRAPH};

    inline const char* BuiltInName(const LayoutMath::Sizes& sizes)
    {
        if (sizes == LayoutMath::Sizes{}) return "Default";
        if (sizes == EDITING) return "Editing";
        if (sizes == VEGAS) return "Vegas";
        if (sizes == WATCHING) return "Watching";
        return "Custom";
    }

    // Built only for the row under the pointer, not for every saved preset each frame.
    inline std::string Description(const SavedLayouts::Profile& profile)
    {
        const auto& sizes = profile.sizes;
        const auto summary = SavedLayouts::Summarize(profile);
        const auto keys = !summary ? std::string("Keep current shortcuts") :
                          !summary->customized ? std::string("Restore default shortcuts") :
                          std::format("Apply {} shortcut override{}", summary->customized, summary->customized == 1 ? "" : "s");
        return std::format("Panel {:.0f} em | Timeline {:.0f} em ({:.0f} with graph)\n{} controls | {}",
                           sizes.panel, sizes.timeline, sizes.timelineWithGraph,
                           sizes.vegasTimeline ? "Vegas" : "Standard", keys);
    }

    // A match describes the current settings; it does not imply which preset was last clicked.
    // Never assign an arbitrary user name when two profiles fit the same state.
    template<class MatchesShortcuts>
    std::string Preview(const LayoutMath::Sizes& sizes, const SavedLayouts::Collection& layouts,
                        MatchesShortcuts matchesShortcuts)
    {
        const std::string* matched = nullptr;
        for (const auto& [name, profile] : layouts)
        {
            if (profile.sizes != sizes || (profile.shortcuts && !matchesShortcuts(profile)))
                continue;
            if (matched) return BuiltInName(sizes);
            matched = &name;
        }
        return matched ? "Saved: " + *matched : BuiltInName(sizes);
    }
}
