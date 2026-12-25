#pragma once

#include "GUI/Gpu/GpuEditorSurface.h"
#include "GUI/SnapPage.h"
#include "GUI/TonePage.h"
#include "PluginProcessor.h"

class KeySnapAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KeySnapAudioProcessorEditor(KeySnapAudioProcessor& p);
    ~KeySnapAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override { updateActive(); }
    void parentHierarchyChanged() override { updateActive(); }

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

    void timerCallback() override { updateActive(); }      // visibilityChanged misses minimizing
    void updateActive();

    const juce::SharedResourcePointer<Gui::Typefaces> typefaces;
    KeySnapAudioProcessor& plugin;
    Look look;
    float scale = 1.0f;

    Gui::Tabs tabs;
    Gui::InlineValue mix, output;
    Gui::SnapPage snapPage;
    Gui::TonePage tonePage;

    std::unique_ptr<Gpu::EditorSurface> gpuSurface;     // destroyed first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeySnapAudioProcessorEditor)
};
