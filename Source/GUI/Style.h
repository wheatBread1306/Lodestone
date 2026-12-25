#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace Gui
{
    namespace Colours
    {
        inline const juce::Colour background{0xff22252a};
        inline const juce::Colour panel{0xff2d3138};            // selected Tone stage
        inline const juce::Colour well{0xff15171a};             // graphs and fields
        inline const juce::Colour track{0xff3b4048};
        inline const juce::Colour text{0xfff2f4f7};
        inline const juce::Colour textDim{0xff9aa3af};
        inline const juce::Colour onLight{0xff15171a};          // text on light surfaces
        inline const juce::Colour accent{0xff4c8dff};
        inline const juce::Colour accentDeep{0xff2c5cb8};

        inline const juce::Colour silhouette{0xff4b5460};
        inline const juce::Colour silhouetteGated{0xff262a30};  // removed by the gate
        inline const juce::Colour reduction{0xff335898};        // gain reduction, and the Sat difference
        inline const juce::Colour zeroLine{0xff474d56};

        inline const juce::Colour whiteKeyOff{0xff474d56}, blackKeyOff{0xff0d0e10};
        inline const juce::Colour whiteKeyOn{0xfff2f4f7}, blackKeyOn{0xffc9d0da};
    }

    inline constexpr int baseWidth = 900;
    inline constexpr int baseHeight = 560;

    [[nodiscard]] inline juce::String frequencyText(const float hz)
    {
        return hz < 999.95f ? juce::String(hz, 1) + " Hz" : juce::String(hz * 0.001f, 1) + " kHz";
    }

    // Shared by both pages, relative to the page
    inline const juce::Rectangle<float> graphArea{44.0f, 12.0f, 836.0f, 270.0f};

    // Base length -> pixels, for lengths >= 0
    [[nodiscard]] inline int scaled(const float length, const float scale) noexcept
    {
        return static_cast<int>(length * scale + 0.5f);
    }

    [[nodiscard]] inline juce::Rectangle<int> scaled(const juce::Rectangle<float> r, const float scale) noexcept
    {
        return juce::Rectangle<int>::leftTopRightBottom(scaled(r.getX(), scale), scaled(r.getY(), scale),
                                                        scaled(r.getRight(), scale), scaled(r.getBottom(), scale));
    }

    // Loaded while an editor exists
    struct Typefaces final
    {
        Typefaces();
        juce::Typeface::Ptr regular, medium, semiBold, logo;
    };

    inline constexpr float titleHeight = 24.0f;     // plugin name and Snap key title

    enum class Weight { regular, medium, semiBold };

    // height: em size
    [[nodiscard]] juce::Font font(float height, float scale, Weight weight = Weight::regular);

    void drawLogo(juce::Graphics& g, juce::Rectangle<float> r);
}
