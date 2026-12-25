#include "PluginEditor.h"

#include <algorithm>

LodestoneAudioProcessorEditor::Look::Look()
{
    setColour(juce::PopupMenu::backgroundColourId, Gui::Colours::track);
    setColour(juce::PopupMenu::textColourId, Gui::Colours::text);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, Gui::Colours::accent);
    setColour(juce::PopupMenu::highlightedTextColourId, Gui::Colours::text);
}

void LodestoneAudioProcessorEditor::Look::drawCornerResizer(juce::Graphics& g, const int w, const int h, bool, bool)
{
    const int step = std::max(1, w / 6);
    g.setColour(Gui::Colours::textDim);
    for (int i = 1; i <= 3; ++i)
        g.fillRect(w - i * step, h - (4 - i) * step, std::max(1, step / 2), (4 - i) * step - step / 2);
}

void LodestoneAudioProcessorEditor::Look::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool, bool,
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

void LodestoneAudioProcessorEditor::Look::drawPopupMenuUpDownArrow(juce::Graphics& g, const int width, const int height,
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

LodestoneAudioProcessorEditor::LodestoneAudioProcessorEditor(LodestoneAudioProcessor& p)
    : AudioProcessorEditor(p),
      plugin(p),
      mix(*p.apvts.getParameter(Parameters::MIX_ID), "Mix"),
      output(*p.apvts.getParameter(Parameters::OUTPUT_ID), "Output"),
      snapPage(p),
      tonePage(p)
{
    setLookAndFeel(&look);
    setOpaque(true);
    addAndMakeVisible(tabs);
    addAndMakeVisible(mix);
    addAndMakeVisible(output);
    addAndMakeVisible(snapPage);
    addChildComponent(tonePage);
    tabs.onSelect = [this](const int index)
    {
        snapPage.setVisible(index == 0);
        tonePage.setVisible(index == 1);
    };

    setResizable(true, true);
    setResizeLimits(Gui::baseWidth * 3 / 4, Gui::baseHeight * 3 / 4, Gui::baseWidth * 3, Gui::baseHeight * 3);
    getConstrainer()->setFixedAspectRatio(static_cast<double>(Gui::baseWidth) / Gui::baseHeight);
    setSize(Gui::baseWidth, Gui::baseHeight);

    if (Gpu::EditorSurface::isEnabled())
        gpuSurface = std::make_unique<Gpu::EditorSurface>(*this);
    startTimerHz(2);
}

LodestoneAudioProcessorEditor::~LodestoneAudioProcessorEditor()
{
    stopTimer();
    plugin.spectrumFeed().setActive(false);
    gpuSurface.reset();
    setLookAndFeel(nullptr);
}

void LodestoneAudioProcessorEditor::updateActive() { plugin.spectrumFeed().setActive(isShowing()); }

void LodestoneAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(Gui::Colours::background);
    Gui::drawLogo(g, Gui::scaled({9.5f, 20.0f, 24.0f, 24.0f}, scale).toFloat());
    g.setColour(Gui::Colours::text);
    g.setFont(Gui::font(Gui::titleHeight, scale, Gui::Weight::medium));
    g.drawText("Lodestone", Gui::scaled({43.5f, 13.0f, 140.0f, 38.0f}, scale), juce::Justification::centredLeft, false);
}

void LodestoneAudioProcessorEditor::resized()
{
    scale = static_cast<float>(getWidth()) / static_cast<float>(Gui::baseWidth);
    const auto place = [this](auto& component, const juce::Rectangle<float> r)
    {
        component.setUiScale(scale);
        component.setBounds(Gui::scaled(r, scale));
    };
    place(tabs, {190.0f, 19.0f, 124.0f, 30.0f});
    place(mix, {620.0f, 19.0f, 116.0f, 30.0f});
    place(output, {764.0f, 19.0f, 116.0f, 30.0f});
    const auto page = getLocalBounds().withTop(Gui::scaled(52.0f, scale));
    snapPage.setBounds(page);
    tonePage.setBounds(page);
}
