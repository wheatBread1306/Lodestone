#pragma once

#include "../PluginProcessor.h"
#include "SpectrumScale.h"

#include <array>
#include <vector>

namespace Gui
{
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
                       float y) noexcept;
        void blendLevel(juce::Colour colour, float db, float alpha, float lineHalfWidth, float y) noexcept;
        void applyShade() noexcept;

        juce::Image target;
        KeySnap::FftLayout edgeLayout{};
        std::vector<Edge> edges;

        std::vector<float> decibels, gatedDecibels;
        std::vector<float> levels;
        std::vector<float> inputTop, gatedTop, bandBottom, outputTop, outputBottom, sidechainTop, sidechainBottom;
        std::vector<float> shade;
        std::vector<float> red, green, blue, coverage;  // one row
    };

    class SpectrumView final : public juce::Component, private juce::Timer
    {
    public:
        explicit SpectrumView(KeySnapAudioProcessor& p);
        ~SpectrumView() override;

        void setUiScale(const float newScale) noexcept { state.uiScale = newScale; }
        static void drawAxes(juce::Graphics& g, juce::Rectangle<int> plot, float scale);

        void paint(juce::Graphics& g) override;
        void visibilityChanged() override { updateActive(); }
        void parentHierarchyChanged() override { updateActive(); }

        void mouseMove(const juce::MouseEvent& e) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent&) override { finishDrag(); }

    private:
        struct Threshold final
        {
            juce::RangedAudioParameter& parameter;
            juce::ParameterAttachment attachment;
        };

        void timerCallback() override;
        void onVBlank(double time);
        void updateActive();
        void stateChanged();
        void finishDrag();
        [[nodiscard]] Threshold* thresholdAt(float y);
        [[nodiscard]] float yOf(const Threshold& t) const;

        KeySnapAudioProcessor& processor;
        SpectrumState state;
        std::array<float, 2> rangeHz{SpectrumScale::minHz, SpectrumScale::maxHz};

        Threshold gate, comp;
        juce::ParameterAttachment compOn, rangeLow, rangeHigh;

        Threshold* dragged = nullptr;
        bool dragging = false;
        float dragStartDb = 0.0f;

        SpectrumImage fallback;
        std::uint32_t frameNumber = 0;
        bool dirty = true;
        bool paintedByGpu = false;
        double lastRepaintTime = 0.0;

        juce::VBlankAttachment vblank;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumView)
    };
}
