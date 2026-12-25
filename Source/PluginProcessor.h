#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/KeySnapEngine.h"
#include "Parameters/PluginParameters.h"

class KeySnapAudioProcessor final : public juce::AudioProcessor
{
public:
    KeySnapAudioProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    [[nodiscard]] KeySnap::SpectrumFeed& spectrumFeed() noexcept { return engine.feed(); }
    [[nodiscard]] KeySnap::NoteMask targetMask() const noexcept;

    // Saved with the state. Not for the audio thread.
    [[nodiscard]] KeySnap::Contours getContours() const;
    std::uint32_t setContour(KeySnap::Stage stage, const KeySnap::Contour& contour);    // returns the new version
    [[nodiscard]] std::uint32_t contourVersion() const noexcept { return version.load(std::memory_order_acquire); }

    juce::AudioProcessorValueTreeState apvts{*this, nullptr, "KeySnap", Parameters::createParameterLayout()};

protected:
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

private:
    struct RawParameters final
    {
        explicit RawParameters(const juce::AudioProcessorValueTreeState& state);

        const std::atomic<float> &mode, &root, &scale, &rangeLow, &rangeHigh, &amount, &gateOn, &gateThreshold,
                                 &compOn, &compSidechain, &compThreshold, &compRatio, &compAttack, &compRelease,
                                 &compMakeup, &satOn, &satDrive, &satShape, &satLevel, &delta, &mix, &output;
    };

    [[nodiscard]] KeySnap::KeySnapEngine::Settings readSettings() const noexcept;
    void process(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) noexcept;
    void handleMidi(const juce::MidiMessage& message) noexcept;
    std::uint32_t publishContours();

    RawParameters raw{apvts};
    KeySnap::KeySnapEngine engine;

    // State can be restored off the message thread. The audio thread never takes this lock.
    juce::CriticalSection contourLock;
    KeySnap::Contours contours{};
    std::atomic<std::uint32_t> version{0};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeySnapAudioProcessor)
};
