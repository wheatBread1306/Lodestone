#pragma once

#include "../PluginProcessor.h"
#include "SpectrumScale.h"

#include <array>
#include <functional>
#include <optional>
#include <vector>

namespace Gui
{
    [[nodiscard]] juce::Colour lineColour(KeySnap::Stage stage);

    class SpectrumImage final
    {
    public:
        void render(const KeySnap::SpectrumFrame& frame, const SpectrumState& state, int width, int height,
                    float pixelScale);
        [[nodiscard]] const juce::Image& image() const noexcept { return target; }

    private:
        struct Edge final
        {
            int bin;
            float fraction;
        };

        void updateEdges(const KeySnap::FftLayout& layout, int width);
        void updateColumns(const KeySnap::SpectrumFrame& frame, const SpectrumState& state, float lineHalfWidth);
        void blend(juce::Colour colour) noexcept;
        void blendFill(juce::Colour colour, const std::vector<float>& tops, float y) noexcept;
        void blendBand(juce::Colour colour, const std::vector<float>& bottoms, float y) noexcept;
        void blendLine(juce::Colour colour, const std::vector<float>& tops, const std::vector<float>& bottoms,
                       float y, float alpha) noexcept;
        void applyShade() noexcept;

        juce::Image target;
        KeySnap::FftLayout edgeLayout{};
        std::vector<Edge> edges;

        std::vector<float> decibels, gatedDecibels;
        std::vector<float> levels;
        std::vector<float> inputTop, gatedTop, bandBottom, outputTop, outputBottom, sidechainTop, sidechainBottom;
        std::array<std::vector<float>, static_cast<size_t>(KeySnap::numStages)> contourTop, contourBottom;
        std::vector<float> shade;
        std::vector<float> red, green, blue, coverage;  // one row
    };

    class SpectrumView final : public juce::Component, private juce::Timer
    {
    public:
        explicit SpectrumView(KeySnapAudioProcessor& p);
        ~SpectrumView() override;

        void setUiScale(const float newScale) noexcept { state.uiScale = newScale; }
        void select(KeySnap::Stage stage);
        std::function<void(KeySnap::Stage)> onSelect;

        static void drawAxes(juce::Graphics& g, juce::Rectangle<int> plot, float scale);

        void paint(juce::Graphics& g) override;
        void visibilityChanged() override { updateActive(); }
        void parentHierarchyChanged() override { updateActive(); }

        void mouseMove(const juce::MouseEvent& e) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent&) override { finishDrag(); }
        void mouseDoubleClick(const juce::MouseEvent& e) override;

    private:
        struct Base final
        {
            Base(juce::RangedAudioParameter& p, std::function<void(float)> changed) : parameter(p), attachment(p, std::move(changed)) {}
            [[nodiscard]] float value() const { return parameter.convertFrom0to1(parameter.getValue()); }

            juce::RangedAudioParameter& parameter;
            juce::ParameterAttachment attachment;
        };

        struct Drag final
        {
            enum class Kind { none, line, point };
            Kind kind = Kind::none;
            KeySnap::Stage stage = KeySnap::Stage::comp;
            int point = -1;
            float startPosition = 0.0f, startDb = 0.0f;
            bool moving = false;
        };

        void timerCallback() override;
        void onVBlank(double time);
        void updateActive();
        void stateChanged();
        void finishDrag();
        void refreshContours();
        void editContour(const KeySnap::Contour& contour);
        void removePoint(int point);
        void changedByUser();
        void paintHandles(juce::Graphics& g) const;
        [[nodiscard]] juce::Point<float> handleAt(int point) const;
        [[nodiscard]] int findPoint(juce::Point<float> position) const;     // -1 if none
        [[nodiscard]] std::optional<KeySnap::Stage> findLine(juce::Point<float> position) const;
        [[nodiscard]] float decibelsAt(float y) const;

        KeySnapAudioProcessor& processor;
        SpectrumState state;
        std::array<float, 2> rangeHz{SpectrumScale::minHz, SpectrumScale::maxHz};

        std::uint32_t contourVersion = processor.contourVersion();
        KeySnap::Contours contours = processor.getContours();
        KeySnap::Stage selected = KeySnap::Stage::comp;
        Drag drag;

        std::array<Base, static_cast<size_t>(KeySnap::numStages)> bases;   // KeySnap::Stage order
        juce::ParameterAttachment rangeLow, rangeHigh;

        SpectrumImage fallback;
        std::uint32_t frameNumber = 0;
        bool dirty = true;
        bool paintedByGpu = false;
        double lastRepaintTime = 0.0;

        juce::VBlankAttachment vblank;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumView)
    };
}
