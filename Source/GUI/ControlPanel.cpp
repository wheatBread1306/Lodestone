#include "ControlPanel.h"
#include "../Parameters/PluginParameters.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

namespace Gui
{
    namespace
    {
        [[nodiscard]] juce::RangedAudioParameter& get(juce::AudioProcessorValueTreeState& state, const char* id)
        {
            return *state.getParameter(id);
        }
    }

    ControlPanel::ControlPanel(juce::AudioProcessorValueTreeState& s)
        : low(get(s, Parameters::RANGE_LOW_ID), "Low"),
          high(get(s, Parameters::RANGE_HIGH_ID), "High"),
          amount(get(s, Parameters::AMOUNT_ID), "Amount"),
          gateThreshold(get(s, Parameters::GATE_THRESHOLD_ID), "Threshold"),
          compThreshold(get(s, Parameters::COMP_THRESHOLD_ID), "Threshold"),
          compRatio(get(s, Parameters::COMP_RATIO_ID), "Ratio"),
          compMakeup(get(s, Parameters::COMP_MAKEUP_ID), "Makeup"),
          compAttack(get(s, Parameters::COMP_ATTACK_ID), "Attack"),
          compRelease(get(s, Parameters::COMP_RELEASE_ID), "Release"),
          drive(get(s, Parameters::SAT_DRIVE_ID), "Drive"),
          level(get(s, Parameters::SAT_LEVEL_ID), "Level"),
          mix(get(s, Parameters::MIX_ID), "Mix"),
          output(get(s, Parameters::OUTPUT_ID), "Output"),
          compOn(get(s, Parameters::COMP_ON_ID), "On"),
          compSidechain(get(s, Parameters::COMP_SIDECHAIN_ID), "Sidechain"),
          satOn(get(s, Parameters::SAT_ON_ID), "On"),
          shape(*static_cast<juce::AudioParameterChoice*>(s.getParameter(Parameters::SAT_SHAPE_ID)))
    {
        setOpaque(true);
        for (auto* c : std::initializer_list<juce::Component*>{
                 &low, &high, &amount, &gateThreshold, &compThreshold, &compRatio, &compMakeup, &compAttack,
                 &compRelease, &drive, &level, &mix, &output, &compOn, &compSidechain, &satOn, &shape
             })
            addAndMakeVisible(*c);
    }

    void ControlPanel::setUiScale(const float newScale) noexcept
    {
        scale = newScale;
        for (auto* w : std::initializer_list<Widget*>{
                 &low, &high, &amount, &gateThreshold, &compThreshold, &compRatio, &compMakeup, &compAttack,
                 &compRelease, &drive, &level, &mix, &output, &compOn, &compSidechain, &satOn, &shape
             })
            w->setUiScale(newScale);
    }

    void ControlPanel::paint(juce::Graphics& g)
    {
        g.fillAll(Colours::background);
        g.setFont(font(13.0f, scale, true));
        for (const auto& h : headings)
        {
            g.setColour(h.colour);
            g.drawText(h.text, h.area, juce::Justification::centredLeft, false);
            if (h.stage == selected)
                g.fillRect(h.area.getX(), h.area.getBottom() - scaled(4.0f, scale), scaled(34.0f, scale),
                           std::max(1, scaled(1.5f, scale)));
        }
    }

    void ControlPanel::setSelected(const KeySnap::Stage stage)
    {
        if (std::exchange(selected, stage) != stage)
            repaint();
    }

    std::optional<KeySnap::Stage> ControlPanel::stageAt(const juce::Point<int> position) const
    {
        for (const auto& h : headings)
            if (h.area.contains(position))
                return h.stage;
        return {};
    }

    void ControlPanel::mouseMove(const juce::MouseEvent& e)
    {
        setMouseCursor(stageAt(e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void ControlPanel::mouseDown(const juce::MouseEvent& e)
    {
        const auto stage = stageAt(e.getPosition());
        if (stage && e.mods.isLeftButtonDown() && onSelect)
            onSelect(*stage);
    }

    void ControlPanel::resized()
    {
        const auto px = [this](const float v) { return scaled(v, scale); };
        const int groupGap = px(18.0f), cellGap = px(6.0f), headingHeight = px(22.0f), cellHeight = px(37.0f);
        const int rowStep = cellHeight + px(8.0f);

        const int cellWidth = (getWidth() - 5 * groupGap - 3 * cellGap) / 9;
        const std::array<int, 6> columns{1, 1, 1, 3, 2, 1};
        std::array<int, 6> x{};
        int left = 0;
        for (size_t i = 0; i < columns.size(); ++i)
        {
            x[i] = left;
            const int width = columns[i] * cellWidth + (columns[i] - 1) * cellGap;
            headings[i].area = {x[i], 0, width, headingHeight};
            left += width + groupGap;
        }

        const auto place = [&](juce::Component& c, const size_t group, const int column, const int row)
        {
            c.setBounds(x[group] + column * (cellWidth + cellGap), headingHeight + row * rowStep, cellWidth, cellHeight);
        };
        place(low, 0, 0, 0);
        place(high, 0, 0, 1);
        place(amount, 1, 0, 0);
        place(gateThreshold, 2, 0, 0);
        place(compThreshold, 3, 0, 0);
        place(compRatio, 3, 1, 0);
        place(compMakeup, 3, 2, 0);
        place(compAttack, 3, 0, 1);
        place(compRelease, 3, 1, 1);
        place(drive, 4, 0, 0);
        place(level, 4, 1, 0);
        place(mix, 5, 0, 0);
        place(output, 5, 0, 1);

        const int barTop = px(15.0f);
        shape.setBounds(x[4], headingHeight + rowStep + barTop, 2 * cellWidth + cellGap, cellHeight - barTop);

        compOn.setBounds(x[3] + px(52.0f), 0, px(40.0f), headingHeight);
        compSidechain.setBounds(compOn.getRight() + px(12.0f), 0, px(80.0f), headingHeight);
        satOn.setBounds(x[4] + px(40.0f), 0, px(40.0f), headingHeight);
    }
}
