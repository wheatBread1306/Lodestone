#pragma once

#include "../PluginProcessor.h"
#include "FrameClock.h"
#include "ToneLevels.h"
#include "ToneState.h"

#include <functional>
#include <vector>

namespace Gui
{
    // CPU version of tone.wgsl, written straight into image pixels
    class ToneImage final
    {
    public:
        void render(const ToneState& state, int width, int height, float pixelScale);
        [[nodiscard]] const juce::Image& image() const noexcept { return target; }

    private:
        void connect(const std::vector<float>& centre, float half, std::vector<float>& top, std::vector<float>& bottom);
        void updateColumns(const ToneState& state, float pixelScale);
        void blend(juce::Colour colour) noexcept;
        void blendBetween(juce::Colour colour, const std::vector<float>& top, const std::vector<float>& bottom, float y) noexcept;

        juce::Image target;
        // per column: y in pixels, and brightness
        std::vector<float> inputTop, shapeTop, differenceTop, differenceBottom, bandBottom, bandInner, outlineTop, outlineBottom, lineY, lineTop, lineBottom, above, below, shade;
        std::vector<float> red, green, blue, coverage;      // one row
    };

    /**
     * Levels and contour of the selected stage. The contour is an offset to Threshold (Drive for Sat).
     * Click the line to add a point, double-click elsewhere, right-click to remove.
     * Right- or double-click resets an end point to 0 dB.
     */
    class ToneView final : public juce::Component
    {
    public:
        explicit ToneView(LodestoneAudioProcessor& p);
        ~ToneView() override { finishDrag(); }

        void setUiScale(const float newScale) noexcept { state.uiScale = newScale; }
        void select(Lodestone::Stage stage);
        std::function<void(Lodestone::Stage)> onSelect;

        void paint(juce::Graphics& g) override;
        void mouseMove(const juce::MouseEvent& e) override;
        void mouseExit(const juce::MouseEvent&) override { setHovered(-1); }
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent&) override { finishDrag(); }
        void mouseDoubleClick(const juce::MouseEvent& e) override;

    private:
        void tick(float seconds);
        void refreshContours();
        void updateState();
        [[nodiscard]] const Lodestone::Contour& contour() const noexcept { return state.line; }
        void edit(const Lodestone::Contour& changed);
        int addPoint(float position, float decibels);       // index, or -1
        void removePoint(int point);                        // end points are reset instead
        void finishDrag();
        void setHovered(int point);
        [[nodiscard]] juce::Point<float> pointPosition(int point) const;
        [[nodiscard]] int findPoint(juce::Point<float> position) const;     // -1 if none
        [[nodiscard]] float distanceToLine(juce::Point<float> position) const;
        [[nodiscard]] float toPosition(float x) const { return std::clamp(x / static_cast<float>(std::max(getWidth(), 1)), 0.0f, 1.0f); }
        [[nodiscard]] float toDecibels(float y) const { return ToneScale::laneOf(state.stage).lineDecibelsAt(y / static_cast<float>(std::max(getHeight(), 1))); }

        LodestoneAudioProcessor& processor;
        const std::atomic<float> &rangeLow, &rangeHigh;
        Lodestone::Contours contours;
        Lodestone::Stage selected = Lodestone::Stage::comp;
        ToneState state;
        ToneLevels levels;
        std::uint32_t version;

        int dragged = -1, hovered = -1;
        bool changed = false;                       // during this drag
        Lodestone::Contour::Point dragStart{};
        juce::Point<float> mouseStart;

        ToneImage fallback;
        FrameClock clock;
    };
}
