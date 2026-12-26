#pragma once

#include "ToneView.h"
#include "Widgets.h"

#include <array>

namespace Gui
{
    class RangeBar final : public Widget
    {
    public:
        static constexpr float margin = 14.0f;      // overhang on each side of the graph, base size

        RangeBar(juce::RangedAudioParameter& low, juce::RangedAudioParameter& high);
        ~RangeBar() override { finishDrag(); }
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent&) override { finishDrag(); }
        void mouseDoubleClick(const juce::MouseEvent& e) override;

    private:
        [[nodiscard]] float xOf(float position) const { return margin * scale + position * (static_cast<float>(getWidth()) - 2.0f * margin * scale); }
        [[nodiscard]] size_t nearest(float x) const;
        void finishDrag();

        std::array<juce::RangedAudioParameter*, 2> parameters;
        std::array<float, 2> positions{0.0f, 1.0f};     // The ranges are logarithmic, so 0..1 maps directly to x
        std::array<juce::ParameterAttachment, 2> attachments;
        int dragged = -1;
        bool moving = false;
        float dragPosition = 0.0f, lastX = 0.0f;
    };

    class TonePage final : public juce::Component
    {
    public:
        explicit TonePage(LodestoneAudioProcessor& p);
        void paint(juce::Graphics& g) override;
        void resized() override;
        void mouseMove(const juce::MouseEvent& e) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void visibilityChanged() override;
        // The stage the user last chose in this instance, else the first one that is on, else Gate
        void openStage();

    private:
        void selected(Lodestone::Stage stage);
        [[nodiscard]] int columnAt(juce::Point<int> position) const;    // -1 if none

        LodestoneAudioProcessor& processor;
        ToneView graph;
        RangeBar range;
        StackedValue gateThreshold, compThreshold, compRatio, compAttack, compRelease, compMakeup, satDrive, satLevel;
        Switch gateOn, compOn, compSidechain, satOn, gateDelta, compDelta, satDelta;
        ShapeChooser satShape;
        Lodestone::Stage current = Lodestone::Stage::comp;
        float scale = 1.0f;
    };
}
