#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "../Util/ApproxMath.h"
#include "../Util/FiniteCheck.h"

#include <algorithm>
#include <memory>

// IDs are saved: do not change
namespace Parameters
{
    inline constexpr auto QUALITY_ID = "quality";
    inline constexpr auto MODE_ID = "mode";
    inline constexpr auto ROOT_ID = "root";
    inline constexpr auto SCALE_ID = "scale";
    inline constexpr auto RANGE_LOW_ID = "rangeLow";
    inline constexpr auto RANGE_HIGH_ID = "rangeHigh";
    inline constexpr auto AMOUNT_ID = "amount";
    inline constexpr auto GATE_ON_ID = "gateOn";
    inline constexpr auto GATE_THRESHOLD_ID = "gateThreshold";
    inline constexpr auto GATE_DELTA_ID = "gateDelta";
    inline constexpr auto COMP_ON_ID = "compOn";
    inline constexpr auto COMP_SIDECHAIN_ID = "compSidechain";
    inline constexpr auto COMP_THRESHOLD_ID = "compThreshold";
    inline constexpr auto COMP_RATIO_ID = "compRatio";
    inline constexpr auto COMP_ATTACK_ID = "compAttack";
    inline constexpr auto COMP_RELEASE_ID = "compRelease";
    inline constexpr auto COMP_MAKEUP_ID = "compMakeup";
    inline constexpr auto COMP_DELTA_ID = "compDelta";
    inline constexpr auto SAT_ON_ID = "satOn";
    inline constexpr auto SAT_DRIVE_ID = "satDrive";
    inline constexpr auto SAT_SHAPE_ID = "satShape";
    inline constexpr auto SAT_LEVEL_ID = "satLevel";
    inline constexpr auto SAT_DELTA_ID = "satDelta";
    inline constexpr auto MIX_ID = "mix";
    inline constexpr auto OUTPUT_ID = "output";

    // 0.1 steps, one decimal
    inline constexpr float valueStep = 0.1f;

    [[nodiscard]] inline float roundToStep(const float v) { return ApproxMath::floor(v * 10.0f + 0.5f) / 10.0f; }

    // Logarithmic. Custom conversions because JUCE's skew uses std::pow / std::log.
    [[nodiscard]] inline juce::NormalisableRange<float> logRange(const float low, const float high)
    {
        return {
            low, high,
            [](const float start, const float end, const float proportion)
            {
                const float v = start * ApproxMath::precise_exp2(proportion * ApproxMath::precise_log2(end / start));
                return std::clamp(v, start, end);
            },
            [](const float start, const float end, const float value)
            {
                const float v = std::clamp(value, start, end);
                return std::clamp(ApproxMath::precise_log2(v / start) / ApproxMath::precise_log2(end / start),
                                  0.0f, 1.0f);
            },
            [](const float start, const float end, const float value) { return std::clamp(roundToStep(value), start, end); }
        };
    }

    // JUCE's interval leaves rounding errors at values such as 0 dB
    [[nodiscard]] inline juce::NormalisableRange<float> linearRange(const float low, const float high)
    {
        return {
            low, high,
            [](const float start, const float end, const float proportion) { return start + (end - start) * proportion; },
            [](const float start, const float end, const float value) { return std::clamp((value - start) / (end - start), 0.0f, 1.0f); },
            [](const float start, const float end, const float value) { return std::clamp(roundToStep(value), start, end); }
        };
    }

    // shown as -inf at or below
    inline constexpr float minusInfinityDb = -120.0f;
    inline constexpr auto minusInfinityText = "-inf";

    // Always finite, 0 if unreadable.
    // JUCE's parser returns NaN / Inf for "nan" and "inf", which is unsafe under fast-math.
    [[nodiscard]] inline float parseFloat(const juce::String& text)
    {
        const auto number = text.trimStart().initialSectionContainingOnly("0123456789+-.eE");
        const float v = number.getFloatValue();
        return FiniteCheck::hasNonFinite(&v, 1) ? 0.0f : v;
    }

    struct FloatSpec final
    {
        const char* id;
        const char* name;
        juce::NormalisableRange<float> range;
        float defaultValue;
        const char* unit;
    };

    [[nodiscard]] inline std::unique_ptr<juce::AudioParameterFloat> makeFloat(const FloatSpec& spec)
    {
        const bool isDb = juce::StringRef(spec.unit) == juce::StringRef("dB");
        return std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{spec.id, 1}, spec.name, spec.range, spec.defaultValue,
            juce::AudioParameterFloatAttributes()
            .withLabel(spec.unit)
            .withStringFromValueFunction([isDb](const float v, int)
            {
                return isDb && v <= minusInfinityDb ? juce::String(minusInfinityText) : juce::String(v, 1);
            })
            .withValueFromStringFunction([isDb](const juce::String& text)
            {
                return isDb && text.containsIgnoreCase(minusInfinityText) ? minusInfinityDb : parseFloat(text);
            }));
    }

    [[nodiscard]] inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
    {
        using Choice = juce::AudioParameterChoice;
        using Bool = juce::AudioParameterBool;
        const auto pid = [](const char* id) { return juce::ParameterID{id, 1}; };

        juce::AudioProcessorValueTreeState::ParameterLayout layout;

        // Saved by index: append only. Matches Lodestone::TargetMode and Lodestone::Scale.
        layout.add(std::make_unique<Choice>(pid(MODE_ID), "Mode", juce::StringArray{"Key", "MIDI"}, 0));
        layout.add(std::make_unique<Choice>(
            pid(ROOT_ID), "Root",
            juce::StringArray{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}, 0));
        layout.add(std::make_unique<Choice>(
            pid(SCALE_ID), "Scale",
            juce::StringArray{
                "Major", "Minor", "Harmonic Minor", "Major Pentatonic", "Minor Pentatonic", "Chromatic"
            }, 0));

        layout.add(makeFloat({RANGE_LOW_ID, "Low", logRange(20.0f, 20000.0f), 20.0f, "Hz"}));
        layout.add(makeFloat({RANGE_HIGH_ID, "High", logRange(20.0f, 20000.0f), 20000.0f, "Hz"}));
        layout.add(makeFloat({AMOUNT_ID, "Amount", linearRange(0.0f, 100.0f), 100.0f, "%"}));
        layout.add(std::make_unique<Bool>(pid(GATE_ON_ID), "Gate", false));
        layout.add(makeFloat({GATE_THRESHOLD_ID, "Gate Threshold", linearRange(-120.0f, 0.0f), -120.0f, "dB"}));
        layout.add(std::make_unique<Bool>(pid(GATE_DELTA_ID), "Gate Delta", false));

        layout.add(std::make_unique<Bool>(pid(COMP_ON_ID), "Comp", false));
        layout.add(std::make_unique<Bool>(pid(COMP_SIDECHAIN_ID), "Comp Sidechain", false));
        layout.add(makeFloat({COMP_THRESHOLD_ID, "Comp Threshold", linearRange(-80.0f, 0.0f), 0.0f, "dB"}));
        layout.add(makeFloat({COMP_RATIO_ID, "Comp Ratio", logRange(1.0f, 20.0f), 4.0f, ":1"}));
        layout.add(makeFloat({COMP_ATTACK_ID, "Comp Attack", logRange(1.0f, 200.0f), 20.0f, "ms"}));
        layout.add(makeFloat({COMP_RELEASE_ID, "Comp Release", logRange(10.0f, 1000.0f), 150.0f, "ms"}));
        layout.add(makeFloat({COMP_MAKEUP_ID, "Comp Makeup", linearRange(0.0f, 24.0f), 0.0f, "dB"}));
        layout.add(std::make_unique<Bool>(pid(COMP_DELTA_ID), "Comp Delta", false));

        layout.add(std::make_unique<Bool>(pid(SAT_ON_ID), "Saturator", false));
        layout.add(makeFloat({SAT_DRIVE_ID, "Drive", linearRange(0.0f, 48.0f), 0.0f, "dB"}));
        // Lodestone::SaturatorShape order
        layout.add(std::make_unique<Choice>(pid(SAT_SHAPE_ID), "Shape",
                                            juce::StringArray{"Soft", "Tanh", "Hard", "Linear", "Sine"}, 0));
        layout.add(makeFloat({SAT_LEVEL_ID, "Level", linearRange(-48.0f, 0.0f), 0.0f, "dB"}));
        layout.add(std::make_unique<Bool>(pid(SAT_DELTA_ID), "Saturator Delta", false));

        layout.add(makeFloat({MIX_ID, "Mix", linearRange(0.0f, 100.0f), 100.0f, "%"}));
        layout.add(makeFloat({OUTPUT_ID, "Output", linearRange(-24.0f, 12.0f), 0.0f, "dB"}));

        // Lodestone::Quality order. Changes the latency, so no automation.
        layout.add(std::make_unique<Choice>(pid(QUALITY_ID), "Quality", juce::StringArray{"HQ", "Live"}, 0,
                                            juce::AudioParameterChoiceAttributes().withAutomatable(false)));
        return layout;
    }
}
