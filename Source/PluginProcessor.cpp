#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Util/FiniteCheck.h"

#include <algorithm>

namespace
{
    // Lodestone::Stage order
    constexpr std::array<const char*, static_cast<size_t>(Lodestone::numStages)> contourProperties{
        "gateContour", "compContour", "satContour"
    };

    // "position:dB;position:dB;..."
    [[nodiscard]] juce::String toText(const Lodestone::Contour& contour)
    {
        juce::StringArray items;
        for (int i = 0; i < contour.count; ++i)
        {
            const auto& p = contour.points[static_cast<size_t>(i)];
            items.add(juce::String(p.position, 6) + ":" + juce::String(p.decibels, 3));
        }
        return items.joinIntoString(";");
    }

    // Clamps bad values. Flat if there are fewer than two points.
    [[nodiscard]] Lodestone::Contour fromText(const juce::String& text, const Lodestone::Stage stage)
    {
        using Lodestone::Contour;
        const auto read = [](const juce::String& s, const float low, const float high)
        {
            return std::clamp(Parameters::parseFloat(s), low, high);
        };
        const auto items = juce::StringArray::fromTokens(text, ";", {});
        if (items.size() < 2)
            return {};

        Contour contour;
        contour.count = std::min(items.size(), Contour::maxPoints);
        const float limit = Lodestone::contourLimit(stage);
        float previous = 0.0f;
        for (int i = 0; i < contour.count; ++i)
        {
            const float position = i == contour.count - 1
                                       ? 1.0f
                                       : read(items[i].upToFirstOccurrenceOf(":", false, false), previous, 1.0f);
            previous = i == 0 ? 0.0f : std::max(position, previous);
            contour.points[static_cast<size_t>(i)] = {
                previous, read(items[i].fromFirstOccurrenceOf(":", false, false), -limit, limit)
            };
        }
        return contour;
    }
}

LodestoneAudioProcessor::RawParameters::RawParameters(const juce::AudioProcessorValueTreeState& s)
    : mode(*s.getRawParameterValue(Parameters::MODE_ID)),
      root(*s.getRawParameterValue(Parameters::ROOT_ID)),
      scale(*s.getRawParameterValue(Parameters::SCALE_ID)),
      rangeLow(*s.getRawParameterValue(Parameters::RANGE_LOW_ID)),
      rangeHigh(*s.getRawParameterValue(Parameters::RANGE_HIGH_ID)),
      amount(*s.getRawParameterValue(Parameters::AMOUNT_ID)),
      gateOn(*s.getRawParameterValue(Parameters::GATE_ON_ID)),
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
      satShape(*s.getRawParameterValue(Parameters::SAT_SHAPE_ID)),
      satLevel(*s.getRawParameterValue(Parameters::SAT_LEVEL_ID)),
      delta(*s.getRawParameterValue(Parameters::DELTA_ID)),
      mix(*s.getRawParameterValue(Parameters::MIX_ID)),
      output(*s.getRawParameterValue(Parameters::OUTPUT_ID))
{
}

LodestoneAudioProcessor::LodestoneAudioProcessor()
    : AudioProcessor(BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
}

bool LodestoneAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mono = juce::AudioChannelSet::mono();
    const auto stereo = juce::AudioChannelSet::stereo();

    const auto main = layouts.getMainOutputChannelSet();
    if ((main != mono && main != stereo) || layouts.getMainInputChannelSet() != main)
        return false;

    const auto sidechain = layouts.getChannelSet(true, 1);
    return sidechain.isDisabled() || sidechain == mono || sidechain == stereo;
}

double LodestoneAudioProcessor::getTailLengthSeconds() const
{
    const double rate = getSampleRate();
    return rate > 0.0 ? Lodestone::FftLayout::forSampleRate(rate).latency() / rate : 0.0;
}

void LodestoneAudioProcessor::prepareToPlay(const double sampleRate, int)
{
    engine.setSettings(readSettings());
    engine.prepare(sampleRate, getMainBusNumInputChannels());
    setLatencySamples(engine.fftLayout().latency());
}

void LodestoneAudioProcessor::reset()
{
    engine.reset();
}

Lodestone::LodestoneEngine::Settings LodestoneAudioProcessor::readSettings() const noexcept
{
    const auto value = [](const std::atomic<float>& p) { return p.load(std::memory_order_relaxed); };
    const auto index = [value](const std::atomic<float>& p) { return static_cast<int>(value(p)); };
    const auto isOn = [value](const std::atomic<float>& p) { return value(p) > 0.5f; };

    // Ignore Delta for a stage that is off
    auto delta = static_cast<Lodestone::Delta>(index(raw.delta));
    if ((delta == Lodestone::Delta::gate && !isOn(raw.gateOn)) || (delta == Lodestone::Delta::comp && !isOn(raw.compOn))
        || (delta == Lodestone::Delta::sat && !isOn(raw.satOn)))
        delta = Lodestone::Delta::off;

    return {
        .mode = static_cast<Lodestone::TargetMode>(index(raw.mode)),
        .keyMask = Lodestone::NoteTarget::scaleMask(index(raw.root), static_cast<Lodestone::Scale>(index(raw.scale))),
        .amount = value(raw.amount) * 0.01f,
        .lowHz = value(raw.rangeLow),
        .highHz = value(raw.rangeHigh),
        .gateDb = isOn(raw.gateOn) ? value(raw.gateThreshold) : Lodestone::SpectralGate::offDecibels,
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
        .satShape = static_cast<Lodestone::SaturatorShape>(index(raw.satShape)),
        .satLevelDb = value(raw.satLevel),
        .delta = delta,
        .mix = value(raw.mix) * 0.01f,
        .outputDb = value(raw.output)
    };
}

void LodestoneAudioProcessor::handleMidi(const juce::MidiMessage& message) noexcept
{
    if (message.isNoteOn())
        engine.notes().noteOn(message.getNoteNumber());
    else if (message.isNoteOff())
        engine.notes().noteOff(message.getNoteNumber());
    else if (message.isAllNotesOff() || message.isAllSoundOff())
        engine.notes().allNotesOff();
}

void LodestoneAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    engine.setSettings(readSettings());
    process(buffer, midi);
}

// Latency-matched dry signal. Rings and notes keep running so switching stays in sync.
void LodestoneAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto settings = readSettings();
    settings.delta = Lodestone::Delta::off;
    settings.mix = 0.0f;
    settings.outputDb = 0.0f;
    engine.setSettings(settings);
    process(buffer, midi);
}

Lodestone::NoteMask LodestoneAudioProcessor::targetMask() const noexcept
{
    const auto settings = readSettings();
    return settings.mode == Lodestone::TargetMode::key ? settings.keyMask : engine.heldMask();
}

void LodestoneAudioProcessor::process(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) noexcept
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

juce::AudioProcessorEditor* LodestoneAudioProcessor::createEditor()
{
    return new LodestoneAudioProcessorEditor(*this);
}

void LodestoneAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    const auto current = getContours();
    for (size_t i = 0; i < current.size(); ++i)
        state.setProperty(contourProperties[i], toText(current[i]), nullptr);
    if (const auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void LodestoneAudioProcessor::setStateInformation(const void* data, const int sizeInBytes)
{
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType()))
        return;
    apvts.replaceState(juce::ValueTree::fromXml(*xml));

    const juce::ScopedLock lock(contourLock);
    for (size_t i = 0; i < contours.size(); ++i)
        contours[i] = fromText(xml->getStringAttribute(contourProperties[i]), static_cast<Lodestone::Stage>(i));
    publishContours();
}

Lodestone::Contours LodestoneAudioProcessor::getContours() const
{
    const juce::ScopedLock lock(contourLock);
    return contours;
}

std::uint32_t LodestoneAudioProcessor::setContour(const Lodestone::Stage stage, const Lodestone::Contour& contour)
{
    const juce::ScopedLock lock(contourLock);
    contours[static_cast<size_t>(stage)] = contour;
    return publishContours();
}

// Requires contourLock
std::uint32_t LodestoneAudioProcessor::publishContours()
{
    engine.setContours(contours);
    return version.fetch_add(1, std::memory_order_acq_rel) + 1;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LodestoneAudioProcessor();
}
