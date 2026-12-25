#include "SnapPage.h"
#include "Gpu/GpuCanvas.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Gui
{
    namespace
    {
        constexpr std::array noteNames{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        constexpr unsigned blackKeys = 0b0101'0100'1010;

        [[nodiscard]] constexpr bool isBlack(const int note) noexcept { return ((blackKeys >> note) & 1u) != 0; }
        [[nodiscard]] constexpr bool hasNote(const Lodestone::NoteMask mask, const int note) noexcept { return ((mask >> note) & 1) != 0; }

        [[nodiscard]] juce::AudioParameterChoice& choice(LodestoneAudioProcessor& p, const char* id)
        {
            return *static_cast<juce::AudioParameterChoice*>(p.apvts.getParameter(id));
        }

        // radius at base size
        [[nodiscard]] float radiusOf(const float decibels) noexcept
        {
            const float size = std::clamp((decibels - PeakTracker::floorDb) * (1.0f / 60.0f), 0.0f, 1.0f);
            return 1.5f + 11.5f * size * size;
        }
    }

    LaneView::LaneView(LodestoneAudioProcessor& p)
        : processor(p),
          amount(*p.apvts.getRawParameterValue(Parameters::AMOUNT_ID)),
          rangeLow(*p.apvts.getRawParameterValue(Parameters::RANGE_LOW_ID)),
          rangeHigh(*p.apvts.getRawParameterValue(Parameters::RANGE_HIGH_ID)),
          clock(*this, [this](const float seconds) { tick(seconds); })
    {
        setOpaque(true);
        setInterceptsMouseClicks(false, false);
    }

    void LaneView::tick(const float seconds)
    {
        if (processor.spectrumFeed().pull())
            tracker.observe(processor.spectrumFeed().readBuffer());
        const auto newMask = processor.targetMask();
        const auto [low, high] = std::minmax({rangeLow.load(std::memory_order_relaxed), rangeHigh.load(std::memory_order_relaxed)});
        tracker.advance(seconds, {.mask = newMask, .amount = amount.load(std::memory_order_relaxed) * 0.01f, .lowHz = low, .highHz = high});

        // Skip repaints when silent and unchanged
        const bool empty = tracker.tracks().empty();
        const bool maskChanged = std::exchange(mask, newMask) != newMask;
        if (!std::exchange(wasEmpty, empty) || !empty || maskChanged)
            repaint();
    }

    void LaneView::paint(juce::Graphics& g)
    {
        clock.paintedByGpu = dynamic_cast<Gpu::Canvas*>(&g.getInternalContext()) != nullptr;
        g.fillAll(Colours::well);
        const float width = static_cast<float>(getWidth()), height = static_cast<float>(getHeight());
        const float column = width / 12.0f, row = height / static_cast<float>(numOctaves);

        // Louder notes get thicker, brighter lines
        std::array<float, 12> energy{};
        for (const auto& t : tracker.tracks())
        {
            const float r = radiusOf(t.decibels);
            const int note = static_cast<int>(std::floor(t.target() + 0.5f));
            if (std::abs(t.target() - static_cast<float>(note)) < 0.01f)
                energy[static_cast<size_t>(((note % 12) + 12) % 12)] += r * r;
        }
        for (int n = 0; n < 12; ++n)
        {
            if (!hasNote(mask, n))
                continue;
            const float e = std::min(energy[static_cast<size_t>(n)] * (1.0f / 250.0f), 1.0f);
            const float thickness = (1.0f + 1.6f * e) * scale;
            g.setColour(Colours::text.withAlpha(0.18f + 0.55f * e));
            g.fillRect((static_cast<float>(n) + 0.5f) * column - thickness * 0.5f, 0.0f, thickness, height);
        }

        // Placed at the target; an input from the neighbouring octave lands outside the grid
        const auto place = [&](const PeakTracker::Track& t, auto&& draw)
        {
            const float target = t.target();
            const int octave = static_cast<int>(std::floor((target + 0.5f) * (1.0f / 12.0f)));
            const int rowIndex = octave - 1 - firstOctave;
            if (rowIndex < 0 || rowIndex >= numOctaves)
                return;
            const auto xOf = [&](const float note) { return (note - static_cast<float>(octave * 12) + 0.5f) * column; };
            const float fade = std::clamp((t.decibels - PeakTracker::floorDb + 6.0f) * (1.0f / 6.0f), 0.0f, 1.0f);
            draw(xOf(t.note), xOf(t.note + t.moved), height - (static_cast<float>(rowIndex) + 0.5f) * row,
                 radiusOf(t.decibels) * scale, fade);
        };
        for (const auto& t : tracker.tracks())
            place(t, [&](const float from, const float to, const float y, const float r, const float fade)
            {
                const float dot = std::max(2.0f * scale, r * 0.45f);
                const auto colour = Colours::accent.withAlpha(fade);
                if (from < to)
                    fillTaper(g, {from, to, y, scale, r * 0.8f, 0.12f, 0.75f}, colour);
                else
                    fillTaper(g, {to, from, y, r * 0.8f, scale, 0.75f, 0.12f}, colour);
                g.setColour(Colours::textDim.withAlpha(fade));
                fillCircle(g, {from, y}, dot);
            });
        for (const auto& t : tracker.tracks())
            place(t, [&](const float from, const float to, const float y, const float r, const float fade)
            {
                g.setColour((std::abs(to - from) > 0.01f * column || hasNote(mask, static_cast<int>(std::floor(t.target() + 0.5f)) % 12)
                                 ? Colours::accent : Colours::textDim).withAlpha(fade));
                fillCircle(g, {to, y}, r);
            });
    }

    PianoKeys::PianoKeys(LodestoneAudioProcessor& p)
        : processor(p), mask(p.targetMask()),
          rootAttachment(choice(p, Parameters::ROOT_ID), [this](const float v) { root = static_cast<int>(v + 0.5f); repaint(); }),
          modeAttachment(choice(p, Parameters::MODE_ID), [this](const float v) { midi = v > 0.5f; repaint(); })
    {
        rootAttachment.sendInitialUpdate();
        modeAttachment.sendInitialUpdate();
        startTimerHz(30);
    }

    void PianoKeys::timerCallback()
    {
        const auto current = processor.targetMask();
        if (std::exchange(mask, current) != current)
            repaint();
    }

    juce::Rectangle<float> PianoKeys::keyArea(const int note) const
    {
        const float column = static_cast<float>(getWidth()) / 12.0f, top = 7.0f * scale;
        const float height = (static_cast<float>(getHeight()) - top) * (isBlack(note) ? 0.66f : 1.0f);
        return {static_cast<float>(note) * column + 1.5f * scale, top, column - 3.0f * scale, height};
    }

    int PianoKeys::keyAt(const juce::Point<float> position) const
    {
        const int note = std::clamp(static_cast<int>(position.x * 12.0f / static_cast<float>(std::max(getWidth(), 1))), 0, 11);
        return keyArea(note).contains(position) ? note : -1;
    }

    void PianoKeys::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        const float radius = 4.0f * scale;
        for (int n = 0; n < 12; ++n)
        {
            const auto key = keyArea(n);
            const bool on = hasNote(mask, n), black = isBlack(n);
            g.setColour(on ? (black ? Colours::blackKeyOn : Colours::whiteKeyOn) : black ? Colours::blackKeyOff : Colours::whiteKeyOff);
            fillRounded(g, key.withTop(key.getY() - radius), radius);

            auto text = key;
            g.setFont(font(16.0f, scale, Weight::semiBold));
            g.setColour(on ? Colours::onLight : Colours::textDim);
            g.drawText(noteNames[static_cast<size_t>(n)], text.removeFromBottom(36.0f * scale), juce::Justification::centred, false);
            if (n == root && !midi)
            {
                const auto badge = key.withHeight(18.0f * scale).withSizeKeepingCentre(38.0f * scale, 18.0f * scale).translated(0.0f, 10.0f * scale);
                g.setColour(Colours::accentDeep);
                fillRounded(g, badge, badge.getHeight() * 0.5f);
                g.setFont(font(11.5f, scale));
                g.setColour(Colours::text);
                g.drawText("Root", badge, juce::Justification::centred, false);
            }
        }
        g.setColour(Colours::accentDeep);
        g.fillRect(0.0f, 0.0f, static_cast<float>(getWidth()), 7.0f * scale);
    }

    void PianoKeys::mouseMove(const juce::MouseEvent& e)
    {
        setMouseCursor(!midi && keyAt(e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void PianoKeys::mouseDown(const juce::MouseEvent& e)
    {
        const int note = keyAt(e.position);
        if (e.mods.isLeftButtonDown() && !midi && note >= 0)
            rootAttachment.setValueAsCompleteGesture(static_cast<float>(note));
    }

    KeyTitle::KeyTitle(LodestoneAudioProcessor& p)
        : processor(p), rootChoice(choice(p, Parameters::ROOT_ID)), scaleChoice(choice(p, Parameters::SCALE_ID)),
          rootAttachment(rootChoice, [this](const float v) { root = static_cast<int>(v + 0.5f); repaint(); }),
          scaleAttachment(scaleChoice, [this](const float v) { scaleIndex = static_cast<int>(v + 0.5f); repaint(); }),
          modeAttachment(choice(p, Parameters::MODE_ID), [this](const float v) { midi = v > 0.5f; repaint(); })
    {
        rootAttachment.sendInitialUpdate();
        scaleAttachment.sendInitialUpdate();
        modeAttachment.sendInitialUpdate();
        startTimerHz(30);
    }

    void KeyTitle::timerCallback()
    {
        const auto current = midi ? processor.targetMask() : Lodestone::NoteMask{0};
        if (std::exchange(held, current) != current)
            repaint();
    }

    juce::String KeyTitle::titleText() const
    {
        if (!midi)
            return rootChoice.choices[root] + " " + scaleChoice.choices[scaleIndex];
        juce::StringArray names;
        for (int n = 0; n < 12; ++n)
            if (hasNote(held, n))
                names.add(noteNames[static_cast<size_t>(n)]);
        return names.isEmpty() ? juce::String("No notes held") : names.joinIntoString(" ");
    }

    juce::Font KeyTitle::titleFont() const
    {
        const auto full = font(titleHeight, scale, Weight::medium);
        const float room = static_cast<float>(getWidth()) - (midi ? 4.0f : 34.0f) * scale;      // room for the arrow
        const float width = juce::GlyphArrangement::getStringWidth(full, titleText());
        return width > room ? font(titleHeight * room / width, scale, Weight::medium) : full;
    }

    KeyTitle::Part KeyTitle::partAt(const float x) const
    {
        if (midi)
            return Part::none;
        const float rootWidth = juce::GlyphArrangement::getStringWidth(titleFont(), rootChoice.choices[root] + " ");
        const float all = rootWidth + juce::GlyphArrangement::getStringWidth(titleFont(), scaleChoice.choices[scaleIndex]) + 34.0f * scale;
        return x < rootWidth ? Part::root : x < all ? Part::scale : Part::none;
    }

    void KeyTitle::setHovered(const Part part)
    {
        if (std::exchange(hovered, part) == part)
            return;
        setMouseCursor(part == Part::none ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
        repaint();
    }

    void KeyTitle::mouseMove(const juce::MouseEvent& e) { setHovered(partAt(e.position.x)); }

    void KeyTitle::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        auto area = getLocalBounds().toFloat();
        const auto big = titleFont();
        g.setFont(big);
        if (midi)
        {
            g.setColour(held == 0 ? Colours::textDim : Colours::text);
            g.drawText(titleText(), area, juce::Justification::centredLeft, false);
            return;
        }

        const auto draw = [&](const juce::String& text, const Part part)
        {
            const float width = juce::GlyphArrangement::getStringWidth(big, text);
            g.setColour(hovered == part ? Colours::accent : Colours::text);
            g.drawText(text, area.removeFromLeft(width + 1.0f).withWidth(width + 4.0f * scale), juce::Justification::centredLeft, false);
        };
        draw(rootChoice.choices[root], Part::root);
        area.removeFromLeft(juce::GlyphArrangement::getStringWidth(big, " "));
        draw(scaleChoice.choices[scaleIndex], Part::scale);
        g.setColour(hovered == Part::scale ? Colours::accent : Colours::textDim);
        fillArrow(g, juce::Rectangle<float>(10.0f * scale, 6.0f * scale).withCentre({area.getX() + 16.0f * scale, area.getCentreY() + 1.5f * scale}));
    }

    void KeyTitle::mouseDown(const juce::MouseEvent& e)
    {
        const auto part = partAt(e.position.x);
        if (!e.mods.isLeftButtonDown() || part == Part::none)
            return;
        const bool forRoot = part == Part::root;
        showChoices(*this, (forRoot ? rootChoice : scaleChoice).choices, forRoot ? root : scaleIndex, scale, [this, forRoot](const int index)
        {
            (forRoot ? rootAttachment : scaleAttachment).setValueAsCompleteGesture(static_cast<float>(index));
        });
    }

    SnapPage::SnapPage(LodestoneAudioProcessor& p)
        : title(p), mode(choice(p, Parameters::MODE_ID)), quality(choice(p, Parameters::QUALITY_ID)), lanes(p), keys(p), amount(*p.apvts.getParameter(Parameters::AMOUNT_ID), "Amount")
    {
        setOpaque(true);
        addAndMakeVisible(title);
        addAndMakeVisible(mode);
        addAndMakeVisible(quality);
        addAndMakeVisible(lanes);
        addAndMakeVisible(keys);
        addAndMakeVisible(amount);
    }

    void SnapPage::paint(juce::Graphics& g)
    {
        g.fillAll(Colours::background);
        g.setColour(Colours::textDim);
        g.setFont(font(11.0f, scale));
        const float row = static_cast<float>(lanes.getHeight()) / static_cast<float>(LaneView::numOctaves);
        for (int i = 0; i < LaneView::numOctaves; ++i)
            g.drawText(juce::String(LaneView::firstOctave + i),
                       juce::Rectangle<float>(0.0f, static_cast<float>(lanes.getBottom()) - row * static_cast<float>(i + 1), 32.0f * scale, row),
                       juce::Justification::centredRight, false);
    }

    void SnapPage::resized()
    {
        scale = static_cast<float>(getWidth()) / static_cast<float>(baseWidth);
        const auto place = [this](auto& c, const juce::Rectangle<float> r)
        {
            c.setUiScale(scale);
            c.setBounds(scaled(r, scale));
        };
        // The page starts at y = 52 in the editor
        place(lanes, graphArea);
        place(keys, {44.0f, 282.0f, 836.0f, 112.0f});
        place(mode, {44.0f, 414.0f, 116.0f, 26.0f});
        place(quality, {184.0f, 414.0f, 116.0f, 26.0f});
        place(title, {44.0f, 446.0f, 270.0f, 44.0f});
        place(amount, {324.0f, 411.0f, 556.0f, 82.0f});
    }
}
