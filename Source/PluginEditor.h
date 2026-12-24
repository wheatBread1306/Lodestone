#pragma once

#include "GUI/ControlPanel.h"
#include "GUI/KeyboardStrip.h"
#include "GUI/SpectrumView.h"
#include "PluginProcessor.h"

class KeySnapAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit KeySnapAudioProcessorEditor(KeySnapAudioProcessor& p);
    ~KeySnapAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct Look final : juce::LookAndFeel_V4
    {
        Look();
        void drawCornerResizer(juce::Graphics& g, int w, int h, bool isMouseOver, bool isMouseDragging) override;
    };

    Look look;
    float scale = 1.0f;

    Gui::SegmentedChoice mode;
    Gui::MenuChoice root, scaleChoice;
    juce::ParameterAttachment modeWatcher;
    Gui::SpectrumView spectrum;
    Gui::KeyboardStrip keyboard;
    Gui::ControlPanel controls;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeySnapAudioProcessorEditor)
};
