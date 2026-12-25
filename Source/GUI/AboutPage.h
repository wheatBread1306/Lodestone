#pragma once

#include "Widgets.h"

namespace Gui
{
    // Covers the editor. Any click closes it.
    class AboutPage final : public Widget
    {
    public:
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent&) override { setVisible(false); }
    };
}
