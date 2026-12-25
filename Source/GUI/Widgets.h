#pragma once

#include "Shapes.h"
#include "Style.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <functional>
#include <optional>
#include <utility>

// All widgets are opaque, so a repaint never reaches their parents
namespace Gui
{
    class Widget : public juce::Component
    {
    public:
        Widget() { setOpaque(true); }

        void setUiScale(const float newScale) noexcept { scale = newScale; }

        void setBackground(const juce::Colour colour)
        {
            if (std::exchange(background, colour) != colour)
                repaint();
        }

    protected:
        float scale = 1.0f;
        juce::Colour background = Colours::background;
    };

    // Calls chosen with the item id
    void showMenu(juce::Component& target, juce::PopupMenu menu, float scale, int minimumWidth, std::function<void(int)> chosen);
    inline constexpr float menuItemHeight = 26.0f;

    // Calls chosen with the index
    void showChoices(juce::Component& target, const juce::StringArray& choices, int selected, float scale,
                     std::function<void(int)> chosen);

    /**
     * Continuous value; subclasses paint.
     * Drag or wheel to change, Shift for fine, double-click to reset, right-click to type.
     */
    class ValueControl : public Widget
    {
    public:
        explicit ValueControl(juce::RangedAudioParameter& p);
        ~ValueControl() override { finishDrag(); }

        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent&) override { finishDrag(); }
        void mouseDoubleClick(const juce::MouseEvent& e) override;
        void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
        bool keyPressed(const juce::KeyPress& key) override;
        void focusLost(FocusChangeType) override { finishTyping(true); }

    protected:
        [[nodiscard]] juce::String number() const;      // the typed text while typing
        [[nodiscard]] juce::String unit() const;
        [[nodiscard]] bool isTyping() const noexcept { return typed.has_value(); }

        float proportion = 0.0f;
        float travel = 200.0f;          // full-range drag length, base size
        bool horizontalOnly = false;

    private:
        void finishDrag();
        void finishTyping(bool accept);

        juce::RangedAudioParameter& parameter;
        float dragProportion = 0.0f;
        juce::Point<float> lastPosition;
        bool dragging = false;
        std::optional<juce::String> typed;
        juce::ParameterAttachment attachment;
    };

    class StackedValue final : public ValueControl
    {
    public:
        StackedValue(juce::RangedAudioParameter& p, juce::String labelText) : ValueControl(p), label(std::move(labelText)) {}
        void setHighlighted(bool shouldBeHighlighted);
        void paint(juce::Graphics& g) override;

    private:
        juce::String label;
        bool highlighted = false;
    };

    class InlineValue final : public ValueControl
    {
    public:
        InlineValue(juce::RangedAudioParameter& p, juce::String labelText) : ValueControl(p), label(std::move(labelText)) {}
        void paint(juce::Graphics& g) override;

    private:
        juce::String label;
    };

    class WideSlider final : public ValueControl
    {
    public:
        WideSlider(juce::RangedAudioParameter& p, juce::String labelText) : ValueControl(p), label(std::move(labelText)) { horizontalOnly = true; }
        void resized() override { travel = static_cast<float>(getWidth()) / scale - thumb; }
        void paint(juce::Graphics& g) override;

    private:
        static constexpr float thumb = 8.0f;    // base size
        juce::String label;
    };

    class Switch final : public Widget
    {
    public:
        // On when the value equals onValue; off sets 0
        Switch(juce::RangedAudioParameter& p, juce::String labelText, float onValue = 1.0f);
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override;

    private:
        juce::String label;
        float valueWhenOn;
        bool on = false;
        juce::ParameterAttachment attachment;
    };

    class SegmentedChoice final : public Widget
    {
    public:
        explicit SegmentedChoice(juce::AudioParameterChoice& p);
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override;

    private:
        juce::StringArray choices;
        int selected = 0;
        juce::ParameterAttachment attachment;
    };

    class ShapeChooser final : public Widget
    {
    public:
        explicit ShapeChooser(juce::AudioParameterChoice& p);
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override;

    private:
        juce::StringArray choices;
        int selected = 0;
        juce::ParameterAttachment attachment;
    };

    class Tabs final : public Widget
    {
    public:
        std::function<void(int)> onSelect;
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override;

    private:
        static constexpr std::array names{"Snap", "Tone"};
        int selected = 0;
    };

    class NameButton final : public Widget
    {
    public:
        NameButton() { setMouseCursor(juce::MouseCursor::PointingHandCursor); }

        std::function<void()> onClick;
        void paint(juce::Graphics& g) override;
        void mouseEnter(const juce::MouseEvent&) override { repaint(); }
        void mouseExit(const juce::MouseEvent&) override { repaint(); }
        void mouseDown(const juce::MouseEvent& e) override;
    };
}
