// C API for driving the processor from Python (ctypes)
#include "PluginEditor.h"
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
        std::unique_ptr<juce::AudioProcessorEditor> editor;     // never on the desktop
        juce::Component::SafePointer<juce::Component> clicked;
    };

    juce::AudioProcessorEditor& editorOf(Host& h)
    {
        if (h.editor == nullptr)
        {
            h.editor.reset(h.processor.createEditor());
            h.editor->setVisible(true);
        }
        return *h.editor;
    }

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

KEYSNAP_API void kp_text(Host* h, const char* id, const float value, char* dest, const int size)
{
    auto* p = h->processor.apvts.getParameter(id);
    p->getText(p->convertTo0to1(value), 0).copyToUTF8(dest, static_cast<size_t>(size));
}

KEYSNAP_API float kp_value(Host* h, const char* id, const char* text)
{
    auto* p = h->processor.apvts.getParameter(id);
    return p->convertFrom0to1(p->getValueForText(juce::String::fromUTF8(text)));
}

// points: (position, dB) pairs
KEYSNAP_API void kp_set_contour(Host* h, const int stage, const float* points, const int count)
{
    KeySnap::Contour contour;
    contour.count = count;
    for (int i = 0; i < count; ++i)
        contour.points[static_cast<size_t>(i)] = {points[2 * i], points[2 * i + 1]};
    h->processor.setContour(static_cast<KeySnap::Stage>(stage), contour);
}

KEYSNAP_API int kp_get_contour(const Host* h, const int stage, float* points)
{
    const auto contour = h->processor.getContours()[static_cast<size_t>(stage)];
    for (int i = 0; i < contour.count; ++i)
    {
        points[2 * i] = contour.points[static_cast<size_t>(i)].position;
        points[2 * i + 1] = contour.points[static_cast<size_t>(i)].decibels;
    }
    return contour.count;
}

// Replaces one contour string in the saved state; empty removes it
KEYSNAP_API void kp_load_contour_text(Host* h, const char* property, const char* text)
{
    juce::MemoryBlock state;
    h->processor.getStateInformation(state);
    const auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    if (*text != 0)
        xml->setAttribute(property, text);
    else
        xml->removeAttribute(property);
    juce::AudioProcessor::copyXmlToBinary(*xml, state);
    h->processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
}

// Press at (x, y), drag to (toX, toY), release. clicks = 2 double-clicks, 0 only hovers.
KEYSNAP_API void kp_mouse(Host* h, const float x, const float y, const float toX, const float toY, const int clicks,
                          const int rightButton)
{
    auto& editor = editorOf(*h);
    auto* target = editor.getComponentAt(juce::Point<float>(x, y));
    h->clicked = target;
    const auto down = target->getLocalPoint(&editor, juce::Point<float>(x, y));
    const auto to = target->getLocalPoint(&editor, juce::Point<float>(toX, toY));
    const juce::ModifierKeys buttons(rightButton != 0 ? juce::ModifierKeys::rightButtonModifier
                                                      : juce::ModifierKeys::leftButtonModifier);
    const bool moves = down != to;
    const auto event = [&](const juce::Point<float> position, const int click, const bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), position, buttons, 0.0f, 0.0f, 0.0f,
                                0.0f, 0.0f, target, target, now, down, now, click, dragged);
    };
    if (clicks == 0)
        target->mouseMove(event(down, 0, false));
    for (int click = 1; click <= clicks; ++click)
    {
        target->mouseDown(event(down, click, false));
        for (int step = 1; moves && step <= 4; ++step)
            target->mouseDrag(event(down + (to - down) * (static_cast<float>(step) * 0.25f), click, true));
        target->mouseUp(event(to, click, moves));
        if (click == 2)
            target->mouseDoubleClick(event(to, click, moves));
    }
}

// \r = Enter, \x1b = Esc
KEYSNAP_API void kp_type(Host* h, const char* text)
{
    for (; *text != 0; ++text)
        h->clicked->keyPressed(*text == '\r' ? juce::KeyPress(juce::KeyPress::returnKey) : *text == '\x1b' ? juce::KeyPress(juce::KeyPress::escapeKey)
                               : juce::KeyPress(*text, juce::ModifierKeys(), static_cast<juce::juce_wchar>(*text)));
}

// 1 if a menu was open
KEYSNAP_API int kp_close_menus() { return juce::PopupMenu::dismissAllActiveMenus() ? 1 : 0; }

KEYSNAP_API void kp_snapshot(Host* h, const char* path, const float scale)
{
    auto& editor = editorOf(*h);
    const juce::File file(juce::String::fromUTF8(path));
    file.deleteFile();
    juce::FileOutputStream stream(file);
    juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds(), true, scale), stream);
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
