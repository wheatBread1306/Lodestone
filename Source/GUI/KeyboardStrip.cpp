#include "KeyboardStrip.h"
#include "Style.h"

#include <algorithm>
#include <array>
#include <utility>

namespace Gui
{
    namespace
    {
        constexpr std::array noteNames{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        constexpr unsigned blackKeys = 0b0101'0100'1010;
    }

    KeyboardStrip::KeyboardStrip(const KeySnapAudioProcessor& p) : processor(p), mask(p.targetMask())
    {
        setOpaque(true);
        setInterceptsMouseClicks(false, false);
        startTimerHz(30);
    }

    void KeyboardStrip::timerCallback()
    {
        const auto current = processor.targetMask();
        if (std::exchange(mask, current) != current)
            repaint();
    }

    void KeyboardStrip::paint(juce::Graphics& g)
    {
        g.fillAll(Colours::background);
        g.setFont(font(12.0f, scale));

        const int count = static_cast<int>(noteNames.size());
        const int gap = std::max(1, scaled(2.0f, scale));
        for (int i = 0; i < count; ++i)
        {
            const int left = (getWidth() + gap) * i / count;
            const int right = (getWidth() + gap) * (i + 1) / count - gap;
            const juce::Rectangle<int> key{left, 0, right - left, getHeight()};
            const bool lit = ((mask >> i) & 1) != 0;
            const bool black = ((blackKeys >> i) & 1u) != 0;

            g.setColour(lit ? Colours::accent : black ? Colours::blackKey : Colours::whiteKey);
            g.fillRect(key);
            g.setColour(lit ? Colours::onAccent : Colours::textDim);
            g.drawText(noteNames[static_cast<size_t>(i)], key, juce::Justification::centred, false);
        }
    }
}
