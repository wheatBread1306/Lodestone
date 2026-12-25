#include "PluginEditor.h"

#include <algorithm>

namespace
{
    [[nodiscard]] juce::AudioParameterChoice& getChoice(KeySnapAudioProcessor& p, const char* id)
    {
        return *static_cast<juce::AudioParameterChoice*>(p.apvts.getParameter(id));
    }
}

KeySnapAudioProcessorEditor::Look::Look()
{
    setColour(juce::PopupMenu::backgroundColourId, Gui::Colours::track);
    setColour(juce::PopupMenu::textColourId, Gui::Colours::text);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, Gui::Colours::accent);
    setColour(juce::PopupMenu::highlightedTextColourId, Gui::Colours::onAccent);
}

void KeySnapAudioProcessorEditor::Look::drawCornerResizer(juce::Graphics& g, const int w, const int h, bool, bool)
{
    const int step = std::max(1, w / 6);
    g.setColour(Gui::Colours::textDim);
    for (int i = 1; i <= 3; ++i)
        g.fillRect(w - i * step, h - (4 - i) * step, std::max(1, step / 2), (4 - i) * step - step / 2);
}

void KeySnapAudioProcessorEditor::Look::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool, bool,
                                                          const bool isHighlighted, const bool isTicked, bool,
                                                          const juce::String& text, const juce::String&,
                                                          const juce::Drawable*, const juce::Colour*)
{
    if (isHighlighted)
    {
        g.setColour(findColour(juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRect(area);
    }
    g.setColour(findColour(isHighlighted ? juce::PopupMenu::highlightedTextColourId : juce::PopupMenu::textColourId));

    auto r = area;
    const auto mark = r.removeFromLeft(area.getHeight());
    const int size = std::max(2, area.getHeight() / 4);
    if (isTicked)
        g.fillRect(mark.withSizeKeepingCentre(size, size));
    g.setFont(Gui::font(static_cast<float>(area.getHeight()) * 0.55f, 1.0f));
    g.drawText(text, r, juce::Justification::centredLeft, false);
}

void KeySnapAudioProcessorEditor::Look::drawPopupMenuUpDownArrow(juce::Graphics& g, const int width, const int height,
                                                                 const bool isScrollUpArrow)
{
    g.fillAll(findColour(juce::PopupMenu::backgroundColourId));
    g.setColour(Gui::Colours::textDim);
    const int step = std::max(1, height / 8);
    const int left = width / 2 - step * 3, top = height / 2 - step * 3 / 2;
    for (int i = 0; i < 3; ++i)
    {
        const int inset = isScrollUpArrow ? 2 - i : i;
        g.fillRect(left + inset * step, top + i * step, step * (6 - 2 * inset), step);
    }
}

KeySnapAudioProcessorEditor::KeySnapAudioProcessorEditor(KeySnapAudioProcessor& p)
    : AudioProcessorEditor(p),
      mode(getChoice(p, Parameters::MODE_ID)),
      root(getChoice(p, Parameters::ROOT_ID)),
      scaleChoice(getChoice(p, Parameters::SCALE_ID)),
      modeWatcher(getChoice(p, Parameters::MODE_ID), [this](const float v)
      {
          const bool midi = v > 0.5f;
          root.setDimmed(midi);
          scaleChoice.setDimmed(midi);
      }),
      spectrum(p),
      keyboard(p),
      controls(p.apvts)
{
    setLookAndFeel(&look);
    setOpaque(true);
    addAndMakeVisible(mode);
    addAndMakeVisible(root);
    addAndMakeVisible(scaleChoice);
    addAndMakeVisible(spectrum);
    addAndMakeVisible(keyboard);
    addAndMakeVisible(controls);
    modeWatcher.sendInitialUpdate();
    controls.onSelect = [this](const KeySnap::Stage stage) { spectrum.select(stage); };
    spectrum.onSelect = [this](const KeySnap::Stage stage) { controls.setSelected(stage); };

    setResizable(true, true);
    setResizeLimits(Gui::baseWidth * 3 / 4, Gui::baseHeight * 3 / 4, Gui::baseWidth * 3, Gui::baseHeight * 3);
    getConstrainer()->setFixedAspectRatio(static_cast<double>(Gui::baseWidth) / Gui::baseHeight);
    setSize(Gui::baseWidth, Gui::baseHeight);

    if (Gpu::EditorSurface::isEnabled())
        gpuSurface = std::make_unique<Gpu::EditorSurface>(*this);
}

KeySnapAudioProcessorEditor::~KeySnapAudioProcessorEditor()
{
    gpuSurface.reset();
    setLookAndFeel(nullptr);
}

void KeySnapAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(Gui::Colours::background);
    g.setColour(Gui::Colours::text);
    g.setFont(Gui::font(19.0f, scale, true));
    g.drawText("KeySnap", Gui::scaled(16.0f, scale), Gui::scaled(9.0f, scale), Gui::scaled(110.0f, scale),
               Gui::scaled(26.0f, scale), juce::Justification::centredLeft, false);
    Gui::SpectrumView::drawAxes(g, spectrum.getBounds(), scale);
}

void KeySnapAudioProcessorEditor::resized()
{
    scale = static_cast<float>(getWidth()) / static_cast<float>(Gui::baseWidth);
    const auto place = [this](auto& component, const float x, const float y, const float w, const float h)
    {
        component.setUiScale(scale);
        component.setBounds(Gui::scaled(x, scale), Gui::scaled(y, scale), Gui::scaled(w, scale), Gui::scaled(h, scale));
    };

    place(mode, 134.0f, 9.0f, 110.0f, 26.0f);
    place(root, 254.0f, 9.0f, 100.0f, 26.0f);
    place(scaleChoice, 364.0f, 9.0f, 190.0f, 26.0f);
    place(spectrum, 46.0f, 48.0f, 834.0f, 322.0f);
    place(keyboard, 16.0f, 398.0f, 868.0f, 24.0f);
    place(controls, 16.0f, 436.0f, 868.0f, 112.0f);
}
