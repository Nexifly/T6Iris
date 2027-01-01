#pragma once
#include <string>

namespace IWXMVM::Types
{
    struct ClipTakeChoice
    {
        std::string animation;
        float offset = 0.0f;
        bool loop = false;
        bool operator==(const ClipTakeChoice&) const = default;
    };
}
