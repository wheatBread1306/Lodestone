#include "TonePage.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace Gui
{
    using Lodestone::Stage;

    namespace
    {
        // Gate, Comp, Sat; base size, relative to the page
        constexpr std::array<std::array<float, 2>, 3> columnEdges{{{28.0f, 222.0f}, {238.0f, 598.0f}, {616.0f, 896.0f}}};
        constexpr std::array names{"Gate", "Comp", "Sat"};
        constexpr float columnTop = 326.0f;

        [[nodiscard]] juce::Rectangle<float> column(const size_t i)
        {
            return {columnEdges[i][0], columnTop, columnEdges[i][1] - columnEdges[i][0], 508.0f - columnTop};
        }

        [[nodiscard]] juce::RangedAudioParameter& get(LodestoneAudioProcessor& p, const char* id) { return *p.apvts.getParameter(id); }
    }

    RangeBar::RangeBar(juce::RangedAudioParameter& low, juce::RangedAudioParameter& high)
        : parameters{&low, &high},
          attachments{juce::ParameterAttachment(low, [this](const float v) { positions[0] = parameters[0]->convertTo0to1(v); repaint(); }),
                      juce::ParameterAttachment(high, [this](const float v) { positions[1] = parameters[1]->convertTo0to1(v); repaint(); })}
    {
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        for (auto& a : attachments)
            a.sendInitialUpdate();
    }

    void RangeBar::paint(juce::Graphics& g)
    {
        g.fillAll(background);
        const float barY = 4.0f * scale, barHeight = 4.0f * scale;
        const auto [low, high] = std::minmax({positions[0], positions[1]});
        g.setColour(Colours::track);
        g.fillRect(xOf(0.0f), barY, xOf(1.0f) - xOf(0.0f), barHeight);
        g.setColour(Colours::textDim);
        g.fillRect(xOf(low), barY, xOf(high) - xOf(low), barHeight);

        const auto text = juce::Rectangle<float>(0.0f, 16.0f * scale, 0.0f, 16.0f * scale);
        const float half = 28.0f * scale;
        std::array<float, 2> centres{};
        g.setFont(font(12.0f, scale, Weight::medium));
        g.setColour(Colours::text);
        for (size_t i = 0; i < 2; ++i)
        {
            const float x = xOf(positions[i]);
            fillRounded(g, {x - 3.0f * scale, 0.0f, 6.0f * scale, 13.0f * scale}, 2.0f * scale);
            centres[i] = std::clamp(x, half, static_cast<float>(getWidth()) - half);
            const bool leftEdge = x < half, rightEdge = x > static_cast<float>(getWidth()) - half;
            const auto justification = leftEdge ? juce::Justification::centredLeft : rightEdge ? juce::Justification::centredRight : juce::Justification::centred;
            const auto area = leftEdge ? text.withX(xOf(0.0f)).withWidth(half * 2.0f) : rightEdge ? text.withX(xOf(1.0f) - half * 2.0f).withWidth(half * 2.0f)
                                                                                                 : text.withX(x - half).withWidth(half * 2.0f);
            g.drawText(frequencyText(parameters[i]->convertFrom0to1(positions[i])), area, justification, false);
        }

        struct Tick final
        {
            float hz;
            const char* name;
        };
        g.setFont(font(11.5f, scale));
        g.setColour(Colours::textDim);
        for (const auto& t : {Tick{50.0f, "50"}, Tick{100.0f, "100"}, Tick{200.0f, "200"}, Tick{500.0f, "500"}, Tick{1000.0f, "1k"},
                              Tick{2000.0f, "2k"}, Tick{5000.0f, "5k"}, Tick{10000.0f, "10k"}})
        {
            const float x = xOf(ToneScale::positionOf(t.hz));
            if (std::abs(x - centres[0]) > 44.0f * scale && std::abs(x - centres[1]) > 44.0f * scale)      // skip labels that collide with the handles
                g.drawText(t.name, text.withX(x - half).withWidth(half * 2.0f), juce::Justification::centred, false);
        }
    }

    size_t RangeBar::nearest(const float x) const
    {
        const float a = std::abs(x - xOf(positions[0])), b = std::abs(x - xOf(positions[1]));
        return a == b ? (x > xOf(positions[0]) ? 1 : 0) : a < b ? 0 : 1;
    }

    void RangeBar::mouseDown(const juce::MouseEvent& e)
    {
        finishDrag();
        if (!e.mods.isLeftButtonDown())
            return;
        const auto i = nearest(e.position.x);
        dragged = static_cast<int>(i);
        dragPosition = positions[i];
        lastX = e.position.x;
    }

    void RangeBar::mouseDrag(const juce::MouseEvent& e)
    {
        const float moved = e.position.x - std::exchange(lastX, e.position.x);
        if (dragged < 0 || moved == 0.0f)
            return;
        const auto i = static_cast<size_t>(dragged);
        if (!std::exchange(moving, true))
            attachments[i].beginGesture();
        dragPosition = std::clamp(dragPosition + moved * (e.mods.isShiftDown() ? 0.1f : 1.0f) / std::max(xOf(1.0f) - xOf(0.0f), 1.0f), 0.0f, 1.0f);
        attachments[i].setValueAsPartOfGesture(parameters[i]->convertFrom0to1(dragPosition));
    }

    void RangeBar::mouseDoubleClick(const juce::MouseEvent& e)
    {
        const auto i = nearest(e.position.x);
        attachments[i].setValueAsCompleteGesture(parameters[i]->convertFrom0to1(parameters[i]->getDefaultValue()));
    }

    void RangeBar::finishDrag()
    {
        if (std::exchange(moving, false))
            attachments[static_cast<size_t>(dragged)].endGesture();
        dragged = -1;
    }

    TonePage::TonePage(LodestoneAudioProcessor& p)
        : processor(p),
          graph(p),
          range(get(p, Parameters::RANGE_LOW_ID), get(p, Parameters::RANGE_HIGH_ID)),
          gateThreshold(get(p, Parameters::GATE_THRESHOLD_ID), "Threshold"),
          compThreshold(get(p, Parameters::COMP_THRESHOLD_ID), "Threshold"),
          compRatio(get(p, Parameters::COMP_RATIO_ID), "Ratio"),
          compAttack(get(p, Parameters::COMP_ATTACK_ID), "Attack"),
          compRelease(get(p, Parameters::COMP_RELEASE_ID), "Release"),
          compMakeup(get(p, Parameters::COMP_MAKEUP_ID), "Makeup"),
          satDrive(get(p, Parameters::SAT_DRIVE_ID), "Drive"),
          satLevel(get(p, Parameters::SAT_LEVEL_ID), "Level"),
          gateOn(get(p, Parameters::GATE_ON_ID), {}),
          compOn(get(p, Parameters::COMP_ON_ID), {}),
          compSidechain(get(p, Parameters::COMP_SIDECHAIN_ID), "Sidechain"),
          satOn(get(p, Parameters::SAT_ON_ID), {}),
          gateDelta(get(p, Parameters::DELTA_ID), "Delta", 1.0f),
          compDelta(get(p, Parameters::DELTA_ID), "Delta", 2.0f),
          satDelta(get(p, Parameters::DELTA_ID), "Delta", 3.0f),
          satShape(static_cast<juce::AudioParameterChoice&>(get(p, Parameters::SAT_SHAPE_ID)))
    {
        setOpaque(true);
        for (auto* c : std::initializer_list<juce::Component*>{&graph, &range, &gateThreshold, &compThreshold, &compRatio, &compAttack, &compRelease,
                                                               &compMakeup, &satDrive, &satLevel, &gateOn, &compOn, &compSidechain, &satOn, &satShape,
                                                               &gateDelta, &compDelta, &satDelta})
            addAndMakeVisible(*c);
        graph.onSelect = [this](const Stage stage) { selected(stage); };
        selected(current);
        openStage();
    }

    void TonePage::openStage()
    {
        const auto isOn = [this](const char* id) { return get(processor, id).getValue() >= 0.5f; };
        graph.select(processor.openedStage.value_or(isOn(Parameters::GATE_ON_ID)   ? Stage::gate
                                                    : isOn(Parameters::COMP_ON_ID) ? Stage::comp
                                                    : isOn(Parameters::SAT_ON_ID)  ? Stage::sat
                                                                                   : Stage::gate));
    }

    void TonePage::visibilityChanged()
    {
        if (isVisible())
            openStage();
    }

    void TonePage::selected(const Stage stage)
    {
        current = stage;
        const auto mark = [this](const Stage s, const std::initializer_list<StackedValue*> values, const std::initializer_list<Widget*> others)
        {
            const auto colour = s == current ? Colours::panel : Colours::background;
            for (auto* v : values)
            {
                v->setBackground(colour);
                v->setHighlighted(s == current);
            }
            for (auto* w : others)
                w->setBackground(colour);
        };
        mark(Stage::gate, {&gateThreshold}, {&gateOn, &gateDelta});
        mark(Stage::comp, {&compThreshold, &compRatio, &compAttack, &compRelease, &compMakeup}, {&compOn, &compSidechain, &compDelta});
        mark(Stage::sat, {&satDrive, &satLevel}, {&satOn, &satShape, &satDelta});
        repaint();
    }

    int TonePage::columnAt(const juce::Point<int> position) const
    {
        for (size_t i = 0; i < columnEdges.size(); ++i)
            if (scaled(column(i), scale).contains(position))
                return static_cast<int>(i);
        return -1;
    }

    void TonePage::mouseMove(const juce::MouseEvent& e)
    {
        setMouseCursor(columnAt(e.getPosition()) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void TonePage::mouseDown(const juce::MouseEvent& e)
    {
        if (const int i = columnAt(e.getPosition()); i >= 0 && e.mods.isLeftButtonDown())
        {
            processor.openedStage = static_cast<Stage>(i);
            graph.select(static_cast<Stage>(i));
        }
    }

    void TonePage::paint(juce::Graphics& g)
    {
        g.fillAll(Colours::background);
        g.setFont(font(11.5f, scale));
        g.setColour(Colours::textDim);
        const auto label = [&](const juce::String& text, const float height, const float x, const float width, const juce::Justification justification)
        {
            // Keep the bottom label clear of RangeBar
            const float y = std::min(static_cast<float>(graph.getY()) + height * static_cast<float>(graph.getHeight()), static_cast<float>(graph.getBottom()) - 7.0f * scale);
            g.drawText(text, juce::Rectangle<float>(x * scale, y - 8.0f * scale, width * scale, 16.0f * scale), justification, false);
        };
        const auto lane = ToneScale::laneOf(current);
        for (const int db : {0, -24, -48, -72, -96})
            label(juce::String(db), lane.heightOf(static_cast<float>(db)), 0.0f, 37.0f, juce::Justification::centredRight);
        // Contour scale
        g.setFont(font(10.0f, scale));
        g.setColour(Colours::text);
        for (const int db : {24, 0, -24})
            label((db > 0 ? "+" : "") + juce::String(db), lane.lineHeightOf(static_cast<float>(db)), 881.0f, 19.0f, juce::Justification::centredLeft);
        for (size_t i = 0; i < names.size(); ++i)
        {
            const bool chosen = i == static_cast<size_t>(current);
            const auto area = column(i);
            if (chosen)
            {
                g.setColour(Colours::panel);
                fillRounded(g, scaled(area.withHeight(area.getHeight() + 10.0f), scale).toFloat(), 6.0f * scale);
            }
            g.setFont(font(18.0f, scale, chosen ? Weight::semiBold : Weight::regular));
            g.setColour(chosen ? Colours::text : Colours::textDim);
            g.drawText(names[i], scaled({area.getX() + 16.0f, columnTop + 8.0f, 60.0f, 24.0f}, scale), juce::Justification::centredLeft, false);
        }
    }

    void TonePage::resized()
    {
        scale = static_cast<float>(getWidth()) / static_cast<float>(baseWidth);
        const auto place = [this](auto& c, const juce::Rectangle<float> r)
        {
            c.setUiScale(scale);
            c.setBounds(scaled(r, scale));
        };
        place(graph, graphArea);
        place(range, {44.0f - RangeBar::margin, 284.0f, 836.0f + 2.0f * RangeBar::margin, 34.0f});

        constexpr float first = 366.0f, second = 432.0f, height = 46.0f;
        place(gateThreshold, {44.0f, first, 160.0f, height});
        place(compThreshold, {254.0f, first, 156.0f, height});
        place(compMakeup, {426.0f, first, 156.0f, height});
        place(compRatio, {254.0f, second, 100.0f, height});
        place(compAttack, {368.0f, second, 100.0f, height});
        place(compRelease, {482.0f, second, 100.0f, height});
        place(satDrive, {632.0f, first, 116.0f, height});
        place(satLevel, {764.0f, first, 116.0f, height});
        place(satShape, {632.0f, second, 248.0f, 58.0f});
        place(gateOn, {94.0f, 336.0f, 30.0f, 20.0f});
        place(gateDelta, {128.0f, 336.0f, 76.0f, 20.0f});
        place(compDelta, {502.0f, 336.0f, 80.0f, 20.0f});
        place(satDelta, {800.0f, 336.0f, 80.0f, 20.0f});
        place(compOn, {312.0f, 336.0f, 30.0f, 20.0f});
        place(compSidechain, {362.0f, 336.0f, 120.0f, 20.0f});
        place(satOn, {670.0f, 336.0f, 30.0f, 20.0f});
    }
}
