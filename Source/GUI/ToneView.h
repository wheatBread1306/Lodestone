#pragma once

#include "../PluginProcessor.h"
#include "FrameClock.h"
#include "ToneLevels.h"
#include "ToneState.h"

#include <functional>
#include <optional>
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
        struct Line final
        {
            std::vector<float> top, bottom;
        };

        void updateColumns(const ToneState& state, float pixelScale);
        void blend(juce::Colour colour) noexcept;
        void blendLine(juce::Colour colour, const Line& line, float y) noexcept;

        juce::Image target;
        std::vector<float> shape, tintTop, tintBottom, shade, height;
        std::array<Line, static_cast<size_t>(KeySnap::numStages)> lines;
        std::vector<float> red, green, blue, coverage;      // one row
    };

    class ToneView final : public juce::Component
    {
    public:
        explicit ToneView(KeySnapAudioProcessor& p);
        ~ToneView() override { finishDrag(); }

        void setUiScale(const float newScale) noexcept { state.uiScale = newScale; }
        void select(KeySnap::Stage stage);
        std::function<void(KeySnap::Stage)> onSelect;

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
        void updateShape();
        [[nodiscard]] const KeySnap::Contour& contour() const noexcept { return state.contours[static_cast<size_t>(state.selected)]; }
        void edit(const KeySnap::Contour& changed);
        int addPoint(float position, float decibels);       // index, or -1
        void removePoint(int point);
        void finishDrag();
        void setHovered(int point);
        [[nodiscard]] juce::Point<float> pointPosition(int point) const;
        [[nodiscard]] int findPoint(juce::Point<float> position) const;     // -1 if none
        [[nodiscard]] float distanceToLine(KeySnap::Stage stage, juce::Point<float> position) const;
        [[nodiscard]] std::optional<KeySnap::Stage> findOtherLine(juce::Point<float> position) const;
        [[nodiscard]] float toPosition(float x) const { return std::clamp(x / static_cast<float>(std::max(getWidth(), 1)), 0.0f, 1.0f); }
        [[nodiscard]] float toDecibels(float y) const { return ToneScale::decibelsAt(y / static_cast<float>(std::max(getHeight(), 1))); }

        KeySnapAudioProcessor& processor;
        const std::atomic<float> &gateThreshold, &compThreshold, &satDrive, &rangeLow, &rangeHigh;
        ToneState state;
        ToneLevels levels;
        std::uint32_t version;

        int dragged = -1, hovered = -1;
        bool changed = false;                       // during this drag
        KeySnap::Contour::Point dragStart{};
        juce::Point<float> mouseStart;

        ToneImage fallback;
        bool dirty = true;
        FrameClock clock;
    };
}
