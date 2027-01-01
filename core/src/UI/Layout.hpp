#pragma once
#include "UI/LayoutMath.hpp"
#include "UI/SavedLayouts.hpp"

#include <imgui_internal.h>

// Where the editor's windows go: the view at the top left, the side panel (the tabs) to its right and the timeline
// under both, sized by the splitters between them, which config.json keeps (see LayoutMath)
namespace IWXMVM::UI::Layout
{
    // Once a frame, before the layout's windows: where they go this frame, from the window, the font and the
    // splitters
    void Update();

    // where they go, in the window's coordinates (the timeline's is empty outside demos)
    ImRect GetView();
    // the card the panel's tabs show on (inside the panel's area, with a margin)
    ImRect GetPanel();
    // the panel's whole area, right of the view, and the icon rail of the tabs at the window's right edge
    ImRect GetPanelArea();
    ImRect GetRail();
    float GetRailWidth();
    ImRect GetTimeline();

    // After the layout's windows: the splitters on the edges between them (a drag sizes the panel or the timeline, a
    // double-click puts it back), and the layout's windows put behind all the others, which ImGui would otherwise
    // draw in the order they were made (they keep their place when clicked, ImGuiWindowFlags_NoBringToFrontOnFocus)
    void DrawSplitters();

    // the layouts the View menu offers
    enum class Preset
    {
        Default,
        Editing,   // a wide panel and a tall timeline
        Watching,  // the view as big as it gets
    };
    void Apply(Preset preset);
    void Apply(const LayoutMath::Sizes& sizes);
    void ApplyProfile(const SavedLayouts::Profile& profile);
    SavedLayouts::Profile CaptureProfile(bool includeShortcuts);
    bool ShortcutsMatch(const SavedLayouts::Profile& profile);
    // Reset only pane dimensions; preserve Vegas behavior and loaded project/shortcut overrides.
    void ResetGeometry();

    LayoutMath::Sizes GetSizes();
    // Non-mutating preview of how a workspace fits the current window and playback mode.
    LayoutMath::Layout MeasureWorkspace(const LayoutMath::Sizes& sizes);
    // the UI scale (1 for the font sized from the window's width), saved at once
    void SetScale(float scale);

    // for the harness: a splitter ("panel", "timeline") as drawn last
    std::optional<ImRect> GetSplitter(std::string_view name);
}  // namespace IWXMVM::UI::Layout
