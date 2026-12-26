#include "PluginEditor.h"

#include <algorithm>
#include <vector>

LodestoneAudioProcessorEditor::Look::Look()
{
    setColour(juce::PopupMenu::backgroundColourId, juce::Colours::transparentBlack);     // for the rounded corners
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

void LodestoneAudioProcessorEditor::Look::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, const bool isSeparator, const bool isActive,
                                                          const bool isHighlighted, const bool isTicked, const bool hasSubMenu,
                                                          const juce::String& text, const juce::String&,
                                                          const juce::Drawable*, const juce::Colour*)
{
    if (isSeparator)
    {
        g.setColour(Gui::Colours::zeroLine);
        g.fillRect(area.reduced(area.getHeight(), 0).withSizeKeepingCentre(area.getWidth() - area.getHeight() * 2, std::max(1, area.getHeight() / 12)));
        return;
    }
    if (isHighlighted)
    {
        g.setColour(findColour(juce::PopupMenu::highlightedBackgroundColourId));
        const float unit = static_cast<float>(area.getHeight()) / Gui::menuItemHeight;
        Gui::fillRounded(g, area.toFloat().reduced(5.0f * unit, 0.0f), 4.0f * unit);
    }
    const auto colour = !isActive ? Gui::Colours::textDim
                                  : findColour(isHighlighted ? juce::PopupMenu::highlightedTextColourId : juce::PopupMenu::textColourId);
    g.setColour(colour);

    auto r = area;
    const auto mark = r.removeFromLeft(area.getHeight());
    const int size = std::max(2, area.getHeight() / 4);
    if (isTicked)
        g.fillRect(mark.withSizeKeepingCentre(size, size));
    g.setFont(Gui::font(static_cast<float>(area.getHeight()) * 0.55f, 1.0f));
    if (hasSubMenu)
    {
        const auto end = r.removeFromRight(area.getHeight()).toFloat();
        const float half = end.getHeight() * 0.16f;
        Gui::fillTaper(g, {.left = end.getCentreX() - half * 0.8f, .right = end.getCentreX() + half * 0.8f,
                           .centreY = end.getCentreY(), .leftHalf = half, .rightHalf = 0.0f},
                       colour);
    }
    g.drawText(text, r, juce::Justification::centredLeft, false);
}

// Scale from the item height
int LodestoneAudioProcessorEditor::Look::getPopupMenuBorderSizeWithOptions(const juce::PopupMenu::Options& options)
{
    return Gui::scaled(5.0f, static_cast<float>(options.getStandardItemHeight()) / Gui::menuItemHeight);
}

void LodestoneAudioProcessorEditor::Look::getIdealPopupMenuItemSizeWithOptions(const juce::String& text, const bool isSeparator,
                                                                              const int standardMenuItemHeight, int& idealWidth,
                                                                              int& idealHeight, const juce::PopupMenu::Options& options)
{
    LookAndFeel_V4::getIdealPopupMenuItemSizeWithOptions(text, isSeparator, standardMenuItemHeight, idealWidth, idealHeight, options);
    if (isSeparator)
        idealHeight = standardMenuItemHeight * 2 / 5;
}

void LodestoneAudioProcessorEditor::Look::drawPopupMenuBackgroundWithOptions(juce::Graphics& g, const int width, const int height,
                                                                            const juce::PopupMenu::Options& options)
{
    const float scale = static_cast<float>(options.getStandardItemHeight()) / Gui::menuItemHeight;
    const auto area = juce::Rectangle<int>(width, height).toFloat();
    g.setColour(Gui::Colours::zeroLine);
    Gui::fillRounded(g, area, 6.0f * scale);
    g.setColour(Gui::Colours::panel);
    Gui::fillRounded(g, area.reduced(scale), 5.0f * scale);
}

void LodestoneAudioProcessorEditor::Look::drawPopupMenuUpDownArrow(juce::Graphics& g, const int width, const int height,
                                                                 const bool isScrollUpArrow)
{
    // Leaves the frame visible
    g.setColour(Gui::Colours::panel);
    g.fillRect(juce::Rectangle<int>(width, height).reduced(height / 3, 2));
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
      presetBar(p.presets()),
      mix(*p.apvts.getParameter(Parameters::MIX_ID), "Mix"),
      output(*p.apvts.getParameter(Parameters::OUTPUT_ID), "Output"),
      snapPage(p),
      tonePage(p)
{
    setLookAndFeel(&look);
    setOpaque(true);
    addAndMakeVisible(name);
    addAndMakeVisible(tabs);
    addAndMakeVisible(presetBar);
    addAndMakeVisible(mix);
    addAndMakeVisible(output);
    addAndMakeVisible(snapPage);
    addChildComponent(tonePage);
    addChildComponent(about);
    presetBar.onLoad = [this] { tonePage.openStage(); };
    name.onClick = [this] { showNameMenu(); };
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

void LodestoneAudioProcessorEditor::showNameMenu()
{
    const auto* const display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds());
    const auto screen = display != nullptr ? display->userBounds.toNearestInt() : juce::Rectangle<int>{};

    // Skip sizes that do not fit the display
    std::vector<int> sizes;
    juce::PopupMenu menu;
    for (const int percent : {75, 100, 125, 150, 200})
    {
        const int width = Gui::baseWidth * percent / 100, height = Gui::baseHeight * percent / 100;
        if (percent > 100 && (width > screen.getWidth() || height > screen.getHeight()))
            break;
        sizes.push_back(percent);
        menu.addItem(static_cast<int>(sizes.size()), juce::String(percent) + " %", true, width == getWidth());
    }

    menu.addSeparator();
    menu.addItem(static_cast<int>(sizes.size()) + 1, "About");

    Gui::showMenu(name, std::move(menu), scale, name.getWidth(), [this, sizes, screen](const int id)
    {
        if (id > static_cast<int>(sizes.size()))
        {
            about.setVisible(true);
            return;
        }
        const int percent = sizes[static_cast<size_t>(id - 1)];
        setSize(Gui::baseWidth * percent / 100, Gui::baseHeight * percent / 100);
        // Standalone only: keep the window on screen
        if (auto* const window = getTopLevelComponent(); window != this && juce::JUCEApplicationBase::isStandaloneApp())
            window->setBounds(window->getBounds().constrainedWithin(screen));
    });
}

void LodestoneAudioProcessorEditor::updateActive() { plugin.spectrumFeed().setActive(isShowing()); }

void LodestoneAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(Gui::Colours::background);
}

void LodestoneAudioProcessorEditor::resized()
{
    scale = static_cast<float>(getWidth()) / static_cast<float>(Gui::baseWidth);
    const auto place = [this](auto& component, const juce::Rectangle<float> r)
    {
        component.setUiScale(scale);
        component.setBounds(Gui::scaled(r, scale));
    };
    // Header row centred between the top and the graph (y = 32)
    place(name, {6.0f, 13.0f, 154.0f, 38.0f});
    place(tabs, {190.0f, 19.0f, 124.0f, 30.0f});
    place(presetBar, {336.0f, 18.0f, 240.0f, 29.0f});
    place(mix, {620.0f, 19.0f, 116.0f, 30.0f});
    place(output, {764.0f, 19.0f, 116.0f, 30.0f});
    const auto page = getLocalBounds().withTop(Gui::scaled(52.0f, scale));
    about.setUiScale(scale);
    about.setBounds(getLocalBounds());
    snapPage.setBounds(page);
    tonePage.setBounds(page);
}
