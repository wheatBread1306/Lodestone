// C API for driving the processor from Python (ctypes)
#include "PluginProcessor.h"

#include <algorithm>
#include <memory>

#if defined(_WIN32)
#define KEYSNAP_API extern "C" __declspec(dllexport)
#else
#define KEYSNAP_API extern "C" __attribute__((visibility("default")))
#endif

namespace
{
    struct Host final
    {
        juce::ScopedJuceInitialiser_GUI juce;
        KeySnapAudioProcessor processor;
        juce::MidiBuffer midi;
    };

    juce::AudioChannelSet channelSet(const int channels)
    {
        return channels == 0 ? juce::AudioChannelSet::disabled()
                             : channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    }
}

// nullptr if the layout is rejected
KEYSNAP_API Host* kp_create(const double sampleRate, const int blockSize, const int mainChannels, const int sidechainChannels)
{
    auto host = std::make_unique<Host>();
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses = {channelSet(mainChannels), channelSet(sidechainChannels)};
    layout.outputBuses = {channelSet(mainChannels)};
    if (!host->processor.setBusesLayout(layout))
        return nullptr;
    host->processor.setRateAndBufferSizeDetails(sampleRate, blockSize);
    host->processor.prepareToPlay(sampleRate, blockSize);
    return host.release();
}

KEYSNAP_API void kp_destroy(Host* h) { delete h; }
KEYSNAP_API int kp_latency(const Host* h) { return h->processor.getLatencySamples(); }
KEYSNAP_API int kp_target_mask(const Host* h) { return h->processor.targetMask(); }

KEYSNAP_API void kp_set(Host* h, const char* id, const float value)
{
    auto* p = h->processor.apvts.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

KEYSNAP_API float kp_get(Host* h, const char* id)
{
    auto* p = h->processor.apvts.getParameter(id);
    return p->convertFrom0to1(p->getValue());
}

// For the next kp_process
KEYSNAP_API void kp_midi(Host* h, const juce::uint8* bytes, const int numBytes, const int position)
{
    h->midi.addEvent(bytes, numBytes, position);
}

// channels: main, then sidechain. Output goes to the main channels.
KEYSNAP_API void kp_process(Host* h, float** channels, const int numChannels, const int numSamples, const int bypassed)
{
    juce::AudioBuffer<float> buffer(channels, numChannels, numSamples);
    if (bypassed != 0)
        h->processor.processBlockBypassed(buffer, h->midi);
    else
        h->processor.processBlock(buffer, h->midi);
    h->midi.clear();
}

KEYSNAP_API void kp_copy_state(Host* from, Host* to)
{
    juce::MemoryBlock state;
    from->processor.getStateInformation(state);
    to->processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
}
