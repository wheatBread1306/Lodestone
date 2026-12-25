#include "ToneView.h"
#include "Gpu/GpuCanvas.h"
#include "Shapes.h"
#include "Style.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Gui
{
    using Lodestone::Contour;
    using Lodestone::Stage;

    namespace
    {
        void pack(const float* const __restrict r, const float* const __restrict g, const float* const __restrict b,
                  std::uint32_t* const __restrict dest, const size_t count) noexcept
        {
            const auto toByte = [](const float v) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(v * 255.0f + 0.5f)); };
            for (size_t x = 0; x < count; ++x)
                dest[x] = 0xff000000u | (toByte(r[x]) << 16) | (toByte(g[x]) << 8) | toByte(b[x]);
        }
    }

    void ToneImage::updateColumns(const ToneState& state, const float pixelScale)
    {
        const auto width = static_cast<size_t>(target.getWidth());
        const float fullHeight = static_cast<float>(target.getHeight());
        for (auto* v : {&inputTop, &shapeTop, &differenceTop, &differenceBottom, &bandBottom, &bandInner, &outlineTop, &outlineBottom, &lineY, &lineTop, &lineBottom, &above, &below, &shade, &red, &green, &blue, &coverage})
            v->resize(width);
        std::fill(above.begin(), above.end(), 0.0f);
        std::fill(below.begin(), below.end(), fullHeight);

        const float low = state.low * static_cast<float>(width), high = state.high * static_cast<float>(width);
        const float half = ToneScale::lineHalfWidth * pixelScale;
        const auto lane = ToneScale::laneOf(state.stage);
        for (size_t x = 0; x < width; ++x)
        {
            const float left = static_cast<float>(x), position = (left + 0.5f) / static_cast<float>(width);
            const float n = position * static_cast<float>(ToneState::numLevels - 1);
            const auto i = std::min(static_cast<size_t>(n), static_cast<size_t>(ToneState::numLevels - 2));
            const auto at = [&](const ToneState::Levels& v) { return (v[i] + (v[i + 1] - v[i]) * (n - static_cast<float>(i))) * fullHeight; };
            inputTop[x] = at(state.input);
            shapeTop[x] = at(state.shape);
            differenceTop[x] = std::min(inputTop[x], shapeTop[x]);
            differenceBottom[x] = std::max(inputTop[x], shapeTop[x]);
            bandBottom[x] = at(state.reduction);
            bandInner[x] = bandBottom[x] - ToneScale::bandEdge * pixelScale;
            lineY[x] = std::clamp(lane.lineHeightOf(state.line.at(position)) * fullHeight, half, fullHeight - half);
            const float inside = std::clamp(left + 1.0f - low, 0.0f, 1.0f) * std::clamp(high - left, 0.0f, 1.0f);
            shade[x] = ToneScale::outsideRangeGain + (1.0f - ToneScale::outsideRangeGain) * inside;
        }
        connect(lineY, half, lineTop, lineBottom);
        connect(inputTop, ToneScale::outlineHalfWidth * pixelScale, outlineTop, outlineBottom);
    }

    // Extend to the midpoint of the neighbouring columns
    void ToneImage::connect(const std::vector<float>& centre, const float half, std::vector<float>& top, std::vector<float>& bottom)
    {
        const size_t width = centre.size();
        for (size_t x = 0; x < width; ++x)
        {
            const float left = 0.5f * (centre[x] + centre[x > 0 ? x - 1 : x]), right = 0.5f * (centre[x] + centre[x + 1 < width ? x + 1 : x]);
            top[x] = std::min(centre[x], std::min(left, right)) - half;
            bottom[x] = std::max(centre[x], std::max(left, right)) + half;
        }
    }

    void ToneImage::blend(const juce::Colour colour) noexcept
    {
        float* const __restrict r = red.data();
        float* const __restrict g = green.data();
        float* const __restrict b = blue.data();
        const float* const __restrict a = coverage.data();
        const float cr = colour.getFloatRed(), cg = colour.getFloatGreen(), cb = colour.getFloatBlue();
        const size_t width = coverage.size();
        for (size_t x = 0; x < width; ++x)
        {
            r[x] += (cr - r[x]) * a[x];
            g[x] += (cg - g[x]) * a[x];
            b[x] += (cb - b[x]) * a[x];
        }
    }

    void ToneImage::blendBetween(const juce::Colour colour, const std::vector<float>& top, const std::vector<float>& bottom, const float y) noexcept
    {
        const float* const __restrict from = top.data();
        const float* const __restrict to = bottom.data();
        float* const __restrict a = coverage.data();
        const size_t width = coverage.size();
        for (size_t x = 0; x < width; ++x)
            a[x] = std::max(std::min(y + 1.0f, to[x]) - std::max(y, from[x]), 0.0f);
        blend(colour);
    }

    void ToneImage::render(const ToneState& state, const int width, const int fullHeight, const float pixelScale)
    {
        if (target.getWidth() != width || target.getHeight() != fullHeight)
            target = juce::Image(juce::Image::ARGB, width, fullHeight, false, juce::SoftwareImageType());
        updateColumns(state, pixelScale);

        const bool gate = state.stage == Stage::gate, satDelta = state.stage == Stage::sat && state.delta;
        const float zero = ToneScale::laneOf(state.stage).lineHeightOf(0.0f) * static_cast<float>(fullHeight), zeroHalf = std::max(0.5f, 0.5f * pixelScale);
        const juce::Image::BitmapData bitmap(target, juce::Image::BitmapData::writeOnly);
        const size_t count = coverage.size();
        for (int row = 0; row < fullHeight; ++row)
        {
            const float y = static_cast<float>(row);
            std::fill(red.begin(), red.end(), Colours::well.getFloatRed());
            std::fill(green.begin(), green.end(), Colours::well.getFloatGreen());
            std::fill(blue.begin(), blue.end(), Colours::well.getFloatBlue());

            if (gate)
                blendBetween(Colours::silhouetteGated, inputTop, below, y);
            blendBetween(gate ? Colours::accent : satDelta ? Colours::reduction : Colours::silhouette, shapeTop, below, y);
            if (state.stage == Stage::sat && !satDelta)
                blendBetween(Colours::reduction, differenceTop, differenceBottom, y);
            if (!gate)
                blendBetween(Colours::textDim, outlineTop, outlineBottom, y);
            blendBetween(Colours::accent, above, bandBottom, y);
            blendBetween(Colours::reduction, above, bandInner, y);
            std::fill(coverage.begin(), coverage.end(), std::max(std::min(y + 1.0f, zero + zeroHalf) - std::max(y, zero - zeroHalf), 0.0f));
            blend(Colours::zeroLine);
            {
                const float* const __restrict gain = shade.data();
                float* const __restrict r = red.data();
                float* const __restrict g = green.data();
                float* const __restrict b = blue.data();
                for (size_t x = 0; x < count; ++x)
                {
                    r[x] *= gain[x];
                    g[x] *= gain[x];
                    b[x] *= gain[x];
                }
            }
            blendBetween(Colours::text, lineTop, lineBottom, y);
            pack(red.data(), green.data(), blue.data(), reinterpret_cast<std::uint32_t*>(bitmap.getLinePointer(row)), count);
        }
    }

    ToneView::ToneView(LodestoneAudioProcessor& p)
        : processor(p),
          rangeLow(*p.apvts.getRawParameterValue(Parameters::RANGE_LOW_ID)),
          rangeHigh(*p.apvts.getRawParameterValue(Parameters::RANGE_HIGH_ID)),
          version(p.contourVersion()),
          clock(*this, [this](const float seconds) { tick(seconds); })
    {
        setOpaque(true);
        contours = p.getContours();
        updateState();
    }

    // Pick up changes made elsewhere, e.g. state restore
    void ToneView::refreshContours()
    {
        const auto latest = processor.contourVersion();
        if (std::exchange(version, latest) == latest)
            return;
        contours = processor.getContours();
        dragged = hovered = -1;
    }

    void ToneView::updateState()
    {
        const auto load = [](const std::atomic<float>& v) { return v.load(std::memory_order_relaxed); };
        const auto [low, high] = std::minmax({load(rangeLow), load(rangeHigh)});
        ToneState next;
        next.uiScale = state.uiScale;
        next.line = contours[static_cast<size_t>(selected)];
        next.low = ToneScale::positionOf(low);
        next.high = ToneScale::positionOf(high);
        const bool gate = selected == Stage::gate, comp = selected == Stage::comp;
        const auto lane = ToneScale::laneOf(selected);
        const auto& input = gate ? levels.input() : comp ? levels.compInput() : levels.compOutput();
        next.delta = levels.delta() != Lodestone::Delta::off && static_cast<int>(levels.delta()) == static_cast<int>(selected) + 1;
        const auto& shape = next.delta ? levels.deltaOutput() : gate ? levels.kept() : comp ? levels.compOutput() : levels.satOutput();
        next.stage = selected;
        for (size_t i = 0; i < next.input.size(); ++i)
        {
            next.input[i] = std::max(lane.heightOf(input[i]), lane.top);
            next.shape[i] = std::max(lane.heightOf(shape[i]), lane.top);
            next.reduction[i] = comp ? ToneScale::bandBottomOf(levels.reduction()[i]) : 0.0f;
        }
        if (next == state)
            return;
        state = next;
        repaint();
    }

    void ToneView::tick(const float seconds)
    {
        refreshContours();
        if (processor.spectrumFeed().pull())
            levels.observe(processor.spectrumFeed().readBuffer());
        levels.advance(seconds);
        updateState();
    }

    void ToneView::select(const Stage stage)
    {
        if (std::exchange(selected, stage) == stage)
            return;
        hovered = -1;
        updateState();
        if (onSelect)
            onSelect(stage);
    }

    void ToneView::edit(const Contour& newContour)
    {
        contours[static_cast<size_t>(selected)] = newContour;
        version = processor.setContour(selected, newContour);
        changed = true;
        updateState();
    }

    void ToneView::paint(juce::Graphics& g)
    {
        auto* const canvas = dynamic_cast<Gpu::Canvas*>(&g.getInternalContext());
        clock.paintedByGpu = canvas != nullptr;
        const float scale = state.uiScale;
        if (canvas != nullptr)
        {
            canvas->drawTone(getLocalBounds(), state);
        }
        else
        {
            // 1:1 with physical pixels
            const float pixelScale = g.getInternalContext().getPhysicalPixelScaleFactor();
            const int width = scaled(static_cast<float>(getWidth()), pixelScale), height = scaled(static_cast<float>(getHeight()), pixelScale);
            if (width <= 0 || height <= 0)
                return;
            fallback.render(state, width, height, scale * pixelScale);
            const juce::Graphics::ScopedSaveState saved(g);
            g.addTransform(juce::AffineTransform::scale(static_cast<float>(getWidth()) / static_cast<float>(width),
                                                        static_cast<float>(getHeight()) / static_cast<float>(height)));
            g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
            g.drawImageAt(fallback.image(), 0, 0);
        }

        const auto bounds = getLocalBounds().toFloat();
        const int active = dragged >= 0 ? dragged : hovered;
        for (int i = 0; i < contour().count; ++i)
        {
            const auto centre = pointPosition(i);
            if (i == active)
            {
                g.setColour(Colours::text.withAlpha(0.2f));
                fillCircle(g, centre, 14.0f * scale);
            }
            g.setColour(Colours::text);
            fillCircle(g, centre, 7.0f * scale);
            g.setColour(i == active ? Colours::accent : Colours::well);
            fillCircle(g, centre, 4.0f * scale);
        }
        if (active < 0 || active >= contour().count)
            return;

        // Flips sides when it would not fit
        const auto& p = contour().points[static_cast<size_t>(active)];
        const auto centre = pointPosition(active);
        juce::Rectangle<float> tip(134.0f * scale, 24.0f * scale);
        tip.setCentre(std::clamp(centre.x, tip.getWidth() * 0.5f + 4.0f * scale, bounds.getWidth() - tip.getWidth() * 0.5f - 4.0f * scale),
                      centre.y + (centre.y + 48.0f * scale > bounds.getHeight() ? -30.0f : 30.0f) * scale);
        g.setColour(Colours::text);
        fillRounded(g, tip, 3.0f * scale);
        g.setFont(font(13.0f, scale, Weight::medium));
        g.setColour(Colours::onLight);
        const auto inner = tip.reduced(9.0f * scale, 0.0f);
        g.drawText(frequencyText(ToneScale::hzAt(p.position)), inner, juce::Justification::centredLeft, false);
        g.drawText((p.decibels > 0.0f ? "+" : "") + juce::String(p.decibels, 1) + " dB", inner, juce::Justification::centredRight, false);
    }

    // Inset so the end handles are not cut
    juce::Point<float> ToneView::pointPosition(const int point) const
    {
        const auto& p = contour().points[static_cast<size_t>(point)];
        const float width = static_cast<float>(getWidth()), height = static_cast<float>(getHeight()), edge = 9.0f * state.uiScale;
        return {std::clamp(p.position * width, edge, std::max(width - edge, edge)),
                std::clamp(ToneScale::laneOf(state.stage).lineHeightOf(p.decibels) * height, edge, std::max(height - edge, edge))};
    }

    int ToneView::findPoint(const juce::Point<float> position) const
    {
        const float reach = 14.0f * state.uiScale;
        float nearest = reach * reach;
        int found = -1;
        for (int i = 0; i < contour().count; ++i)
        {
            const auto d = pointPosition(i) - position;
            if (const float distance = d.x * d.x + d.y * d.y; distance <= nearest)
            {
                nearest = distance;
                found = i;
            }
        }
        return found;
    }

    float ToneView::distanceToLine(const juce::Point<float> position) const
    {
        return std::abs(ToneScale::laneOf(state.stage).lineHeightOf(contour().at(toPosition(position.x))) * static_cast<float>(getHeight()) - position.y);
    }

    void ToneView::setHovered(const int point)
    {
        if (std::exchange(hovered, point) != point)
            repaint();
    }

    void ToneView::mouseMove(const juce::MouseEvent& e)
    {
        const int point = findPoint(e.position);
        setHovered(point);
        const bool onLine = distanceToLine(e.position) <= 8.0f * state.uiScale;
        setMouseCursor(point >= 0 ? juce::MouseCursor::DraggingHandCursor
                       : onLine   ? juce::MouseCursor::CopyingCursor
                                                   : juce::MouseCursor::NormalCursor);
    }

    void ToneView::mouseDown(const juce::MouseEvent& e)
    {
        finishDrag();
        refreshContours();
        updateState();
        int point = findPoint(e.position);
        if (e.mods.isPopupMenu())
        {
            removePoint(point);
            return;
        }
        if (!e.mods.isLeftButtonDown())
            return;

        if (point < 0 && distanceToLine(e.position) <= 8.0f * state.uiScale)
        {
            const float position = toPosition(e.position.x);
            point = addPoint(position, contour().at(position));
        }
        if (point < 0)
            return;
        dragged = point;
        dragStart = contour().points[static_cast<size_t>(point)];
        mouseStart = e.position;
        repaint();
    }

    void ToneView::mouseDrag(const juce::MouseEvent& e)
    {
        const auto moved = e.position - mouseStart;
        if (dragged < 0 || (!changed && moved == juce::Point<float>()))
            return;
        auto next = contour();
        const auto i = static_cast<size_t>(dragged);
        const float limit = contourLimit(selected);
        const float decibels = dragStart.decibels - ToneScale::rangeDb * moved.y / (ToneScale::laneOf(state.stage).height * static_cast<float>(std::max(getHeight(), 1)));
        next.points[i].decibels = std::clamp(Parameters::roundToStep(decibels), -limit, limit);
        if (dragged > 0 && dragged < next.count - 1)
            next.points[i].position = std::clamp(dragStart.position + moved.x / static_cast<float>(std::max(getWidth(), 1)),
                                                 next.points[i - 1].position, next.points[i + 1].position);
        edit(next);
    }

    void ToneView::mouseDoubleClick(const juce::MouseEvent& e)
    {
        if (!e.mods.isLeftButtonDown() || e.mouseWasDraggedSinceMouseDown())
            return;
        const int point = findPoint(e.position);
        if (point == 0 || point == contour().count - 1)
        {
            removePoint(point);
            return;
        }
        // Ignore if the first click added a point or hit one
        if (point >= 0
            || e.position.y < ToneScale::laneOf(state.stage).top * static_cast<float>(getHeight()))      // gain reduction area
            return;
        addPoint(toPosition(e.position.x), toDecibels(e.position.y));
        finishDrag();
    }

    int ToneView::addPoint(const float position, const float decibels)
    {
        auto next = contour();
        if (next.count >= Contour::maxPoints)
            return -1;
        const float limit = contourLimit(selected);
        int i = next.count++;
        for (; i > 1 && (i == next.count - 1 || next.points[static_cast<size_t>(i - 1)].position > position); --i)
            next.points[static_cast<size_t>(i)] = next.points[static_cast<size_t>(i - 1)];
        next.points[static_cast<size_t>(i)] = {position, std::clamp(Parameters::roundToStep(decibels), -limit, limit)};
        edit(next);
        return i;
    }

    void ToneView::removePoint(const int point)
    {
        auto next = contour();
        if (point < 0)
            return;
        if (point == 0 || point == next.count - 1)
        {
            next.points[static_cast<size_t>(point)].decibels = 0.0f;
            edit(next);
            finishDrag();
            return;
        }
        for (int i = point; i + 1 < next.count; ++i)
            next.points[static_cast<size_t>(i)] = next.points[static_cast<size_t>(i + 1)];
        --next.count;
        hovered = -1;
        edit(next);
        finishDrag();
    }

    // Points are not parameters: tell the host
    void ToneView::finishDrag()
    {
        if (std::exchange(changed, false))
            processor.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
        if (std::exchange(dragged, -1) >= 0)
            repaint();
    }
}
