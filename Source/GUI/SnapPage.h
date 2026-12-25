#pragma once

#include "../PluginProcessor.h"
#include "FrameClock.h"
#include "PeakTracker.h"
#include "Widgets.h"

namespace Gui
{
    // 12 notes x octaves. Grey: input, accent: corrected.
    class LaneView final : public juce::Component
    {
    public:
        static constexpr int firstOctave = 0, numOctaves = 10;

        explicit LaneView(LodestoneAudioProcessor& p);
        void setUiScale(const float newScale) noexcept { scale = newScale; }
        void paint(juce::Graphics& g) override;

    private:
        void tick(float seconds);

        LodestoneAudioProcessor& processor;
        const std::atomic<float> &amount, &rangeLow, &rangeHigh;
        PeakTracker tracker;
        Lodestone::NoteMask mask = 0;
        float scale = 1.0f;
        bool wasEmpty = false;
        FrameClock clock;
    };

    // One octave aligned with LaneView. Sets Root; display only in MIDI mode.
    class PianoKeys final : public Widget, private juce::Timer
    {
    public:
        explicit PianoKeys(LodestoneAudioProcessor& p);
        void paint(juce::Graphics& g) override;
        void mouseMove(const juce::MouseEvent& e) override;
        void mouseDown(const juce::MouseEvent& e) override;

    private:
        void timerCallback() override;
        [[nodiscard]] juce::Rectangle<float> keyArea(int note) const;
        [[nodiscard]] int keyAt(juce::Point<float> position) const;     // -1 if none

        LodestoneAudioProcessor& processor;
        Lodestone::NoteMask mask = 0;
        int root = 0;
        bool midi = false;
        juce::ParameterAttachment rootAttachment, modeAttachment;
    };

    // "D Major", a menu per word. Shows the held notes in MIDI mode.
    class KeyTitle final : public Widget, private juce::Timer
    {
    public:
        explicit KeyTitle(LodestoneAudioProcessor& p);
        void paint(juce::Graphics& g) override;
        void mouseMove(const juce::MouseEvent& e) override;
        void mouseExit(const juce::MouseEvent&) override { setHovered(Part::none); }
        void mouseDown(const juce::MouseEvent& e) override;

    private:
        enum class Part { none, root, scale };

        void timerCallback() override;
        [[nodiscard]] juce::String titleText() const;
        [[nodiscard]] juce::Font titleFont() const;     // shrinks to fit
        [[nodiscard]] Part partAt(float x) const;
        void setHovered(Part part);

        LodestoneAudioProcessor& processor;
        juce::AudioParameterChoice &rootChoice, &scaleChoice;
        int root = 0, scaleIndex = 0;
        bool midi = false;
        Lodestone::NoteMask held = 0;
        Part hovered = Part::none;
        juce::ParameterAttachment rootAttachment, scaleAttachment, modeAttachment;
    };

    class SnapPage final : public juce::Component
    {
    public:
        explicit SnapPage(LodestoneAudioProcessor& p);
        void paint(juce::Graphics& g) override;
        void resized() override;

    private:
        KeyTitle title;
        SegmentedChoice mode, quality;
        LaneView lanes;
        PianoKeys keys;
        WideSlider amount;
        float scale = 1.0f;
    };
}
