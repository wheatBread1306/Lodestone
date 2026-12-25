#include "Widgets.h"
#include "../DSP/BinSaturator.h"
#include "../Parameters/PluginParameters.h"

#include <algorithm>
#include <cmath>

namespace Gui
{
    namespace
    {
        void drawBar(juce::Graphics& g, const juce::Rectangle<float> bar, const float proportion, const juce::Colour colour)
        {
            const float radius = bar.getHeight() * 0.5f;
            g.setColour(Colours::track);
            fillRounded(g, bar, radius);
            if (proportion > 0.0f)
            {
                g.setColour(colour);
                fillRounded(g, bar.withWidth(std::max(bar.getWidth() * proportion, bar.getHeight())), radius);
            }
        }

        [[nodiscard]] int cellAt(const juce::MouseEvent& e, const int width, const int count)
        {
            return std::clamp(e.x * count / std::max(width, 1), 0, count - 1);
        }
    }

    void showMenu(juce::Component& target, juce::PopupMenu menu, const float scale, const int minimumWidth,
                  std::function<void(int)> chosen)
    {
        menu.setLookAndFeel(&target.getLookAndFeel());
        const auto options = juce::PopupMenu::Options{}
                             .withTargetComponent(&target)
                             .withMinimumWidth(minimumWidth)
                             .withStandardItemHeight(scaled(menuItemHeight, scale));
        menu.showMenuAsync(options, [safe = juce::Component::SafePointer<juce::Component>(&target), chosen = std::move(chosen)](const int result)
        {
            if (safe != nullptr && result > 0)
                chosen(result);
        });
    }

    void showChoices(juce::Component& target, const juce::StringArray& choices, const int selected, const float scale,
                     std::function<void(int)> chosen)
    {
        juce::PopupMenu menu;
        for (int i = 0; i < choices.size(); ++i)
            menu.addItem(i + 1, choices[i], true, i == selected);
        showMenu(target, std::move(menu), scale, scaled(150.0f, scale), [chosen = std::move(chosen)](const int id) { chosen(id - 1); });
    }

    ValueControl::ValueControl(juce::RangedAudioParameter& p)
        : parameter(p), attachment(p, [this](const float v) { proportion = parameter.convertTo0to1(v); repaint(); })
    {
        setMouseClickGrabsKeyboardFocus(false);
        setMouseCursor(juce::MouseCursor::UpDownLeftRightResizeCursor);
        attachment.sendInitialUpdate();
    }

    juce::String ValueControl::number() const { return typed ? *typed + "|" : parameter.getText(proportion, 0); }

    juce::String ValueControl::unit() const
    {
        const auto text = parameter.getLabel();
        return text == ":1" ? juce::String(": 1") : text;
    }

    void ValueControl::mouseDown(const juce::MouseEvent& e)
    {
        finishDrag();
        finishTyping(true);
        if (e.mods.isPopupMenu())
        {
            typed = juce::String();
            setWantsKeyboardFocus(true);
            grabKeyboardFocus();
            repaint();
            return;
        }
        dragProportion = proportion;
        lastPosition = e.position;
    }

    void ValueControl::mouseDrag(const juce::MouseEvent& e)
    {
        if (!e.mods.isLeftButtonDown() || isTyping())
            return;
        const auto moved = e.position - std::exchange(lastPosition, e.position);
        const float distance = moved.x - (horizontalOnly ? 0.0f : moved.y);
        if (distance == 0.0f)
            return;
        if (!std::exchange(dragging, true))
            attachment.beginGesture();
        dragProportion = std::clamp(dragProportion + distance * (e.mods.isShiftDown() ? 0.1f : 1.0f) / (travel * scale), 0.0f, 1.0f);
        attachment.setValueAsPartOfGesture(parameter.convertFrom0to1(dragProportion));
    }

    void ValueControl::mouseDoubleClick(const juce::MouseEvent& e)
    {
        if (e.mods.isLeftButtonDown() && !e.mouseWasDraggedSinceMouseDown())
            attachment.setValueAsCompleteGesture(parameter.convertFrom0to1(parameter.getDefaultValue()));
    }

    void ValueControl::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
    {
        const float moved = (wheel.isReversed ? -wheel.deltaY : wheel.deltaY) * (e.mods.isShiftDown() ? 0.01f : 0.1f);
        if (moved == 0.0f || dragging || isTyping())
            return;
        // Always move at least one step
        const float current = parameter.convertFrom0to1(proportion);
        const float target = parameter.convertFrom0to1(std::clamp(proportion + moved, 0.0f, 1.0f));
        const float step = moved > 0.0f ? Parameters::valueStep : -Parameters::valueStep;
        attachment.setValueAsCompleteGesture(target != current ? target : parameter.getNormalisableRange().snapToLegalValue(current + step));
    }

    bool ValueControl::keyPressed(const juce::KeyPress& key)
    {
        if (!isTyping())
            return false;
        const auto character = key.getTextCharacter();
        if (key.isKeyCode(juce::KeyPress::returnKey) || key.isKeyCode(juce::KeyPress::escapeKey))
            finishTyping(key.isKeyCode(juce::KeyPress::returnKey));
        else if (key.isKeyCode(juce::KeyPress::backspaceKey))
            typed = typed->dropLastCharacters(1);
        else if (character > 32 && character < 127 && typed->length() < 8)
            *typed += juce::String::charToString(character);
        repaint();
        return true;    // Keep keys away from host shortcuts while typing
    }

    void ValueControl::finishDrag()
    {
        if (std::exchange(dragging, false))
            attachment.endGesture();
    }

    void ValueControl::finishTyping(const bool accept)
    {
        if (!isTyping())
            return;
        const auto text = *std::exchange(typed, std::nullopt);
        if (accept && text.isNotEmpty())
            attachment.setValueAsCompleteGesture(parameter.convertFrom0to1(std::clamp(parameter.getValueForText(text), 0.0f, 1.0f)));
        setWantsKeyboardFocus(false);
        if (hasKeyboardFocus(false))
            giveAwayKeyboardFocus();
        repaint();
    }

    void StackedValue::setHighlighted(const bool shouldBeHighlighted)
    {
        if (std::exchange(highlighted, shouldBeHighlighted) != shouldBeHighlighted)
            repaint();
    }

    void StackedValue::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        auto area = getLocalBounds();
        g.setFont(font(12.0f, scale));
        g.setColour(Colours::textDim);
        g.drawText(label, area.removeFromTop(scaled(16.0f, scale)), juce::Justification::centredLeft, false);
        const auto bar = area.removeFromBottom(scaled(3.0f, scale));
        g.setFont(font(18.0f, scale));
        g.setColour(isTyping() ? Colours::accent : Colours::text);
        g.drawText(number() + " " + unit(), area, juce::Justification::centredLeft, false);
        drawBar(g, bar.toFloat(), proportion, highlighted ? Colours::accent : Colours::textDim);
    }

    void InlineValue::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        auto area = getLocalBounds();
        const auto bar = area.removeFromBottom(scaled(3.0f, scale));
        g.setFont(font(12.5f, scale));
        g.setColour(Colours::textDim);
        g.drawText(label, area, juce::Justification::centredLeft, false);
        g.setFont(font(16.0f, scale));
        g.setColour(isTyping() ? Colours::accent : Colours::text);
        g.drawText(number() + " " + unit(), area, juce::Justification::centredRight, false);
        drawBar(g, bar.toFloat(), proportion, Colours::textDim);
    }

    void WideSlider::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        auto area = getLocalBounds().toFloat();
        const auto text = area.removeFromTop(34.0f * scale);
        g.setFont(font(15.0f, scale));
        g.setColour(Colours::textDim);
        g.drawText(label, text, juce::Justification::centredLeft, false);
        g.setFont(font(24.0f, scale, Weight::semiBold));
        g.setColour(isTyping() ? Colours::accent : Colours::text);
        g.drawText(number() + " " + unit(), text, juce::Justification::centredRight, false);

        const float radius = 4.0f * scale, thumbWidth = thumb * scale;
        const auto slot = area.reduced(0.0f, 5.0f * scale);
        const float left = (slot.getWidth() - thumbWidth) * proportion;
        g.setColour(Colours::well);
        fillRounded(g, slot, radius);
        if (left > 0.0f)
        {
            g.setColour(Colours::accent);
            fillRounded(g, slot.withWidth(left + thumbWidth * 0.5f), radius);
        }
        g.setColour(Colours::text);
        fillRounded(g, area.withX(left).withWidth(thumbWidth), 2.0f * scale);
    }

    Switch::Switch(juce::RangedAudioParameter& p, juce::String labelText, const float onValue)
        : label(std::move(labelText)), valueWhenOn(onValue),
          attachment(p, [this](const float v) { on = v > valueWhenOn - 0.5f && v < valueWhenOn + 0.5f; repaint(); })
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        attachment.sendInitialUpdate();
    }

    void Switch::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        auto area = getLocalBounds().toFloat();
        const auto pill = area.removeFromRight(28.0f * scale).withSizeKeepingCentre(28.0f * scale, 15.0f * scale);
        g.setColour(on ? Colours::text : Colours::track);
        fillRounded(g, pill, pill.getHeight() * 0.5f);
        g.setColour(on ? Colours::background : Colours::textDim);
        fillCircle(g, {on ? pill.getRight() - 7.5f * scale : pill.getX() + 7.5f * scale, pill.getCentreY()}, 5.0f * scale);
        if (label.isNotEmpty())
        {
            g.setFont(font(12.5f, scale));
            g.setColour(on ? Colours::text : Colours::textDim);
            g.drawText(label, area.withTrimmedRight(8.0f * scale), juce::Justification::centredRight, false);
        }
    }

    void Switch::mouseDown(const juce::MouseEvent& e)
    {
        if (e.mods.isLeftButtonDown())
            attachment.setValueAsCompleteGesture(on ? 0.0f : valueWhenOn);
    }

    SegmentedChoice::SegmentedChoice(juce::AudioParameterChoice& p)
        : choices(p.choices), attachment(p, [this](const float v) { selected = static_cast<int>(v + 0.5f); repaint(); })
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        attachment.sendInitialUpdate();
    }

    void SegmentedChoice::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        const auto area = getLocalBounds().toFloat();
        const float width = area.getWidth() / static_cast<float>(choices.size());
        g.setColour(Colours::well);
        fillRounded(g, area, 4.0f * scale);
        g.setFont(font(14.0f, scale));
        for (int i = 0; i < choices.size(); ++i)
        {
            const auto cell = area.withWidth(width).translated(width * static_cast<float>(i), 0.0f);
            if (i == selected)
            {
                g.setColour(Colours::track);
                fillRounded(g, cell, 4.0f * scale);
            }
            g.setColour(i == selected ? Colours::text : Colours::textDim);
            g.drawText(choices[i], cell, juce::Justification::centred, false);
        }
    }

    void SegmentedChoice::mouseDown(const juce::MouseEvent& e)
    {
        if (e.mods.isLeftButtonDown())
            attachment.setValueAsCompleteGesture(static_cast<float>(cellAt(e, getWidth(), choices.size())));
    }

    ShapeChooser::ShapeChooser(juce::AudioParameterChoice& p)
        : choices(p.choices), attachment(p, [this](const float v) { selected = static_cast<int>(v + 0.5f); repaint(); })
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        attachment.sendInitialUpdate();
    }

    void ShapeChooser::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        const float gap = 2.0f * scale, step = (static_cast<float>(getWidth()) + gap) / static_cast<float>(choices.size());
        for (int i = 0; i < choices.size(); ++i)
        {
            auto cell = getLocalBounds().toFloat().withWidth(step - gap).translated(step * static_cast<float>(i), 0.0f);
            const auto name = cell.removeFromBottom(18.0f * scale);
            const bool chosen = i == selected;
            g.setColour(chosen ? Colours::text : Colours::track);
            fillRounded(g, cell, 3.0f * scale);

            // Plots the real transfer function for inputs 0..4
            const auto plot = cell.reduced(6.0f * scale, 6.0f * scale);
            const float thickness = 1.7f * scale, pixel = 1.0f / g.getInternalContext().getPhysicalPixelScaleFactor();
            const auto heightAt = [&](const float x)
            {
                const float v = Lodestone::BinSaturator::shape(4.0f * x / plot.getWidth(), static_cast<Lodestone::SaturatorShape>(i));
                return plot.getCentreY() - v * plot.getHeight() * 0.5f;
            };
            g.setColour(chosen ? Colours::onLight : Colours::textDim);
            for (float x = 0.0f; x < plot.getWidth(); x += pixel)
            {
                const float a = heightAt(x), b = heightAt(x + pixel);
                g.fillRect(plot.getX() + x, std::min(a, b) - thickness * 0.5f, pixel, std::abs(a - b) + thickness);
            }

            g.setFont(font(12.0f, scale));
            g.setColour(chosen ? Colours::text : Colours::textDim);
            g.drawText(choices[i], name, juce::Justification::centred, false);
        }
    }

    void ShapeChooser::mouseDown(const juce::MouseEvent& e)
    {
        if (e.mods.isLeftButtonDown())
            attachment.setValueAsCompleteGesture(static_cast<float>(cellAt(e, getWidth(), choices.size())));
    }

    void Tabs::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        const int width = getWidth() / static_cast<int>(names.size()), bar = scaled(3.0f, scale);
        g.setFont(font(17.0f, scale));
        for (int i = 0; i < static_cast<int>(names.size()); ++i)
        {
            const juce::Rectangle<int> cell{i * width, 0, width - scaled(22.0f, scale), getHeight()};
            const auto name = names[static_cast<size_t>(i)];
            g.setColour(i == selected ? Colours::text : Colours::textDim);
            g.drawText(name, cell.withTrimmedBottom(bar), juce::Justification::centred, false);
            if (i == selected)
            {
                g.setColour(Colours::accent);
                g.fillRect(cell.withTop(getHeight() - bar));
            }
        }
    }

    void Tabs::mouseDown(const juce::MouseEvent& e)
    {
        const int index = cellAt(e, getWidth(), static_cast<int>(names.size()));
        if (std::exchange(selected, index) == index)
            return;
        repaint();
        if (onSelect)
            onSelect(index);
    }

    void NameButton::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        drawLogo(g, scaled({3.5f, 7.0f, 24.0f, 24.0f}, scale).toFloat());
        g.setColour(isMouseOver() ? Colours::accent : Colours::text);
        g.setFont(font(titleHeight, scale, Weight::medium));
        g.drawText("Lodestone", getLocalBounds().withTrimmedLeft(scaled(37.5f, scale)), juce::Justification::centredLeft, false);
    }

    void NameButton::mouseDown(const juce::MouseEvent& e)
    {
        if (e.mods.isLeftButtonDown() && onClick)
            onClick();
    }
}
