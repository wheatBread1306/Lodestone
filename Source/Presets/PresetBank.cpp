#include "PresetBank.h"
#include "../Parameters/ContourText.h"
#include "../Parameters/PluginParameters.h"
#include "../PluginProcessor.h"
#include "../Util/FiniteCheck.h"

#include <algorithm>
#include <utility>

namespace
{
    constexpr auto rootTag = "LodestonePreset";
    constexpr auto presetProperty = "preset", modifiedProperty = "presetModified";
    constexpr int maxDepth = 8;     // stops on cyclic links

    [[nodiscard]] juce::Array<juce::File> sorted(juce::Array<juce::File> files)
    {
        std::ranges::sort(files, [](const juce::File& a, const juce::File& b)
        {
            return a.getFileName().compareNatural(b.getFileName()) < 0;
        });
        return files;
    }

    void collect(const juce::File& directory, std::vector<juce::File>& out, const int depth)
    {
        if (depth < maxDepth)
            for (const auto& sub : PresetBank::subfoldersOf(directory))
                collect(sub, out, depth + 1);
        for (const auto& file : PresetBank::presetsIn(directory))
            out.push_back(file);
    }
}

PresetBank::PresetBank(LodestoneAudioProcessor& p)
    : processor(p),
      folder(juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Lodestone").getChildFile("Presets"))
{
    for (auto* const parameter : p.getParameters())
        if (auto* const ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            if (const auto& id = ranged->paramID;
                id != Parameters::MODE_ID && id != Parameters::ROOT_ID && id != Parameters::SCALE_ID)
                parameters.push_back(ranged);
    reference = initSound();
}

juce::Array<juce::File> PresetBank::subfoldersOf(const juce::File& directory)
{
    return sorted(directory.findChildFiles(juce::File::findDirectories | juce::File::ignoreHiddenFiles, false));
}

juce::Array<juce::File> PresetBank::presetsIn(const juce::File& directory)
{
    return sorted(directory.findChildFiles(juce::File::findFiles | juce::File::ignoreHiddenFiles, false,
                                           juce::String("*") + extension));
}

std::vector<juce::File> PresetBank::allPresets() const
{
    std::vector<juce::File> files;
    collect(folder, files, 0);
    return files;
}

PresetBank::Sound PresetBank::currentSound() const
{
    Sound sound{.values = {}, .contours = processor.getContours()};
    for (const auto* const parameter : parameters)
        sound.values.push_back(parameter->getValue());
    return sound;
}

PresetBank::Sound PresetBank::initSound() const
{
    Sound sound;
    for (const auto* const parameter : parameters)
        sound.values.push_back(parameter->getDefaultValue());
    return sound;
}

void PresetBank::apply(const Sound& sound)
{
    for (size_t i = 0; i < parameters.size(); ++i)
        if (parameters[i]->getValue() != sound.values[i])
            parameters[i]->setValueNotifyingHost(sound.values[i]);
    processor.setContours(sound.contours);
    // Contours are not parameters: tell the host
    processor.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
}

void PresetBank::setCurrent(const juce::File& file, std::optional<Sound> sound)
{
    const juce::ScopedLock scope(lock);
    current = file;
    reference = std::move(sound);
}

bool PresetBank::load(const juce::File& file)
{
    const auto xml = juce::parseXMLIfTagMatches(file, rootTag);
    if (xml == nullptr)
        return false;

    // Missing items get defaults
    auto sound = initSound();
    for (size_t i = 0; i < parameters.size(); ++i)
    {
        const auto* const item = xml->getChildByAttribute("id", parameters[i]->paramID);
        if (item == nullptr)
            continue;
        const float value = Parameters::parseFloat(item->getStringAttribute("value"));
        if (FiniteCheck::hasNonFinite(&value, 1))
            return false;
        const auto& range = parameters[i]->getNormalisableRange();
        sound.values[i] = parameters[i]->convertTo0to1(std::clamp(value, range.start, range.end));
    }
    for (size_t i = 0; i < sound.contours.size(); ++i)
        sound.contours[i] = ContourText::parse(xml->getStringAttribute(ContourText::properties[i]), static_cast<Lodestone::Stage>(i));

    apply(sound);
    setCurrent(file, currentSound());
    return true;
}

bool PresetBank::save(const juce::File& file)
{
    const auto sound = currentSound();
    juce::XmlElement xml(rootTag);
    xml.setAttribute("version", 1);
    for (size_t i = 0; i < sound.contours.size(); ++i)
        xml.setAttribute(ContourText::properties[i], ContourText::print(sound.contours[i]));
    for (const auto* const parameter : parameters)
    {
        auto* const item = xml.createNewChildElement("PARAM");
        item->setAttribute("id", parameter->paramID);
        item->setAttribute("value", juce::String(parameter->convertFrom0to1(parameter->getValue())));
    }
    if (!file.getParentDirectory().createDirectory().wasOk() || !xml.writeTo(file))
        return false;
    setCurrent(file, sound);
    return true;
}

void PresetBank::loadInit()
{
    const auto sound = initSound();
    apply(sound);
    setCurrent({}, sound);
}

void PresetBank::step(const int direction)
{
    const auto files = allPresets();
    const int count = static_cast<int>(files.size());
    const auto found = std::ranges::find(files, getCurrent());
    int index = found != files.end() ? static_cast<int>(found - files.begin()) : direction > 0 ? -1 : count;
    for (int tries = 0; tries < count; ++tries)
    {
        index = (index + direction + count) % count;
        if (load(files[static_cast<size_t>(index)]))
            return;
    }
}

juce::File PresetBank::getCurrent() const
{
    const juce::ScopedLock scope(lock);
    return current;
}

juce::String PresetBank::getName() const
{
    const auto file = getCurrent();
    return file == juce::File{} ? juce::String("Init") : file.getFileNameWithoutExtension();
}

bool PresetBank::isModified() const
{
    const auto sound = currentSound();
    const juce::ScopedLock scope(lock);
    return !reference.has_value() || *reference != sound;
}

void PresetBank::writeTo(juce::ValueTree& state) const
{
    const auto file = getCurrent();
    // Relative, so sessions work on other machines
    const auto path = file == juce::File{} ? juce::String{}
                      : file.isAChildOf(folder) ? file.getRelativePathFrom(folder).replaceCharacter('\\', '/')
                                                : file.getFullPathName();
    state.setProperty(presetProperty, path, nullptr);
    state.setProperty(modifiedProperty, isModified(), nullptr);
}

void PresetBank::restoredFrom(const juce::XmlElement& state)
{
    const auto path = state.getStringAttribute(presetProperty);
    if (path.isEmpty())
        setCurrent({}, initSound());
    else
        setCurrent(folder.getChildFile(path), state.getBoolAttribute(modifiedProperty) ? std::nullopt : std::optional(currentSound()));
}
