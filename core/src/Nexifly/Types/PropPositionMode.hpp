#pragma once
#include "Types/Actor.hpp"

namespace IWXMVM::Types::PropPositionMode
{
    template<class Json>
    void Write(Json& placement, const ActorPlacedProp& prop)
    {
        if (prop.UsesSeparatePosition()) placement["separatePosition"] = true;
    }

    template<class Json>
    void Read(const Json& placement, ActorPlacedProp& prop)
    {
        const auto mode = placement.find("separatePosition");
        prop.separatePosition = prop.SupportsSeparatePosition() && mode != placement.end() &&
                                mode->is_boolean() && mode->template get<bool>();
    }
}
