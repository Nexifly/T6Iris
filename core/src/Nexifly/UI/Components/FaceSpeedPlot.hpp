#pragma once
#include "Nexifly/UI/FaceSpeedKeys.hpp"
#include <imgui.h>
#include <cmath>

namespace IWXMVM::UI
{
    // Draw only inside the existing Face speed ramp menu. The caller commits this clip
    // once on release, not on every mouse move; the preview isn't an authored edit.
    inline bool DrawFaceSpeedPlot(std::vector<ClipClock::RatePoint>& keys, double speed, std::uint32_t length)
    {
        if (!FaceSpeedKeys::Valid(keys, speed, length)) return false;
        const auto em = ImGui::GetTextLineHeight();
        const ImVec2 size{em * 14.0f, em * 5.5f};
        const auto origin = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##face-speed-plot", size);
        const auto frame = ImGui::GetItemRectMax();
        const float pad = em * 0.38f;
        const ImVec2 p0{origin.x + pad, origin.y + pad}, p1{frame.x - pad, frame.y - pad};
        constexpr double maxRate = ClipClock::RateCurve::MaxRate;
        const auto screen = [&](std::uint32_t t, double r) {
            return ImVec2{p0.x + (p1.x - p0.x) * static_cast<float>(double(t) / length),
                p1.y - (p1.y - p0.y) * static_cast<float>(std::sqrt(r / maxRate))};
        };
        const auto toTick = [&](float x) {
            return static_cast<std::uint32_t>(std::llround(std::clamp(double(x - p0.x) / (p1.x - p0.x), 0.0, 1.0) * length));
        };
        const auto toRate = [&](float y) {
            const double h = std::clamp(double(p1.y - y) / (p1.y - p0.y), 0.0, 1.0);
            return std::round(100.0 * maxRate * h * h) / 100.0;
        };
        const auto picked = [&](ImVec2 m) -> const ClipClock::RatePoint* {
            const ClipClock::RatePoint* winner = nullptr;
            auto best = pad * pad * 2.25f;
            for (const auto& k : keys)
            {
                if (k.elapsedMs > length) break;
                const auto p = screen(k.elapsedMs, k.rate);
                const auto dx = p.x - m.x, dy = p.y - m.y, d2 = dx * dx + dy * dy;
                if (d2 <= best) { best = d2; winner = &k; }
            }
            return winner;
        };
        const auto mouse = ImGui::GetIO().MousePos;
        const bool hover = ImGui::IsItemHovered();
        const bool down = ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
        const bool released = ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left);
        const bool over = mouse.x >= origin.x && mouse.x <= frame.x && mouse.y >= origin.y && mouse.y <= frame.y;
        const auto press = ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Left];
        const auto handle = picked(down || released ? press : mouse);
        const auto tick = handle ? handle->elapsedMs : toTick(mouse.x);
        const auto rate = toRate(mouse.y);
        const bool moved = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).y != 0.f;
        const bool editing = (down || released) && over && (!handle || moved) && !ImGui::GetIO().KeyAlt;
        const bool remove = released && over && handle && ImGui::GetIO().KeyAlt && !moved;
        if (hover || down)
            ImGui::SetTooltip("%.3f s | %.0f%%\nClick to add, drag a dot up or down, Alt-click to remove.",
                tick / 1000.0, (handle && !editing ? handle->rate : rate) * 100.0);
        bool changed = false;
        if (remove)
            changed = FaceSpeedKeys::Remove(keys, speed, length, tick);
        else if (released && editing)
            changed = FaceSpeedKeys::Set(keys, speed, length, tick, rate);

        auto preview = keys;
        if (down && editing) FaceSpeedKeys::Set(preview, speed, length, tick, rate);
        const auto clock = preview.empty() ? std::optional<ClipClock::RateCurve>{}
            : ClipClock::RateCurve::Build(preview, preview.back().elapsedMs);
        const auto at = [&](std::uint32_t t) { return clock ? clock->RateAt(t) : speed; };
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(origin, frame, ImGui::GetColorU32(ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);
        draw->AddLine(screen(0, 1), screen(length, 1), ImGui::GetColorU32(ImGuiCol_Border));
        const auto color = ImGui::GetColorU32(ImGuiCol_PlotLines);
        // The vertical scale gives the useful 0-200% range more room. Sample the
        // actual linear-rate evaluator so the drawing remains true to playback.
        auto last = screen(0, at(0));
        for (unsigned i = 1; i <= 96; ++i)
        {
            const auto t = static_cast<std::uint32_t>(std::uint64_t(length) * i / 96);
            const auto p = screen(t, at(t));
            draw->AddLine(last, p, color, 1.5f);
            last = p;
        }
        for (const auto& k : preview)
            if (k.elapsedMs <= length)
                draw->AddCircleFilled(screen(k.elapsedMs, k.rate), em * 0.23f, ImGui::GetColorU32(ImGuiCol_Text));
        return changed;
    }
}
