#pragma once

#include "../Presets/PresetBank.h"
#include "Widgets.h"

#include <functional>
#include <memory>
#include <vector>

namespace Gui
{
    class PresetBar final : public Widget, private juce::Timer
    {
    public:
        explicit PresetBar(PresetBank& b);
        void paint(juce::Graphics& g) override;
        void mouseEnter(const juce::MouseEvent&) override { refresh(); }
        void mouseMove(const juce::MouseEvent& e) override { setHovered(partAt(e.x)); }
        void mouseExit(const juce::MouseEvent&) override { setHovered(Part::none); }
        void mouseDown(const juce::MouseEvent& e) override;

        std::function<void()> onLoad;

    private:
        enum class Part { none, previous, name, next };

        void timerCallback() override { refreshText(); }
        void refreshText();
        void refresh();         // also rescans the folder
        [[nodiscard]] Part partAt(int x) const;
        void setHovered(Part part);
        void showPresetMenu();
        void loaded() { if (onLoad) onLoad(); }
        void save();
        void saveAs();
        void write(const juce::File& file);

        PresetBank& bank;
        juce::String text;
        bool canStep = false;
        Part hovered = Part::none;
        std::unique_ptr<juce::FileChooser> chooser;
    };
}
