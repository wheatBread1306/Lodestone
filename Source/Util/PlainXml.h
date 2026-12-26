#pragma once

#include <juce_core/juce_core.h>

// For presets and sessions, which may come from other people
struct PlainXml final
{
    PlainXml() = delete;

    // nullptr if refused. A DTD can open other files, also over the network. JUCE's parser is recursive: few tags, no deep nesting.
    [[nodiscard]] static std::unique_ptr<juce::XmlElement> parse(const juce::String& text, const juce::StringRef tag)
    {
        if (text.containsIgnoreCase("<!DOCTYPE") || text.containsIgnoreCase("<!ENTITY"))
            return nullptr;
        int tags = 0;
        for (auto p = text.getCharPointer(); !p.isEmpty();)
            if (p.getAndAdvance() == '<' && ++tags > maxTags)
                return nullptr;
        auto xml = juce::parseXML(text);
        return xml != nullptr && xml->hasTagName(tag) ? std::move(xml) : nullptr;
    }

    [[nodiscard]] static std::unique_ptr<juce::XmlElement> parse(const juce::File& file, const juce::StringRef tag)
    {
        juce::FileInputStream stream(file);
        juce::MemoryBlock data;
        if (!stream.openedOk() || stream.getTotalLength() > maxBytes)
            return nullptr;
        stream.readIntoMemoryBlock(data, maxBytes);
        return parse(data.toString(), tag);
    }

private:
    static constexpr int maxTags = 1000;
    static constexpr int maxBytes = 1 << 20;
};
