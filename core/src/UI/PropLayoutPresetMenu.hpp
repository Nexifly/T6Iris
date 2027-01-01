#pragma once
#include "PropLayoutPresets.hpp"
#include "Components/Actors.hpp"
#include "Components/Playback.hpp"
#include "Components/Props.hpp"
#include "Configuration/Configuration.hpp"
#include "UI/Toasts.hpp"
#include <imgui.h>

namespace IWXMVM::UI::PropLayoutPresetMenu
{
    inline void Draw(PropArray::Options& options, std::uint32_t& pathActor, PropLayoutPresets::Preview& preview,
                     const Types::Actor& actor, bool t6)
    {
        namespace P = PropLayoutPresets;
        if (ImGui::SmallButton("Presets...##array")) ImGui::OpenPopup("##arrayPresets");
        ImGui::SetItemTooltip("Save or load a reusable layout; Apply copies changes the scene.");
        if (!ImGui::BeginPopup("##arrayPresets")) return;
        static P::Json bank = P::Json::object();
        static bool readable = false;
        static char name[ActorPresetNaming::MAX_NAME + 1]{};
        static bool confirmDelete = false;
        if (ImGui::IsWindowAppearing()) { name[0] = '\0'; confirmDelete = false; readable = Configuration::Get().ReadPropLayoutPresets(bank); }
        const auto origin = [&]() {
            const auto tick = Components::Playback::GetTimelineTick();
            return Components::Props::EvaluateStockPartNow(actor, Components::Actors::GetActors(),
                    Components::Playback::TimelineToActorTick(tick), tick).position;
        };
        if (!readable)
        {
            ImGui::TextDisabled("Preset library can't be read.");
            ImGui::EndPopup();
            return;
        }
        auto& guide = ScatterGuide::draft;
        if (bank.empty()) ImGui::TextDisabled("No saved layouts");
        for (const auto& [key, value] : bank.items())
        {
            if (!ActorPresetNaming::Valid(key)) continue;
            if (ImGui::Selectable(key.c_str()))
            {
                const auto layout = P::Decode(value);
                const auto points = layout ? P::GuideAt(*layout, origin()) : std::nullopt;
                if (!layout || !points) { Toasts::Show("This layout is invalid or from another version."); break; }
                if (!t6 && layout->options.shape == P::Shape::DrawnPath)
                { Toasts::Show("This drawn layout needs a T6 demo."); break; }
                options = layout->options;
                guide.drawing = false;
                if (preview.Clear()) guide.knots.clear();
                if (options.shape == P::Shape::DrawnPath)
                {
                    guide.Visit(actor.id, ScatterGuide::demoEpoch.load(), ImGui::GetFrameCount());
                    guide.knots = *points;
                    preview.drawn = true;
                }
                else if (options.shape == P::Shape::Path)
                {
                    pathActor = 0;
                    preview.actorPath = *points;
                }
            }
            ImGui::SetItemTooltip("Preview this layout relative to the selected prop. Copies are not created.");
        }
        ImGui::Separator();
        ImGui::SetNextItemWidth(14.f * ImGui::GetFontSize());
        if (ImGui::InputTextWithHint("##layoutName", "Preset name", name, sizeof(name))) confirmDelete = false;
        const std::string chosen{name};
        const bool exists = bank.contains(chosen);
        ImGui::BeginDisabled(!ActorPresetNaming::Valid(chosen) || (!exists && bank.size() >= P::MaxPresets));
        if (ImGui::Button(exists ? "Replace" : "Save new"))
        {
            std::vector<glm::vec3> points;
            if (options.shape == P::Shape::DrawnPath && guide.owner == actor.id && guide.loadedEpoch == ScatterGuide::demoEpoch.load())
                points = guide.knots;
            else if (options.shape == P::Shape::Path)
            {
                if (!preview.actorPath.empty()) points = preview.actorPath;
                else if (const auto source = Components::Actors::GetActor(pathActor); source && source->path.size() <= P::MaxPath)
                    points = source->path;
            }
            const auto layout = P::Snapshot(options, points, origin());
            if (layout)
            {
                if (const auto* reason=Configuration::Get().CommitPropLayoutPreset(bank, chosen, P::Encode(*layout)))
                    Toasts::Show(reason);
                else ImGui::CloseCurrentPopup();
            }
            else Toasts::Show("Can't save this layout. Check the settings and guide length.");
        }
        ImGui::EndDisabled();
        if (exists)
        {
            ImGui::SameLine();
            if (ImGui::SmallButton(confirmDelete ? "Confirm delete" : "Delete"))
            {
                if (!confirmDelete) confirmDelete = true;
                else
                {
                    if (const auto* reason=Configuration::Get().CommitPropLayoutPreset(bank,chosen,std::nullopt))
                        Toasts::Show(reason);
                    else ImGui::CloseCurrentPopup();
                    confirmDelete=false;
                }
            }
        }
        if (options.shape == P::Shape::DrawnPath || options.shape == P::Shape::Path)
            ImGui::TextDisabled("Loads as a preview, not a ground check.");
        ImGui::EndPopup();
    }
}
