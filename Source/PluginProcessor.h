#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/LodestoneEngine.h"
#include "Parameters/PluginParameters.h"
#include "Presets/PresetBank.h"

#include <optional>

class LodestoneAudioProcessor final : public juce::AudioProcessor,
                                      private juce::AudioProcessorValueTreeState::Listener
{
public:
    LodestoneAudioProcessor();
    ~LodestoneAudioProcessor() override;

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

    [[nodiscard]] Lodestone::SpectrumFeed& spectrumFeed() noexcept { return engine.feed(); }
    [[nodiscard]] Lodestone::NoteMask targetMask() const noexcept;

    // Saved with the state. Not for the audio thread.
    [[nodiscard]] Lodestone::Contours getContours() const;
    std::uint32_t setContour(Lodestone::Stage stage, const Lodestone::Contour& contour);    // returns the new version
    void setContours(const Lodestone::Contours& newContours);
    [[nodiscard]] std::uint32_t contourVersion() const noexcept { return version.load(std::memory_order_acquire); }

    [[nodiscard]] PresetBank& presets() noexcept { return presetBank; }

    std::optional<Lodestone::Stage> openedStage;       // chosen by the user on the Tone page. Not saved; message thread only.

    juce::AudioProcessorValueTreeState apvts{*this, nullptr, "Lodestone", Parameters::createParameterLayout()};

protected:
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

private:
    struct RawParameters final
    {
        explicit RawParameters(const juce::AudioProcessorValueTreeState& state);

        const std::atomic<float> &quality, &mode, &root, &scale, &rangeLow, &rangeHigh, &amount, &gateOn, &gateThreshold, &gateDelta,
                                 &compOn, &compSidechain, &compThreshold, &compRatio, &compAttack, &compRelease,
                                 &compMakeup, &compDelta, &satOn, &satDrive, &satShape, &satLevel, &satDelta, &mix, &output;
    };

    [[nodiscard]] Lodestone::LodestoneEngine::Settings readSettings() const noexcept;
    void process(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) noexcept;
    void handleMidi(const juce::MidiMessage& message) noexcept;
    std::uint32_t publishContours();
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    [[nodiscard]] Lodestone::FftLayout currentLayout() const noexcept;     // of getSampleRate() and Quality

    RawParameters raw{apvts};
    Lodestone::LodestoneEngine engine;

    // State can be restored off the message thread. The audio thread never takes this lock.
    juce::CriticalSection contourLock;
    Lodestone::Contours contours{};
    std::atomic<std::uint32_t> version{0};

    PresetBank presetBank{*this};               // uses apvts and contours: keep last

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LodestoneAudioProcessor)
};
