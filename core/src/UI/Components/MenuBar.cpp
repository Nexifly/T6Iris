#include "StdInclude.hpp"
#include "MenuBar.hpp"
#include "Nexifly/UI/Components/WorkspacePicker.hpp"

#include "Version.hpp"
#include "Mod.hpp"
#include "Utilities/PathUtils.hpp"
#include "UI/UIManager.hpp"
#include "UI/Commands.hpp"
#include "UI/ImGuiEx/KeyframeableControls.hpp"
#include "UI/Layout.hpp"
#include "UI/Theme.hpp"
#include "UI/TimelineMath.hpp"
#include "UI/Toasts.hpp"
#include "Components/Actors.hpp"
#include "Components/Playback.hpp"
#include "Components/CaptureManager.hpp"
#include "Components/DemoFile.hpp"
#include "Components/KeyframeSerializer.hpp"
#include "Nexifly/Components/CurrentSessionDiagnostics.hpp"
#include "Components/UndoHistory.hpp"
#include "Configuration/Configuration.hpp"
#include "Configuration/PreferencesConfiguration.hpp"
#include <ctime>

namespace IWXMVM::UI
{
    namespace Session = Components::SessionDiagnostics;
    namespace
    {
        bool showSessionDiagnostics = false;

        std::string SaveTime(std::optional<std::chrono::system_clock::time_point> when)
        {
            if (!when) return "Not written in this session";
            const auto raw = std::chrono::system_clock::to_time_t(*when);
            std::tm utc{};
            if (gmtime_s(&utc, &raw) != 0) return "Time unavailable";
            char formatted[32]{};
            if (!std::strftime(formatted, sizeof(formatted), "%Y-%m-%d %H:%M:%S UTC", &utc))
                return "Time unavailable";
            return formatted;
        }

        const char* AssetLabel(Session::Asset kind)
        {
            switch (kind)
            {
                case Session::Asset::Dds: return "Texture";
                case Session::Asset::Prop: return "Local prop/image";
                case Session::Asset::Clip: return "Clip";
                case Session::Asset::NativeProp: return "Map model";
            }
            return "Asset";
        }

        void DrawSessionDiagnostics()
        {
            if (!showSessionDiagnostics) return;
            ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 36, ImGui::GetFontSize() * 27),
                                     ImGuiCond_FirstUseEver);
            if (!ImGui::Begin("Session diagnostics", &showSessionDiagnostics))
            {
                ImGui::End();
                return;
            }
            const auto game = Mod::GetGameInterface();
            const auto state = game->GetGameState();
            const auto replay = state == Types::GameState::InDemo;
            const auto activeMap = state == Types::GameState::MainMenu ? std::nullopt : game->GetDvarText("mapname");
            const auto map = activeMap && !activeMap->empty() ? Session::Leaf(*activeMap) : "Not identified";
            const auto info = replay ? game->GetDemoInfo() : Types::DemoInfo{};
            const auto title = !info.name.empty() ? Session::Leaf(info.name) : "No replay identified";
            auto panel = Session::ledger.Read(Session::CurrentKey(*game));
            std::string report;
            const auto row = [&](std::string_view label, std::string_view value) {
                const auto line = std::format("{}: {}", label, value);
                ImGui::TextWrapped("%s", line.c_str());
                report += line + '\n';
            };

            row("Current session", Types::ToString(state));
            row("Map", map);
            row("Replay", title);
            if (replay)
                row("Replay file", info.path.empty() ? "Still resolving" : Session::Leaf(info.path));
            if (replay && (info.path.empty() || !activeMap || activeMap->empty()))
                ImGui::TextDisabled("Replay identity is provisional while file or map metadata resolves.");
            ImGui::SeparatorText("Available in this session");
            row("Replay timeline", replay
                ? (info.endTick > 0 ? "Replay bounds available" : "Waiting for replay bounds")
                : "Load a replay");
            const bool supportsActors = (game->GetSupportedFeatures() & Types::Features_Actors) != 0;
            row("Replay scene editing", !supportsActors ? "Not supported by this game"
                : !replay ? "Available in a replay"
                : panel.findings ? "Scene preflight available" : "Waiting for scene inspection");
            row("Private-match bot controls", state == Types::GameState::InGame && game->CanSpawnPrivateMatchBots()
                ? "Supported in this local match" : "Not available in the current session");

            ImGui::SeparatorText("Last local save");
            if (replay)
            {
                row("Timeline, cameras, markers and project FX", SaveTime(panel.lastSaved[0]));
                row("Scene, actors, props, player looks and world materials", SaveTime(panel.lastSaved[1]));
                ImGui::TextDisabled("Confirmed local writes only; no claim the film embeds them.");
            }
            else
                ImGui::TextDisabled("Load a replay to see save receipts.");

            ImGui::SeparatorText("Scene asset preflight");
            const auto& capture = Components::CaptureManager::Get();
            ImGui::BeginDisabled(!replay || !supportsActors || !Components::Playback::IsPaused() ||
                                 capture.IsCapturing() || capture.IsRestarting());
            if (ImGui::SmallButton("Check current scene"))
            {
                if (Components::Actors::RefreshSceneAssetSummary())
                    panel = Session::ledger.Read(Session::CurrentKey(*game));
                else
                    Toasts::Show("Wait for the paused scene to finish loading, then check again.");
            }
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Pause to recheck the scene's references without editing or saving it.");
            if (!panel.findings)
                ImGui::TextDisabled("No scene preflight recorded for this replay.");
            else
            {
                if (panel.findings->list.empty() && !panel.findings->incomplete)
                    row("Scene", "No unresolved references found by preflight");
                for (const auto status : {Session::FindingStatus::Missing, Session::FindingStatus::Unchecked})
                    for (const auto& finding : panel.findings->list)
                        if (finding.status == status)
                            row(std::format("{} {}", status == Session::FindingStatus::Missing ? "Missing" : "Not verified",
                                            AssetLabel(finding.kind)), finding.name);
                if (panel.findings->incomplete)
                    row("Coverage", "Some references or results exceeded the preflight limit.");
                if (!panel.findings->list.empty())
                    ImGui::TextDisabled("Catalog gaps and uncheckable paths are not confirmed missing.");
            }
            if (ImGui::Button("Copy redacted report"))
                ImGui::SetClipboardText(report.c_str());
            ImGui::SetItemTooltip("Uses asset filenames only. No local directories are copied.");
            ImGui::End();
        }
    }

    void MenuBar::Initialize()
    {
        SetPosition(0, 0);
        SetSize(ImGui::GetIO().DisplaySize.x, ImGui::GetFrameHeight());

        Commands::Register({
            .id = "file.loadDemo",
            .label = "Load a demo",
            .category = "File",
            .defaults = {ImGuiMod_Ctrl | ImGuiKey_O},
            .unavailable = []() -> std::optional<std::string> {
                if (Components::CaptureManager::Get().IsCapturing())
                    return "Not while recording";
                return std::nullopt;
            },
            .run =
                [] {
                    UIManager::Get().SelectTab(Tab::Demo, Page::Browse);
                    UIManager::Get().GetUIComponent<DemoLoader>(Component::DemoLoader)->FocusSearch();
                },
            .keywords = "open browse play demos",
        });
        Commands::Register({
            .id = "file.save",
            .label = "Save",
            .category = "File",
            .defaults = {ImGuiMod_Ctrl | ImGuiKey_S},
            .unavailable = []() -> std::optional<std::string> {
                if (Mod::GetGameInterface()->GetGameState() != Types::GameState::InDemo)
                    return "Load a demo first";
                return std::nullopt;
            },
            .run =
                [] {
                    // Flush both stores now. A write failure isn't a successful Save toast.
                    const auto timeline = Components::KeyframeSerializer::WriteRecentIfChanged(true);
                    const auto scene = Components::Actors::SaveIfChanged();
                    if (timeline == Session::Attempt::Failed || scene == Session::Attempt::Failed)
                        Toasts::Show("Some replay changes could not be saved. Check Session diagnostics.");
                    else if (timeline == Session::Attempt::Waiting || scene == Session::Attempt::Waiting)
                        Toasts::Show("The replay is still loading. Check Session diagnostics.");
                    else if (timeline == Session::Attempt::Unchanged && scene == Session::Attempt::Unchanged)
                        Toasts::Show("No replay changes to save");
                    else
                        Toasts::Show("Saved locally");
                },
            .keywords = "write keys keyframes actors scene",
        });
        Commands::Register({
            .id = "file.preferences",
            .label = "Preferences",
            .category = "File",
            .run = [] { UIManager::Get().GetUIComponent<Preferences>(Component::Preferences)->ToggleVisibility(); },
            .keywords = "settings options ui scale speed developer",
        });
    }

    // A command as a menu item, with its shortcut; greyed out with the reason in a tooltip when it can't run now.
    // Ticked when selected.
    void CommandMenuItem(std::string_view id, std::optional<std::string> label = std::nullopt, bool selected = false)
    {
        const auto command = Commands::Find(id);
        if (!command)
            return;
        const auto reason = Commands::GetUnavailableReason(id);
        const auto text = label.value_or(std::string(command->label));
        if (ImGui::MenuItem(text.c_str(), Commands::GetShortcut(id).c_str(), selected, !reason))
            Commands::Run(id);
        if (reason && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort))
            ImGui::SetTooltip("%s", reason->c_str());
    }

    void DrawFileMenu()
    {
        const bool open = ImGui::BeginMenu("File");
        ImGuiEx::Keyframeable::Record("menu.file");
        if (!open)
            return;

        CommandMenuItem("file.loadDemo", "Load demo...");
        const auto loader = UIManager::Get().GetUIComponent<DemoLoader>(Component::DemoLoader);
        const auto& recent = loader->GetRecentDemos();
        // (none while a demo loads: see DemoLoader::Play)
        if (ImGui::BeginMenu("Recent demos", !recent.empty() && !loader->IsLoading() &&
                                                 !Components::CaptureManager::Get().IsCapturing()))
        {
            // (copied: playing one reorders them)
            const auto demos = std::vector(recent.begin(), recent.end());
            for (const auto& demo : demos)
            {
                if (ImGui::MenuItem(demo.filename().string().c_str()))
                    UIManager::Get().GetUIComponent<DemoLoader>(Component::DemoLoader)->Play(demo);
                ImGui::SetItemTooltip("%s", demo.string().c_str());
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        CommandMenuItem("file.save");
        if (ImGui::MenuItem("Session diagnostics...", nullptr, showSessionDiagnostics))
            showSessionDiagnostics = !showSessionDiagnostics;
        CommandMenuItem("file.importKeys");
        CommandMenuItem("file.exportKeys");
        CommandMenuItem("campath.load");
        CommandMenuItem("campath.save");
        ImGui::Separator();
        CommandMenuItem("file.preferences", "Preferences...");
        CommandMenuItem("help.controls", "Controls...");
        ImGui::Separator();
        if (ImGui::MenuItem("Exit"))
        {
            // (what changed in the last moment first, as keys wait half a second to be written)
            Components::KeyframeSerializer::WriteRecentIfChanged(true);
            Components::Actors::SaveIfChanged();
            Components::DemoFile::Finish();
            Mod::GetGameInterface()->Quit();
        }
        ImGui::SetItemTooltip("Closes the game");

        ImGui::EndMenu();
    }

    void DrawEditMenu()
    {
        const bool open = ImGui::BeginMenu("Edit");
        ImGuiEx::Keyframeable::Record("menu.edit");
        if (!open)
            return;

        // named for the step they take back ("Undo move 3 keys"), wherever it was
        const auto& history = Components::UndoHistory::Get();
        const auto undo = history.GetUndoLabel();
        const auto redo = history.GetRedoLabel();
        CommandMenuItem("edit.undo", undo ? "Undo " + *undo : "Undo");
        CommandMenuItem("edit.redo", redo ? "Redo " + *redo : "Redo");
        ImGui::Separator();
        CommandMenuItem("edit.cut");
        CommandMenuItem("edit.copy");
        CommandMenuItem("edit.paste");
        CommandMenuItem("edit.duplicate");
        CommandMenuItem("edit.delete");
        CommandMenuItem("edit.selectAll");
        ImGui::Separator();
        CommandMenuItem("campath.clear");

        ImGui::EndMenu();
    }

    namespace
    {
        bool showLayoutManager = false;
        bool focusLayoutManager = false;
        bool newLayoutRequested = false;

        void DrawLayoutManager()
        {
            if (!showLayoutManager)
                return;
            ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 28.0f, 0.0f), ImGuiCond_Appearing);
            if (focusLayoutManager)
            {
                ImGui::SetNextWindowFocus();
                focusLayoutManager = false;
            }
            if (!ImGui::Begin("Saved workspaces", &showLayoutManager, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::End();
                return;
            }
            auto& layouts = PreferencesConfiguration::Get().savedLayouts;
            const auto commit = [](const SavedLayouts::Collection& next) {
                const char* error = Configuration::Get().CommitSavedLayouts(next);
                if (error)
                    Toasts::Show(error);
                return !error;
            };
            static std::string selected;
            static bool includeShortcuts = false;
            static char name[SavedLayouts::MAX_NAME_BYTES + 1]{};
            const auto select = [&](const std::string& key) {
                selected = key;
                std::copy(key.begin(), key.end(), name);
                name[key.size()] = '\0';
                includeShortcuts = !key.empty() && layouts.contains(key) && layouts.at(key).shortcuts.has_value();
            };
            const bool focusName = std::exchange(newLayoutRequested, false);
            if (ImGui::IsWindowAppearing() || focusName)
            {
                if (!Configuration::Get().ReloadSavedLayouts())
                    Toasts::Show("Could not read saved layouts. See IWXMVM.log.");
                select({});
            }
            if (!selected.empty() && !layouts.contains(selected))
                select({});

            if (ImGui::BeginCombo("Workspace", selected.empty() ? "New workspace" : selected.c_str()))
            {
                if (ImGui::Selectable("New workspace##create", selected.empty()))
                    select({});
                for (const auto& [key, profile] : layouts)
                {
                    const auto label = key + (profile.shortcuts ? " (with shortcuts)" : "") + "###workspace_" + key;
                    if (ImGui::Selectable(label.c_str(), selected == key))
                        select(key);
                }
                ImGui::EndCombo();
            }
            if (focusName)
                ImGui::SetKeyboardFocusHere();
            ImGui::InputTextWithHint("Name", "e.g. Camera editing", name, sizeof(name));
            ImGui::Checkbox("Include current shortcut overrides", &includeShortcuts);
            ImGui::SetItemTooltip("Saving or updating can include your current shortcut choices. Applying those shortcuts replaces the active overrides.");
            const auto profile = Layout::CaptureProfile(includeShortcuts);
            const bool creating = selected.empty();
            const char* error = SavedLayouts::NameError(name);
            if (!error && selected != name && layouts.contains(name))
                error = "A layout with that name already exists.";
            if (creating && layouts.size() == SavedLayouts::MAX_LAYOUTS)
                error = "Remove a saved layout before adding another.";
            if (creating && !SavedLayouts::ValidSizes(profile.sizes))
                error = "Resize the panels before saving this layout.";
            if (error && name[0])
                ImGui::TextWrapped("%s", error);
            ImGui::BeginDisabled(error != nullptr || (!creating && selected == name));
            if (ImGui::Button(creating ? "Save current workspace" : "Rename"))
            {
                auto next = layouts;
                if (creating)
                    next.emplace(name, profile);
                else
                {
                    next.emplace(name, layouts.at(selected));
                    next.erase(selected);
                }
                if (commit(next))
                    select(name);
            }
            ImGui::EndDisabled();

            if (!selected.empty() && layouts.contains(selected))
            {
                ImGui::Separator();
                const auto& saved = layouts.at(selected);
                WorkspacePicker::DrawPreview(saved);
                if (ImGui::Button(saved.shortcuts ? "Apply workspace + shortcuts" : "Apply workspace"))
                    Layout::ApplyProfile(saved);
                if (saved.shortcuts)
                {
                    ImGui::SameLine();
                    if (ImGui::Button("Apply layout only"))
                        Layout::Apply(saved.sizes);
                }
                ImGui::SameLine();
                ImGui::BeginDisabled(!SavedLayouts::ValidSizes(profile.sizes) || profile == saved);
                if (ImGui::Button("Update from current"))
                {
                    auto next = layouts;
                    next.at(selected) = profile;
                    commit(next);
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Delete..."))
                    ImGui::OpenPopup("Delete saved layout?");
                if (ImGui::BeginPopupModal("Delete saved layout?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
                {
                    ImGui::Text("Delete \"%s\"?", selected.c_str());
                    if (ImGui::Button("Delete"))
                    {
                        auto next = layouts;
                        next.erase(selected);
                        if (commit(next))
                            select({});
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel"))
                        ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
            }
            ImGui::End();
        }
    }  // namespace

    void WorkspacePicker::DrawPreview(const SavedLayouts::Profile& profile)
    {
        const auto layout = Layout::MeasureWorkspace(profile.sizes);
        const auto look = Theme::CurrentPlacement();
        const auto railWidth = look.railTop
                                   ? 0.0f
                                   : Layout::GetRailWidth() + LayoutMath::Pixels(look.inset, ImGui::GetFontSize()) * 2.0f;
        if (const auto fitted = MeasurePreview(layout, railWidth))
        {
            const auto em = ImGui::GetFontSize();
            const auto origin = ImGui::GetCursorScreenPos();
            const float width = std::min(16.0f * em, ImGui::GetIO().DisplaySize.x * 0.5f);
            const float height = 6.0f * em;
            if (width >= 3.0f * em)
            {
                ImGui::Dummy(ImVec2(width, height));
                auto* draw = ImGui::GetWindowDrawList();
                const auto point = [&](float x, float y) {
                    return ImVec2(origin.x + x * width, origin.y + y * height);
                };
                const auto right = fitted->viewRight, panel = fitted->panelRight, top = fitted->timelineTop;
                draw->AddRectFilled(origin, point(1, 1), ImGui::GetColorU32(ImGuiCol_WindowBg));
                draw->AddRectFilled(point(right, 0), point(panel, top), ImGui::GetColorU32(ImGuiCol_Header));
                draw->AddRectFilled(point(panel, 0), point(1, top), ImGui::GetColorU32(ImGuiCol_HeaderActive));
                if (top < 1)
                    draw->AddRectFilled(point(0, top), point(1, 1), ImGui::GetColorU32(ImGuiCol_FrameBg));
                const auto border = ImGui::GetColorU32(ImGuiCol_Separator);
                draw->AddRect(origin, point(1, 1), border);
                draw->AddLine(point(right, 0), point(right, top), border);
                if (top < 1)
                    draw->AddLine(point(0, top), point(1, top), border);
            }
        }
        ImGui::TextUnformatted(Description(profile).c_str());
    }

    void WorkspacePicker::DrawPreviewTooltip(const SavedLayouts::Profile& profile)
    {
        if (ImGui::BeginTooltip())
        {
            DrawPreview(profile);
            ImGui::EndTooltip();
        }
    }

    void WorkspacePicker::OpenManager(bool createNew)
    {
        showLayoutManager = true;
        focusLayoutManager = true;
        newLayoutRequested = createNew;
    }

    void DrawViewMenu()
    {
        const bool open = ImGui::BeginMenu("View");
        ImGuiEx::Keyframeable::Record("menu.view");
        if (!open)
            return;

        CommandMenuItem("view.toggleOverlay", "Hide the editor");
        ImGui::Separator();

        const auto& preferences = PreferencesConfiguration::Get();
        if (ImGui::BeginMenu("UI scale"))
        {
            for (const auto scale : LayoutMath::SCALES)
            {
                if (ImGui::MenuItem(std::format("{:.0f}%", scale * 100.0f).c_str(), nullptr,
                                    std::abs(preferences.uiScale - scale) < 0.001f))
                    Layout::SetScale(scale);
            }
            ImGui::Separator();
            CommandMenuItem("view.biggerUI", "Bigger");
            CommandMenuItem("view.smallerUI", "Smaller");
            CommandMenuItem("view.resetUI", "100%");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Layout"))
        {
            if (ImGui::IsWindowAppearing() && !Configuration::Get().ReloadSavedLayouts())
                Toasts::Show("Could not read saved layouts. See IWXMVM.log.");
            CommandMenuItem("view.layoutDefault", "Default");
            CommandMenuItem("view.layoutEditing", "For editing: a tall timeline");
            if (ImGui::MenuItem("Vegas timeline", nullptr, Layout::GetSizes() == WorkspacePicker::VEGAS))
                Layout::Apply(WorkspacePicker::VEGAS);
            ImGui::SetItemTooltip("Wider names and taller tracks. Wheel zooms at the pointer, Shift pans, Ctrl scrolls tracks.");
            CommandMenuItem("view.layoutWatching", "For watching: a big view");
            if (ImGui::MenuItem("Reset panel geometry only"))
                Layout::ResetGeometry();
            ImGui::SetItemTooltip("Resets widths and heights only. Timeline behavior, shortcuts and scene edits stay unchanged.");
            ImGui::Separator();
            if (ImGui::BeginMenu("Saved workspaces", !preferences.savedLayouts.empty()))
            {
                for (const auto& [name, profile] : preferences.savedLayouts)
                {
                    const auto label = name + (profile.shortcuts ? " (with shortcuts)" : "") + "###workspace_" + name;
                    const bool active = profile.sizes == Layout::GetSizes() && Layout::ShortcutsMatch(profile);
                    if (ImGui::MenuItem(label.c_str(), nullptr, active))
                        Layout::ApplyProfile(profile);
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                        WorkspacePicker::DrawPreviewTooltip(profile);
                }
                ImGui::EndMenu();
            }
            if (ImGui::MenuItem("Save or manage workspaces..."))
                WorkspacePicker::OpenManager(false);
            ImGui::Separator();
            ImGui::TextDisabled("Drag the edges between the view, the panel and the timeline to size them");
            ImGui::EndMenu();
        }
        ImGui::Separator();

        ImGui::TextDisabled("Over the view");
        CommandMenuItem("view.campath", "Campath nodes and line", preferences.showCampath);
        CommandMenuItem("view.actorRings", "Rings under actors", preferences.showActorRings);
        CommandMenuItem("view.actorPaths", "Other actors' paths", preferences.showActorPaths);
        CommandMenuItem("view.safeFrames", "Safe frames", preferences.showSafeFrames);
        if (ImGui::BeginMenu("Composition guide"))
        {
            constexpr std::array GUIDES{"None", "Rule of thirds", "Golden ratio", "Golden spiral (Fibonacci)",
                                        "Diagonals"};
            for (int guide = 0; guide < static_cast<int>(GUIDES.size()); ++guide)
                if (ImGui::MenuItem(GUIDES[guide], nullptr, preferences.compositionGuide == guide))
                {
                    PreferencesConfiguration::Get().compositionGuide = guide;
                    Configuration::Get().Write(true);
                }
            ImGui::EndMenu();
        }
        CommandMenuItem("view.keyHints", "Keys in the mode strip", preferences.showKeybindHints);
        CommandMenuItem("view.sceneList", "Scene list", preferences.uiSceneList);
        ImGui::Separator();

        // (saved as a slider is let go)
        auto& lines = PreferencesConfiguration::Get();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
        ImGui::SliderFloat("Line width", &lines.viewLineWidth, 1.0f, 4.0f, "%.1f px");
        ImGuiEx::Keyframeable::Record("view.linewidth");
        if (ImGui::IsItemDeactivatedAfterEdit())
            Configuration::Get().Write(true);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
        auto strength = lines.viewLineStrength * 100.0f;
        if (ImGui::SliderFloat("Strength", &strength, 20.0f, 100.0f, "%.0f%%"))
            lines.viewLineStrength = strength / 100.0f;
        ImGuiEx::Keyframeable::Record("view.linestrength");
        if (ImGui::IsItemDeactivatedAfterEdit())
            Configuration::Get().Write(true);
        if (ImGui::MenuItem("Refined gizmos and paths", nullptr, &lines.viewRefined))
            Configuration::Get().Write(true);
        ImGui::SetItemTooltip("The gizmo's arrows and rings, the paths and the rings under actors drawn smoother and "
                              "clearer: arrows with heads, rings fading where they turn away, a wedge and a readout "
                              "while one is held, paths with arrows along them and named points. Off, they are drawn "
                              "as they were.");

        ImGui::EndMenu();
    }

    void DrawHelpMenu()
    {
        const bool open = ImGui::BeginMenu("Help");
        ImGuiEx::Keyframeable::Record("menu.help");
        if (!open)
            return;

        CommandMenuItem("help.shortcuts");
        CommandMenuItem("help.palette");
        CommandMenuItem("help.gettingStarted");
        ImGui::Separator();
        if (ImGui::MenuItem(std::format("About {}", ModName(Mod::GetGameInterface()->GetGame())).c_str()))
            UIManager::Get().GetUIComponent<Credits>(Component::Credits)->ToggleVisibility();

        // (File > Preferences turns them on)
        if (PreferencesConfiguration::Get().developerTools)
        {
            ImGui::Separator();
            if (ImGui::BeginMenu("Developer"))
            {
                CommandMenuItem("developer.imguiDemo", std::nullopt, UIManager::Get().IsImGuiDemoShown());
                CommandMenuItem("developer.debugPanel", std::nullopt, UIManager::Get().IsDebugPanelShown());
                // (BO2: what the game's own models' surfaces hold, in the log, to build the campaign's the same way)
                if (Mod::GetGameInterface()->GetGame() == Types::Game::T6 &&
                    ImGui::MenuItem("Log the game's model buffers"))
                    Mod::GetGameInterface()->LoadContentPack("test:buffers");
                // (the campaign models' two test items are left out while they're switched off)
                if (Mod::GetGameInterface()->GetGame() == Types::Game::T6 &&
                    ImGui::MenuItem("Log how the game finds its materials"))
                    Mod::GetGameInterface()->LoadContentPack("test:materials");
                ImGui::EndMenu();
            }
        }

        ImGui::EndMenu();
    }

    void MenuBar::Render()
    {
        if (ImGui::BeginMainMenuBar())
        {
            // (the layout goes under it, at its height for the font of this frame)
            SetSize(ImGui::GetWindowSize());

            DrawFileMenu();
            DrawEditMenu();
            DrawViewMenu();
            DrawHelpMenu();

            // the demo and how long it is, then the version, on the right
            const auto game = Mod::GetGameInterface();
            const auto version = std::format("{} {}", ModName(game->GetGame()), IWXMVM_VERSION);
            std::string demo;
            const auto key = Session::CurrentKey(*game);
            // Clear the previous replay receipt when leaving Theater, not when merely closing the diagnostics panel.
            Session::ledger.SetCurrent(key);
            if (game->GetGameState() == Types::GameState::InDemo)
            {
                const auto info = game->GetDemoInfo();
                const auto map = game->GetDvarText("mapname").value_or("");
                demo = std::format("{} | {} | {}", map.empty() ? "Map unknown" : Session::Leaf(map),
                                   info.name.empty() ? "Replay resolving" : Session::Leaf(info.name),
                                   TimelineMath::FormatTime(info.endTick));
            }
            const auto space = ImGui::CalcTextSize(" ").x;
            const auto versionWidth = ImGui::CalcTextSize(version.c_str()).x;
            const auto demoWidth = demo.empty() ? 0.0f : ImGui::CalcTextSize(demo.c_str()).x + space * 6;
            const auto right = ImGui::GetIO().DisplaySize.x - space;
            if (right - versionWidth - demoWidth > ImGui::GetCursorPosX())
            {
                ImGui::SetCursorPosX(right - versionWidth - demoWidth);
                if (!demo.empty())
                {
                    ImGui::TextUnformatted(demo.c_str());
                    ImGui::SameLine(0, space * 6);
                }
                ImGui::TextDisabled("%s", version.c_str());
            }

            ImGui::EndMainMenuBar();
        }
        DrawLayoutManager();
        DrawSessionDiagnostics();
    }

    void MenuBar::Release()
    {
    }
}  // namespace IWXMVM::UI
