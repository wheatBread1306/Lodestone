#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace Gui
{
    namespace Colours
    {
        inline const juce::Colour background{0xff181a1d};
        inline const juce::Colour track{0xff2b2f34};
        inline const juce::Colour text{0xffdadde1};
        inline const juce::Colour textDim{0xff979da5};
        inline const juce::Colour accent{0xfff0b44c};
        inline const juce::Colour accentMuted{0xff705628};

        inline const juce::Colour plot{0xff101113};
        inline const juce::Colour inputFill{0xff363b42};
        inline const juce::Colour gateRemoved{0xff43232a};
        inline const juce::Colour gateLine{0xffc77282};
        inline const juce::Colour compBand{0xff2f4e6e};
        inline const juce::Colour compLine{0xff72a5d8};
        inline const juce::Colour satLine{0xff93c08c};
        inline const juce::Colour sidechain{0xff9fa6ae};

        inline const juce::Colour whiteKey{0xff3b4046};
        inline const juce::Colour blackKey{0xff212428};
        inline const juce::Colour onAccent{0xff181a1d};
    }

    inline constexpr int baseWidth = 900;
    inline constexpr int baseHeight = 560;

    // Base length -> pixels, for lengths >= 0
    [[nodiscard]] inline int scaled(const float length, const float scale) noexcept
    {
        return static_cast<int>(length * scale + 0.5f);
    }

    [[nodiscard]] inline juce::Font font(const float height, const float scale, const bool bold = false)
    {
        return {juce::FontOptions{height * scale, bold ? juce::Font::bold : juce::Font::plain}};
    }
}
