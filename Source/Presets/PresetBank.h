#pragma once

#include "../DSP/Contour.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <optional>
#include <vector>

class LodestoneAudioProcessor;

class PresetBank final
{
public:
    static constexpr auto extension = ".lodestone";

    explicit PresetBank(LodestoneAudioProcessor& p);

    [[nodiscard]] juce::File getFolder() const { return folder; }
    void setFolder(const juce::File& newFolder) { folder = newFolder; }

    [[nodiscard]] static juce::Array<juce::File> subfoldersOf(const juce::File& directory);
    [[nodiscard]] static juce::Array<juce::File> presetsIn(const juce::File& directory);
    // Menu order
    [[nodiscard]] std::vector<juce::File> allPresets() const;

    // false = nothing changed
    bool load(const juce::File& file);
    bool save(const juce::File& file);
    void loadInit();
    // Wraps around and skips unreadable files
    void step(int direction);

    [[nodiscard]] juce::File getCurrent() const;
    [[nodiscard]] juce::String getName() const;
    [[nodiscard]] bool isModified() const;

    // Preset name only; the processor saves the sound
    void writeTo(juce::ValueTree& state) const;
    void restoredFrom(const juce::XmlElement& state);   // call after restoring the sound

private:
    struct Sound final
    {
        std::vector<float> values;      // normalized, in parameters order
        Lodestone::Contours contours{};
        bool operator==(const Sound&) const = default;
    };

    [[nodiscard]] Sound currentSound() const;
    [[nodiscard]] Sound initSound() const;
    void apply(const Sound& sound);
    void setCurrent(const juce::File& file, std::optional<Sound> sound);

    LodestoneAudioProcessor& processor;
    std::vector<juce::RangedAudioParameter*> parameters;    // stored in presets
    juce::File folder;

    // State can be restored off the message thread
    juce::CriticalSection lock;
    juce::File current;
    std::optional<Sound> reference;     // sound at the last load or save, if known
};
