#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace IWXMVM::UI::DollyAimPick
{
    struct Frame
    {
        std::string film;
        std::uint32_t tick;
        int camera;
        // Eye, camera axes, then tangent of the horizontal and vertical half-FOV.
        std::array<float, 14> view;
    };

    // The depth pipe can respond several frames later. Never unproject a click from
    // before a seek, cut, camera switch, or free-camera move onto the current shot.
    inline bool SameFrame(const Frame& click, const Frame& current)
    {
        if (click.film.empty() || click.film != current.film ||
            click.tick != current.tick || click.camera != current.camera)
            return false;
        for (std::size_t i = 0; i < click.view.size(); ++i)
        {
            const float delta = std::abs(click.view[i] - current.view[i]);
            if (!(delta <= (i < 3 ? 0.01f : 0.0001f)))
                return false;
        }
        return true;
    }
}
