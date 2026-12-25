#include "AboutPage.h"

#include <utility>

namespace Gui
{
    LinkText::LinkText(juce::String visibleText, const juce::String& address) : text(std::move(visibleText)), url(address)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void LinkText::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        g.setColour(isMouseOver() ? Colours::text : Colours::accent);
        g.setFont(font(15.0f, scale));
        g.drawText(text, getLocalBounds(), juce::Justification::centred, false);
    }

    void LinkText::mouseUp(const juce::MouseEvent& e)
    {
        if (e.mods.isLeftButtonDown() && contains(e.getPosition()))
            url.launchInDefaultBrowser();
    }

    AboutPage::AboutPage()
    {
        addAndMakeVisible(site);
        addAndMakeVisible(github);
        addAndMakeVisible(license);
    }

    void AboutPage::resized()
    {
        const auto place = [this](LinkText& link, const juce::Rectangle<float> r)
        {
            link.setUiScale(scale);
            link.setBounds(scaled(r, scale));
        };
        place(site, {282.0f, 333.0f, 120.0f, 26.0f});
        place(github, {416.0f, 333.0f, 202.0f, 26.0f});
        place(license, {395.0f, 493.0f, 110.0f, 26.0f});
    }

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
        line("Built with", 392.0f, 13.0f, Weight::regular, Colours::textDim);
        line("JUCE,  juce-webgpu,  wgpu-native,  IBM Plex Sans", 416.0f, 15.0f, Weight::regular, Colours::text);
        line(juce::String::fromUTF8("Copyright \xc2\xa9 2026 " JucePlugin_Manufacturer), 462.0f, 13.0f, Weight::regular, Colours::textDim);
        line("Free software under the GNU AGPLv3. You may redistribute it under that license. It comes with no warranty.", 482.0f, 13.0f,
             Weight::regular, Colours::textDim);
    }
}
