#pragma once

#include "../PluginProcessor.h"

namespace Gui
{
    class KeyboardStrip final : public juce::Component, private juce::Timer
    {
    public:
        explicit KeyboardStrip(const KeySnapAudioProcessor& p);

        void setUiScale(const float newScale) noexcept { scale = newScale; }
        void paint(juce::Graphics& g) override;

    private:
        void timerCallback() override;

        const KeySnapAudioProcessor& processor;
        KeySnap::NoteMask mask = 0;
        float scale = 1.0f;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeyboardStrip)
    };
}
