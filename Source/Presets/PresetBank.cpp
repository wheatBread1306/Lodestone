#include "PresetBank.h"
#include "../Parameters/ContourText.h"
#include "../Parameters/PluginParameters.h"
#include "../PluginProcessor.h"
#include "../Util/FiniteCheck.h"
#include "../Util/PlainXml.h"

#include <FactoryPresets.h>

#include <algorithm>
#include <utility>

namespace
{
    constexpr auto rootTag = "LodestonePreset";
    constexpr auto presetProperty = "preset", modifiedProperty = "presetModified";
    constexpr int maxDepth = 8;     // stops on cyclic links

    [[nodiscard]] juce::File defaultFolder()
    {
        auto data = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        data = data.getChildFile("Application Support");
       #endif
        return data.getChildFile("WheatBreadPlugins").getChildFile("Lodestone").getChildFile("Presets");
    }

    // Up to 1.0.1. Windows can block writing here.
    [[nodiscard]] juce::File oldFolder()
    {
        return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Lodestone").getChildFile("Presets");
    }
}

PresetBank::PresetBank(LodestoneAudioProcessor& p)
    : processor(p)
{
    for (auto* const parameter : p.getParameters())
        if (auto* const ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            if (const auto& id = ranged->paramID;
                id != Parameters::MODE_ID && id != Parameters::ROOT_ID && id != Parameters::SCALE_ID
                && id != Parameters::QUALITY_ID)
                parameters.push_back(ranged);

    const auto path = juce::SystemStats::getEnvironmentVariable("LODESTONE_PRESETS", {});
    if (path.isEmpty())
        copyOwnPresets(oldFolder(), defaultFolder());
    setFolder(path.isNotEmpty() ? juce::File(path) : defaultFolder());
    setCurrent(initFile(), initSound());
}

void PresetBank::copyOwnPresets(const juce::File& from, const juce::File& to)
{
    if (to.exists() || !from.isDirectory())
        return;
    for (const auto& item : from.findChildFiles(juce::File::findFilesAndDirectories, false))
    {
        const auto target = to.getChildFile(item.getFileName());
        if (item.isDirectory() && item.getFileName() != "Factory")
            item.copyDirectoryTo(target);
        else if (item.hasFileExtension(extension) && to.createDirectory().wasOk())
            item.copyFileTo(target);
    }
}

void PresetBank::setFolder(const juce::File& newFolder)
{
    folder = newFolder;
    factoryWritten = false;
    // Failure is reported when saving
    userFolder().createDirectory();
    if (!factoryFolder().createDirectory().wasOk())
        return;
    const auto init = initFile();
    bool written = init.exists() || juce::XmlElement(rootTag).writeTo(init);      // empty = all defaults
    for (int i = 0; i < FactoryPresets::namedResourceListSize; ++i)
    {
        const auto* const name = FactoryPresets::namedResourceList[i];
        const auto file = factoryFolder().getChildFile(FactoryPresets::getNamedResourceOriginalFilename(name));
        int size = 0;
        if (const auto* const data = FactoryPresets::getNamedResource(name, size); !file.exists())
            written = file.replaceWithData(data, static_cast<size_t>(size)) && written;
    }
    factoryWritten = written;
}

juce::Array<juce::File> PresetBank::subfoldersOf(const juce::File& directory) const
{
    auto folders = directory.findChildFiles(juce::File::findDirectories | juce::File::ignoreHiddenFiles, false);
    const auto rank = [this](const juce::File& f) { return f == factoryFolder() ? 0 : f == userFolder() ? 1 : 2; };
    std::ranges::sort(folders, [&](const juce::File& a, const juce::File& b)
    {
        const int first = rank(a), second = rank(b);
        return first != second ? first < second : a.getFileName().compareNatural(b.getFileName()) < 0;
    });
    return folders;
}

juce::Array<juce::File> PresetBank::presetsIn(const juce::File& directory) const
{
    auto files = directory.findChildFiles(juce::File::findFiles | juce::File::ignoreHiddenFiles, false,
                                          juce::String("*") + extension);
    const auto init = initFile();
    std::ranges::sort(files, [&](const juce::File& a, const juce::File& b)
    {
        const bool first = a == init, second = b == init;
        // Without the extension, or "Comp Sidechain" comes before "Comp"
        return first != second ? first : a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension()) < 0;
    });
    return files;
}

void PresetBank::collect(const juce::File& directory, std::vector<juce::File>& out, const int depth) const
{
    if (depth < maxDepth)
        for (const auto& sub : subfoldersOf(directory))
            collect(sub, out, depth + 1);
    for (const auto& file : presetsIn(directory))
        out.push_back(file);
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

void PresetBank::setCurrent(const juce::File& file, std::optional<Sound> sound, const bool canOverwrite)
{
    const juce::ScopedLock scope(lock);
    current = file;
    reference = std::move(sound);
    overwritable = canOverwrite;
}

bool PresetBank::load(const juce::File& file)
{
    const auto xml = PlainXml::parse(file, rootTag);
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
    if (isReadOnly(file))
        return false;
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
    setCurrent(initFile(), sound);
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

bool PresetBank::canOverwriteCurrent() const
{
    const juce::ScopedLock scope(lock);
    return overwritable && !isReadOnly(current);
}

juce::String PresetBank::getName() const
{
    return getCurrent().getFileNameWithoutExtension();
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
    const auto path = file.isAChildOf(folder) ? file.getRelativePathFrom(folder).replaceCharacter('\\', '/') : file.getFullPathName();
    state.setProperty(presetProperty, path, nullptr);
    state.setProperty(modifiedProperty, isModified(), nullptr);
}

void PresetBank::restoredFrom(const juce::XmlElement& state)
{
    const auto path = state.getStringAttribute(presetProperty);
    const auto file = path.isEmpty() ? initFile() : folder.getChildFile(path);
    if (file == initFile())
        setCurrent(file, initSound());
    else
    {
        // The path is only text from the session: it must not choose what Save overwrites
        const bool inside = file.isAChildOf(folder) && file.hasFileExtension(extension)
                            && !juce::StringArray::fromTokens(path, "/\\", {}).contains("..");
        setCurrent(file, state.getBoolAttribute(modifiedProperty) ? std::nullopt : std::optional(currentSound()), inside);
    }
}
