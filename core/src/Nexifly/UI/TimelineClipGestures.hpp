#pragma once

#include <array>

namespace IWXMVM::UI::TimelineClipGestures
{
    enum class Action { None, Trim, Slip, Stretch, RippleRow, RippleTracks };
    enum class Modifier { None, Alt, Ctrl, Shift, CtrlShift, Other };
    enum class Hit { Body, EitherEdge, End };

    struct Binding
    {
        Action action;
        Modifier modifier;
        Hit hit;
        const char* name;
        const char* gesture;
    };

    inline constexpr std::array BINDINGS{
        Binding{Action::Slip, Modifier::Alt, Hit::Body, "Slip source", "Alt + drag clip body"},
        Binding{Action::Stretch, Modifier::Ctrl, Hit::EitherEdge, "Stretch duration", "Ctrl + drag either edge"},
        Binding{Action::RippleRow, Modifier::Shift, Hit::End, "Ripple this row", "Shift + drag right edge"},
        Binding{Action::RippleTracks, Modifier::CtrlShift, Hit::End, "Ripple selected Actor/Face rows",
                "Ctrl+Shift + drag right edge"},
    };

    constexpr Action Resolve(bool vegas, bool animation, bool locked, Modifier modifier, bool start, bool end)
    {
        if (locked) return Action::None;
        if (modifier == Modifier::None && (start || end)) return Action::Trim;
        if (!vegas || !animation) return Action::None;
        for (const auto& binding : BINDINGS)
        {
            if (binding.modifier != modifier) continue;
            switch (binding.hit)
            {
                case Hit::Body: return !start && !end ? binding.action : Action::None;
                case Hit::EitherEdge: return start || end ? binding.action : Action::None;
                case Hit::End: return end ? binding.action : Action::None;
            }
        }
        return Action::None;
    }
}
