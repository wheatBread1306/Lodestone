#pragma once

#include "Style.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <utility>

namespace Gui
{
    class Widget : public juce::Component
    {
    public:
        Widget() { setOpaque(true); }

        void setUiScale(const float newScale) noexcept { scale = newScale; }

        void setDimmed(const bool shouldBeDimmed)
        {
            if (std::exchange(dimmed, shouldBeDimmed) != shouldBeDimmed)
                repaint();
        }

    protected:
        [[nodiscard]] juce::Colour shade(const juce::Colour c) const
        {
            return dimmed ? c.interpolatedWith(Colours::background, 0.6f) : c;
        }

        float scale = 1.0f;

    private:
        bool dimmed = false;
    };

    class ValueBar final : public Widget
    {
    public:
        ValueBar(juce::RangedAudioParameter& p, const juce::String& labelText)
            : parameter(p), label(labelText), attachment(p, [this](const float v) { valueChanged(v); })
        {
            attachment.sendInitialUpdate();
        }

        ~ValueBar() override { finishDrag(); }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(Colours::background);
            auto bar = getLocalBounds();
            const auto name = bar.removeFromTop(scaled(15.0f, scale));

            g.setFont(font(12.0f, scale));
            g.setColour(Colours::textDim);
            g.drawText(label, name, juce::Justification::centredLeft, false);

            g.setColour(Colours::track);
            g.fillRect(bar);
            g.setColour(Colours::accentMuted);
            g.fillRect(bar.toFloat().withWidth(static_cast<float>(bar.getWidth()) * proportion));

            const auto unit = parameter.getLabel();
            g.setFont(font(13.0f, scale));
            g.setColour(Colours::text);
            g.drawText(parameter.getText(proportion, 0) + (unit.startsWithChar(':') ? "" : " ") + unit,
                       bar.reduced(scaled(6.0f, scale), 0), juce::Justification::centredLeft, false);
        }

        void mouseDown(const juce::MouseEvent&) override { dragStart = proportion; }

        void mouseDrag(const juce::MouseEvent& e) override
        {
            if (!e.mods.isLeftButtonDown())
                return;
            if (!std::exchange(dragging, true))
                attachment.beginGesture();

            constexpr float fullTravel = 200.0f;
            const float moved = static_cast<float>(-e.getDistanceFromDragStartY()) / (fullTravel * scale);
            attachment.setValueAsPartOfGesture(parameter.convertFrom0to1(std::clamp(dragStart + moved, 0.0f, 1.0f)));
        }

        void mouseUp(const juce::MouseEvent&) override { finishDrag(); }

        void mouseDoubleClick(const juce::MouseEvent&) override
        {
            attachment.setValueAsCompleteGesture(parameter.convertFrom0to1(parameter.getDefaultValue()));
        }

    private:
        void valueChanged(const float value)
        {
            proportion = parameter.convertTo0to1(value);
            repaint();
        }

        void finishDrag()
        {
            if (std::exchange(dragging, false))
                attachment.endGesture();
        }

        juce::RangedAudioParameter& parameter;
        juce::String label;
        float proportion = 0.0f;
        float dragStart = 0.0f;
        bool dragging = false;
        juce::ParameterAttachment attachment;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ValueBar)
    };

    class Toggle final : public Widget
    {
    public:
        Toggle(juce::RangedAudioParameter& p, const juce::String& labelText)
            : label(labelText), attachment(p, [this](const float v) { on = v > 0.5f; repaint(); })
        {
            attachment.sendInitialUpdate();
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(Colours::background);
            auto area = getLocalBounds();
            const int side = scaled(11.0f, scale);
            const auto box = area.removeFromLeft(side).withSizeKeepingCentre(side, side);
            g.setColour(on ? Colours::accent : Colours::track);
            g.fillRect(box);
            if (!on)
            {
                g.setColour(Colours::textDim);
                g.drawRect(box, std::max(1, scaled(1.0f, scale)));
            }

            area.removeFromLeft(scaled(5.0f, scale));
            g.setFont(font(12.0f, scale));
            g.setColour(on ? Colours::text : Colours::textDim);
            g.drawText(label, area, juce::Justification::centredLeft, false);
        }

        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isLeftButtonDown())
                attachment.setValueAsCompleteGesture(on ? 0.0f : 1.0f);
        }

    private:
        juce::String label;
        bool on = false;
        juce::ParameterAttachment attachment;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Toggle)
    };

    class SegmentedChoice final : public Widget
    {
    public:
        explicit SegmentedChoice(juce::AudioParameterChoice& p)
            : choices(p.choices), attachment(p, [this](const float v) { selected = static_cast<int>(v + 0.5f); repaint(); })
        {
            attachment.sendInitialUpdate();
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(Colours::track);
            g.setFont(font(13.0f, scale));
            for (int i = 0; i < choices.size(); ++i)
            {
                const int left = getWidth() * i / choices.size();
                const int right = getWidth() * (i + 1) / choices.size();
                const juce::Rectangle<int> cell{left, 0, right - left, getHeight()};
                if (i == selected)
                {
                    g.setColour(Colours::accent);
                    g.fillRect(cell);
                }
                g.setColour(i == selected ? Colours::onAccent : Colours::textDim);
                g.drawText(choices[i], cell, juce::Justification::centred, false);
            }
        }

        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isLeftButtonDown())
                attachment.setValueAsCompleteGesture(static_cast<float>(
                    std::clamp(e.x * choices.size() / std::max(getWidth(), 1), 0, choices.size() - 1)));
        }

    private:
        juce::StringArray choices;
        int selected = 0;
        juce::ParameterAttachment attachment;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SegmentedChoice)
    };

    class MenuChoice final : public Widget
    {
    public:
        explicit MenuChoice(juce::AudioParameterChoice& p)
            : label(p.getName(64)), choices(p.choices),
              attachment(p, [this](const float v) { selected = static_cast<int>(v + 0.5f); repaint(); })
        {
            attachment.sendInitialUpdate();
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(shade(Colours::track));
            auto area = getLocalBounds().reduced(scaled(8.0f, scale), 0);

            const int step = std::max(1, scaled(1.5f, scale));
            const auto arrow = area.removeFromRight(step * 6);
            const int top = getHeight() / 2 - step * 3 / 2;
            g.setColour(shade(Colours::textDim));
            for (int i = 0; i < 3; ++i)
                g.fillRect(arrow.getX() + i * step, top + i * step, step * (6 - 2 * i), step);

            g.setFont(font(13.0f, scale));
            g.drawText(label, area.removeFromLeft(scaled(40.0f, scale)), juce::Justification::centredLeft, false);
            g.setColour(shade(Colours::text));
            g.drawText(choices[selected], area, juce::Justification::centredLeft, false);
        }

        void mouseDown(const juce::MouseEvent& e) override
        {
            if (!e.mods.isLeftButtonDown())
                return;

            juce::PopupMenu menu;
            menu.setLookAndFeel(&getLookAndFeel());
            for (int i = 0; i < choices.size(); ++i)
                menu.addItem(i + 1, choices[i], true, i == selected);

            const auto options = juce::PopupMenu::Options{}
                                 .withTargetComponent(this)
                                 .withMinimumWidth(getWidth())
                                 .withStandardItemHeight(scaled(24.0f, scale));
            menu.showMenuAsync(options, [safe = juce::Component::SafePointer<MenuChoice>(this)](const int result)
            {
                if (safe != nullptr && result > 0)
                    safe->attachment.setValueAsCompleteGesture(static_cast<float>(result - 1));
            });
        }

    private:
        juce::String label;
        juce::StringArray choices;
        int selected = 0;
        juce::ParameterAttachment attachment;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MenuChoice)
    };
}
