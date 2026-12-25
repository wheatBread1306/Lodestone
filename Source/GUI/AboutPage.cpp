#include "AboutPage.h"

namespace Gui
{
    void AboutPage::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        drawLogo(g, scaled({402.0f, 112.0f, 96.0f, 96.0f}, scale).toFloat());

        const auto line = [&](const juce::String& text, const float y, const float height, const Weight weight, const juce::Colour colour)
        {
            g.setColour(colour);
            g.setFont(font(height, scale, weight));
            g.drawText(text, scaled({0.0f, y - height, static_cast<float>(baseWidth), height * 2.0f}, scale),
                       juce::Justification::centred, false);
        };
        line("Lodestone", 246.0f, 40.0f, Weight::medium, Colours::text);
        line("Version " JucePlugin_VersionString, 288.0f, 15.0f, Weight::regular, Colours::textDim);
        line(JucePlugin_Manufacturer, 312.0f, 15.0f, Weight::regular, Colours::textDim);
        line("Built with", 400.0f, 13.0f, Weight::regular, Colours::textDim);
        line("JUCE,  juce-webgpu,  wgpu-native,  IBM Plex Sans", 424.0f, 15.0f, Weight::regular, Colours::text);
    }
}
