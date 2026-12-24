#pragma once

#include "Widgets.h"

#include <array>

namespace Gui
{
    class ControlPanel final : public juce::Component
    {
    public:
        explicit ControlPanel(juce::AudioProcessorValueTreeState& state);

        void setUiScale(float newScale) noexcept;
        void paint(juce::Graphics& g) override;
        void resized() override;

    private:
        struct Heading final
        {
            const char* text;
            juce::Colour colour;
            juce::Rectangle<int> area{};
        };

        ValueBar low, high, amount, gateThreshold, compThreshold, compRatio, compMakeup, compAttack, compRelease,
                 drive, mix, output;
        Toggle compOn, compSidechain, satOn;

        std::array<Heading, 6> headings{{
            {"RANGE", Colours::text}, {"SNAP", Colours::text}, {"GATE", Colours::gateLine},
            {"COMP", Colours::compLine}, {"SAT", Colours::text}, {"OUT", Colours::text}
        }};
        float scale = 1.0f;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlPanel)
    };
}
