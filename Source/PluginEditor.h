#pragma once

#include "GUI/ControlPanel.h"
#include "GUI/Gpu/GpuEditorSurface.h"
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
    // Replaces JUCE defaults that use juce::Path
    struct Look final : juce::LookAndFeel_V4
    {
        Look();
        void drawCornerResizer(juce::Graphics& g, int w, int h, bool isMouseOver, bool isMouseDragging) override;
        void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                               bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                               const juce::String& shortcutKeyText, const juce::Drawable* icon,
                               const juce::Colour* textColour) override;
        void drawPopupMenuUpDownArrow(juce::Graphics& g, int width, int height, bool isScrollUpArrow) override;
    };

    Look look;
    float scale = 1.0f;

    Gui::SegmentedChoice mode;
    Gui::MenuChoice root, scaleChoice;
    juce::ParameterAttachment modeWatcher;
    Gui::SpectrumView spectrum;
    Gui::KeyboardStrip keyboard;
    Gui::ControlPanel controls;

    std::unique_ptr<Gpu::EditorSurface> gpuSurface;     // destroyed first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeySnapAudioProcessorEditor)
};
