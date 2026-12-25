#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <functional>

namespace Gui
{
    // Calls back with elapsed seconds per display frame, capped at 30 fps for JUCE painting
    class FrameClock final
    {
    public:
        FrameClock(juce::Component& owner, std::function<void(float)> tick)
            : component(owner), callback(std::move(tick)), vblank(&owner, [this](const double time) { onVBlank(time); })
        {
        }

        bool paintedByGpu = false;      // set by owner on every paint

    private:
        void onVBlank(const double time)
        {
            const double elapsed = time - last;
            if (!component.isShowing() || (!paintedByGpu && elapsed < 1.0 / 30.0 - 0.002))
                return;
            last = time;
            callback(static_cast<float>(std::clamp(elapsed, 0.0, 0.1)));
        }

        juce::Component& component;
        std::function<void(float)> callback;
        double last = 0.0;
        juce::VBlankAttachment vblank;
    };
}
