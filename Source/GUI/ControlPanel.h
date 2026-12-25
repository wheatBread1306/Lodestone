#pragma once

#include "../DSP/Contour.h"
#include "Widgets.h"

#include <array>
#include <functional>
#include <optional>

namespace Gui
{
    class ControlPanel final : public juce::Component
    {
    public:
        explicit ControlPanel(juce::AudioProcessorValueTreeState& state);

        void setUiScale(float newScale) noexcept;
        void setSelected(KeySnap::Stage stage);
        std::function<void(KeySnap::Stage)> onSelect;

        void paint(juce::Graphics& g) override;
        void resized() override;
        void mouseMove(const juce::MouseEvent& e) override;
        void mouseDown(const juce::MouseEvent& e) override;

    private:
        struct Heading final
        {
            const char* text;
            juce::Colour colour;
            std::optional<KeySnap::Stage> stage{};
            juce::Rectangle<int> area{};
        };

        [[nodiscard]] std::optional<KeySnap::Stage> stageAt(juce::Point<int> position) const;

        ValueBar low, high, amount, gateThreshold, compThreshold, compRatio, compMakeup, compAttack, compRelease,
                 drive, level, mix, output;
        Toggle compOn, compSidechain, satOn;
        MenuChoice shape;

        std::array<Heading, 6> headings{{
            {"RANGE", Colours::text}, {"SNAP", Colours::text}, {"GATE", Colours::gateLine, KeySnap::Stage::gate},
            {"COMP", Colours::compLine, KeySnap::Stage::comp}, {"SAT", Colours::satLine, KeySnap::Stage::sat},
            {"OUT", Colours::text}
        }};
        KeySnap::Stage selected = KeySnap::Stage::comp;
        float scale = 1.0f;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlPanel)
    };
}
