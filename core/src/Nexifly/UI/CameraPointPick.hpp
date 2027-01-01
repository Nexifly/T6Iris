#pragma once

#include <cstdint>

namespace IWXMVM::UI::CameraPointPick
{
    enum class Owner { None, Dolly, Flare };
    enum class Phase { Armed, Depth };

    struct Context
    {
        bool available = true;
        bool foreground = true;
        bool popup = false;
        bool replayChanged = false;
        bool escape = false;
    };

    class Session
    {
       public:
        Owner Active() const { return owner; }
        bool ArmedFor(Owner who) const { return who != Owner::None && owner == who && phase == Phase::Armed; }
        bool WaitingFor(Owner who) const { return who != Owner::None && owner == who && phase == Phase::Depth; }

        void Arm(Owner who, std::uint32_t frame)
        {
            owner = who;
            phase = Phase::Armed;
            lastFrame = frame;
        }

        bool NextFrame(std::uint32_t frame, Context context)
        {
            if (owner == Owner::None)
                return false;
            if (!context.available || !context.foreground || context.popup || context.replayChanged ||
                context.escape || frame - lastFrame > 1)
            {
                Cancel();
                return false;
            }
            lastFrame = frame;
            return true;
        }

        bool BeginDepth(Owner who)
        {
            if (!ArmedFor(who))
                return false;
            phase = Phase::Depth;
            return true;
        }

        void Cancel() { owner = Owner::None; }

       private:
        Owner owner = Owner::None;
        Phase phase = Phase::Armed;
        std::uint32_t lastFrame = 0;
    };

    // The added aspect crop is a fallback overlay. Saved native guide preferences
    // always win and are never changed by selecting or hiding the aspect crop.
    inline bool ShowAspectGuide(bool aspectSelected, bool safeFrames, int compositionGuide)
    {
        return aspectSelected && !safeFrames && compositionGuide == 0;
    }
}
