#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Util/FiniteCheck.h"

#include <algorithm>

KeySnapAudioProcessor::RawParameters::RawParameters(const juce::AudioProcessorValueTreeState& s)
    : mode(*s.getRawParameterValue(Parameters::MODE_ID)),
      root(*s.getRawParameterValue(Parameters::ROOT_ID)),
      scale(*s.getRawParameterValue(Parameters::SCALE_ID)),
      rangeLow(*s.getRawParameterValue(Parameters::RANGE_LOW_ID)),
      rangeHigh(*s.getRawParameterValue(Parameters::RANGE_HIGH_ID)),
      amount(*s.getRawParameterValue(Parameters::AMOUNT_ID)),
      gateThreshold(*s.getRawParameterValue(Parameters::GATE_THRESHOLD_ID)),
      compOn(*s.getRawParameterValue(Parameters::COMP_ON_ID)),
      compSidechain(*s.getRawParameterValue(Parameters::COMP_SIDECHAIN_ID)),
      compThreshold(*s.getRawParameterValue(Parameters::COMP_THRESHOLD_ID)),
      compRatio(*s.getRawParameterValue(Parameters::COMP_RATIO_ID)),
      compAttack(*s.getRawParameterValue(Parameters::COMP_ATTACK_ID)),
      compRelease(*s.getRawParameterValue(Parameters::COMP_RELEASE_ID)),
      compMakeup(*s.getRawParameterValue(Parameters::COMP_MAKEUP_ID)),
      satOn(*s.getRawParameterValue(Parameters::SAT_ON_ID)),
      satDrive(*s.getRawParameterValue(Parameters::SAT_DRIVE_ID)),
      mix(*s.getRawParameterValue(Parameters::MIX_ID)),
      output(*s.getRawParameterValue(Parameters::OUTPUT_ID))
{
}

KeySnapAudioProcessor::KeySnapAudioProcessor()
    : AudioProcessor(BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
}

bool KeySnapAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mono = juce::AudioChannelSet::mono();
    const auto stereo = juce::AudioChannelSet::stereo();

    const auto main = layouts.getMainOutputChannelSet();
    if ((main != mono && main != stereo) || layouts.getMainInputChannelSet() != main)
        return false;

    const auto sidechain = layouts.getChannelSet(true, 1);
    return sidechain.isDisabled() || sidechain == mono || sidechain == stereo;
}

double KeySnapAudioProcessor::getTailLengthSeconds() const
{
    const double rate = getSampleRate();
    return rate > 0.0 ? KeySnap::FftLayout::forSampleRate(rate).latency() / rate : 0.0;
}

void KeySnapAudioProcessor::prepareToPlay(const double sampleRate, int)
{
    engine.setSettings(readSettings());
    engine.prepare(sampleRate, getMainBusNumInputChannels());
    setLatencySamples(engine.fftLayout().latency());
}

void KeySnapAudioProcessor::reset()
{
    engine.reset();
}

KeySnap::KeySnapEngine::Settings KeySnapAudioProcessor::readSettings() const noexcept
{
    const auto value = [](const std::atomic<float>& p) { return p.load(std::memory_order_relaxed); };
    const auto index = [value](const std::atomic<float>& p) { return static_cast<int>(value(p)); };
    const auto isOn = [value](const std::atomic<float>& p) { return value(p) > 0.5f; };

    return {
        .mode = static_cast<KeySnap::TargetMode>(index(raw.mode)),
        .keyMask = KeySnap::NoteTarget::scaleMask(index(raw.root), static_cast<KeySnap::Scale>(index(raw.scale))),
        .amount = value(raw.amount) * 0.01f,
        .lowHz = value(raw.rangeLow),
        .highHz = value(raw.rangeHigh),
        .gateDb = value(raw.gateThreshold),
        .compOn = isOn(raw.compOn),
        .compSidechain = isOn(raw.compSidechain),
        .comp = {
            .thresholdDb = value(raw.compThreshold),
            .ratio = value(raw.compRatio),
            .attackMs = value(raw.compAttack),
            .releaseMs = value(raw.compRelease),
            .makeupDb = value(raw.compMakeup)
        },
        .satOn = isOn(raw.satOn),
        .driveDb = value(raw.satDrive),
        .mix = value(raw.mix) * 0.01f,
        .outputDb = value(raw.output)
    };
}

void KeySnapAudioProcessor::handleMidi(const juce::MidiMessage& message) noexcept
{
    if (message.isNoteOn())
        engine.notes().noteOn(message.getNoteNumber());
    else if (message.isNoteOff())
        engine.notes().noteOff(message.getNoteNumber());
    else if (message.isAllNotesOff() || message.isAllSoundOff())
        engine.notes().allNotesOff();
}

void KeySnapAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    engine.setSettings(readSettings());
    process(buffer, midi);
}

// Latency-matched dry signal. Rings and notes keep running so switching stays in sync.
void KeySnapAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto settings = readSettings();
    settings.mix = 0.0f;
    settings.outputDb = 0.0f;
    engine.setSettings(settings);
    process(buffer, midi);
}

KeySnap::NoteMask KeySnapAudioProcessor::targetMask() const noexcept
{
    const auto settings = readSettings();
    return settings.mode == KeySnap::TargetMode::key ? settings.keyMask : engine.heldMask();
}

void KeySnapAudioProcessor::process(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    auto main = getBusBuffer(buffer, true, 0);
    const auto sidechain = getBusBuffer(buffer, true, 1);
    const int numMain = main.getNumChannels();
    if (numMain == 0)
        return;

    float* const left = main.getWritePointer(0);
    float* const right = numMain > 1 ? main.getWritePointer(1) : nullptr;
    const float* const scLeft = sidechain.getNumChannels() > 0 ? sidechain.getReadPointer(0) : nullptr;
    const float* const scRight = sidechain.getNumChannels() > 1 ? sidechain.getReadPointer(1) : scLeft;

    const auto processRange = [&](const int begin, const int end)
    {
        if (end <= begin)
            return;
        engine.process({
            .main = {left + begin, right != nullptr ? right + begin : nullptr},
            .sidechain = {scLeft != nullptr ? scLeft + begin : nullptr, scRight != nullptr ? scRight + begin : nullptr},
            .numSamples = end - begin
        });
    };

    // Split at note events
    int position = 0;
    for (const auto metadata : midi)
    {
        const int next = std::clamp(metadata.samplePosition, position, numSamples);
        processRange(position, next);
        position = next;
        if (metadata.numBytes <= 3)     // getMessage allocates for longer messages
            handleMidi(metadata.getMessage());
    }
    processRange(position, numSamples);
    midi.clear();

    // NaN / Inf: mute the block and clear signal state
    bool broken = FiniteCheck::hasNonFinite(left, numSamples);
    if (right != nullptr)
        broken = FiniteCheck::hasNonFinite(right, numSamples) || broken;
    if (broken) [[unlikely]]
    {
        main.clear();
        engine.flush();
    }
}

juce::AudioProcessorEditor* KeySnapAudioProcessor::createEditor()
{
    return new KeySnapAudioProcessorEditor(*this);
}

void KeySnapAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (const auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void KeySnapAudioProcessor::setStateInformation(const void* data, const int sizeInBytes)
{
    if (const auto xml = getXmlFromBinary(data, sizeInBytes); xml != nullptr && xml->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new KeySnapAudioProcessor();
}
