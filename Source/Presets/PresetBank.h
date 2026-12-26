#pragma once

#include "../DSP/Contour.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <optional>
#include <vector>

class LodestoneAudioProcessor;

/**
 * One XML file per preset under Presets/Factory (read-only), Presets/User or any other folder.
 * Excludes Key / MIDI, Root and Scale. Not for the audio thread.
 */
class PresetBank final
{
public:
    static constexpr auto extension = ".lodestone";

    explicit PresetBank(LodestoneAudioProcessor& p);

    // <application data>/WheatBreadPlugins/Lodestone/Presets, or LODESTONE_PRESETS if set
    [[nodiscard]] juce::File getFolder() const { return folder; }
    [[nodiscard]] juce::File userFolder() const { return folder.getChildFile("User"); }
    [[nodiscard]] bool isReadOnly(const juce::File& file) const { return file.isAChildOf(factoryFolder()); }
    // Creates Factory, User and the factory presets if missing
    void setFolder(const juce::File& newFolder);
    [[nodiscard]] bool isFactoryWritten() const { return factoryWritten; }
    // All but Factory. Does nothing if 'to' exists.
    static void copyOwnPresets(const juce::File& from, const juce::File& to);

    // Sorted by name, Factory and User first
    [[nodiscard]] juce::Array<juce::File> subfoldersOf(const juce::File& directory) const;
    // Init is always first
    [[nodiscard]] juce::Array<juce::File> presetsIn(const juce::File& directory) const;
    // Menu order
    [[nodiscard]] std::vector<juce::File> allPresets() const;

    // false = nothing changed
    bool load(const juce::File& file);
    bool save(const juce::File& file);
    void loadInit();
    // Wraps around and skips unreadable files
    void step(int direction);

    [[nodiscard]] juce::File getCurrent() const;
    [[nodiscard]] bool canOverwriteCurrent() const;     // false = Save has to ask for a file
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

    [[nodiscard]] juce::File factoryFolder() const { return folder.getChildFile("Factory"); }
    [[nodiscard]] juce::File initFile() const { return factoryFolder().getChildFile(juce::String("Init") + extension); }
    void collect(const juce::File& directory, std::vector<juce::File>& out, int depth) const;
    [[nodiscard]] Sound currentSound() const;
    [[nodiscard]] Sound initSound() const;
    void apply(const Sound& sound);
    void setCurrent(const juce::File& file, std::optional<Sound> sound, bool canOverwrite = true);

    LodestoneAudioProcessor& processor;
    std::vector<juce::RangedAudioParameter*> parameters;    // stored in presets
    juce::File folder;
    bool factoryWritten = false;

    // State can be restored off the message thread
    juce::CriticalSection lock;
    juce::File current;
    bool overwritable = true;
    std::optional<Sound> reference;     // sound at the last load or save, if known
};
