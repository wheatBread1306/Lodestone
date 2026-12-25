#include "ToneView.h"
#include "Gpu/GpuCanvas.h"
#include "Shapes.h"
#include "Style.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Gui
{
    using KeySnap::Contour;
    using KeySnap::Stage;

    namespace
    {
        constexpr std::array<const char*, KeySnap::numStages> stageNames{"Gate", "Comp", "Sat"};
        constexpr std::array<float, KeySnap::numStages> labelPosition{0.05f, 0.12f, 0.19f};

        void pack(const float* const __restrict r, const float* const __restrict g, const float* const __restrict b,
                  std::uint32_t* const __restrict dest, const size_t count) noexcept
        {
            const auto toByte = [](const float v) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(v * 255.0f + 0.5f)); };
            for (size_t x = 0; x < count; ++x)
                dest[x] = 0xff000000u | (toByte(r[x]) << 16) | (toByte(g[x]) << 8) | toByte(b[x]);
        }

        [[nodiscard]] juce::String frequencyText(const float hz)
        {
            return hz < 1000.0f ? juce::String(hz, 0) + " Hz" : juce::String(hz * 0.001f, hz < 10000.0f ? 2 : 1) + " kHz";
        }
    }

    void ToneImage::updateColumns(const ToneState& state, const float pixelScale)
    {
        const auto width = static_cast<size_t>(target.getWidth());
        const float fullHeight = static_cast<float>(target.getHeight()), middle = 0.5f * fullHeight;
        for (auto* v : {&shape, &tintTop, &tintBottom, &shade, &height, &red, &green, &blue, &coverage})
            v->resize(width);

        const float low = state.low * static_cast<float>(width), high = state.high * static_cast<float>(width);
        for (size_t x = 0; x < width; ++x)
        {
            const float left = static_cast<float>(x), position = (left + 0.5f) / static_cast<float>(width);
            const float n = position * static_cast<float>(ToneState::numLevels - 1);
            const auto i = std::min(static_cast<size_t>(n), static_cast<size_t>(ToneState::numLevels - 2));
            shape[x] = (state.levels[i] + (state.levels[i + 1] - state.levels[i]) * (n - static_cast<float>(i))) * fullHeight;
            const float inside = std::clamp(left + 1.0f - low, 0.0f, 1.0f) * std::clamp(high - left, 0.0f, 1.0f);
            shade[x] = ToneScale::outsideRangeGain + (1.0f - ToneScale::outsideRangeGain) * inside;
        }

        for (size_t s = 0; s < lines.size(); ++s)
        {
            const bool selected = s == static_cast<size_t>(state.selected);
            const float half = (selected ? ToneScale::selectedHalfWidth : ToneScale::otherHalfWidth) * pixelScale;
            for (size_t x = 0; x < width; ++x)
                height[x] = ToneScale::heightOf(state.contours[s].at((static_cast<float>(x) + 0.5f) / static_cast<float>(width))) * fullHeight;
            lines[s].top.resize(width);
            lines[s].bottom.resize(width);
            for (size_t x = 0; x < width; ++x)
            {
                // Extend to the midpoint of the neighbouring columns
                const float left = 0.5f * (height[x] + height[x > 0 ? x - 1 : x]), right = 0.5f * (height[x] + height[x + 1 < width ? x + 1 : x]);
                lines[s].top[x] = std::min(height[x], std::min(left, right)) - half;
                lines[s].bottom[x] = std::max(height[x], std::max(left, right)) + half;
            }
            if (!selected)
                continue;
            for (size_t x = 0; x < width; ++x)
            {
                const bool wholeColumn = shape[x] > height[x];
                tintTop[x] = state.tint == ToneState::Tint::belowLine && !wholeColumn ? fullHeight : 0.0f;
                tintBottom[x] = state.tint == ToneState::Tint::aboveLine ? height[x] : state.tint == ToneState::Tint::aboveZero ? middle : fullHeight;
            }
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

    void ToneImage::blendLine(const juce::Colour colour, const Line& line, const float y) noexcept
    {
        const float* const __restrict top = line.top.data();
        const float* const __restrict bottom = line.bottom.data();
        float* const __restrict a = coverage.data();
        const size_t width = coverage.size();
        for (size_t x = 0; x < width; ++x)
            a[x] = std::max(std::min(y + 1.0f, bottom[x]) - std::max(y, top[x]), 0.0f);
        blend(colour);
    }

    void ToneImage::render(const ToneState& state, const int width, const int fullHeight, const float pixelScale)
    {
        if (target.getWidth() != width || target.getHeight() != fullHeight)
            target = juce::Image(juce::Image::ARGB, width, fullHeight, false, juce::SoftwareImageType());
        updateColumns(state, pixelScale);

        const float middle = 0.5f * static_cast<float>(fullHeight), zeroHalf = std::max(0.5f, 0.5f * pixelScale);
        const juce::Image::BitmapData bitmap(target, juce::Image::BitmapData::writeOnly);
        const size_t count = coverage.size();
        for (int row = 0; row < fullHeight; ++row)
        {
            const float y = static_cast<float>(row);
            std::fill(red.begin(), red.end(), Colours::well.getFloatRed());
            std::fill(green.begin(), green.end(), Colours::well.getFloatGreen());
            std::fill(blue.begin(), blue.end(), Colours::well.getFloatBlue());

            float* const __restrict a = coverage.data();
            {
                const float* const __restrict top = shape.data();
                for (size_t x = 0; x < count; ++x)
                    a[x] = std::clamp(y + 1.0f - top[x], 0.0f, 1.0f);
            }
            blend(Colours::silhouette);
            {
                const float* const __restrict top = tintTop.data();
                const float* const __restrict bottom = tintBottom.data();
                for (size_t x = 0; x < count; ++x)
                    a[x] *= std::clamp(y + 1.0f - top[x], 0.0f, 1.0f) * std::clamp(bottom[x] - y, 0.0f, 1.0f);
            }
            blend(Colours::silhouetteTint);
            std::fill(coverage.begin(), coverage.end(), std::max(std::min(y + 1.0f, middle + zeroHalf) - std::max(y, middle - zeroHalf), 0.0f));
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
            for (size_t s = 0; s < lines.size(); ++s)
                if (s != static_cast<size_t>(state.selected))
                    blendLine(Colours::textDim, lines[s], y);
            blendLine(Colours::text, lines[static_cast<size_t>(state.selected)], y);
            pack(red.data(), green.data(), blue.data(), reinterpret_cast<std::uint32_t*>(bitmap.getLinePointer(row)), count);
        }
    }

    ToneView::ToneView(KeySnapAudioProcessor& p)
        : processor(p),
          gateThreshold(*p.apvts.getRawParameterValue(Parameters::GATE_THRESHOLD_ID)),
          compThreshold(*p.apvts.getRawParameterValue(Parameters::COMP_THRESHOLD_ID)),
          satDrive(*p.apvts.getRawParameterValue(Parameters::SAT_DRIVE_ID)),
          rangeLow(*p.apvts.getRawParameterValue(Parameters::RANGE_LOW_ID)),
          rangeHigh(*p.apvts.getRawParameterValue(Parameters::RANGE_HIGH_ID)),
          version(p.contourVersion()),
          clock(*this, [this](const float seconds) { tick(seconds); })
    {
        setOpaque(true);
        state.contours = p.getContours();
        updateShape();
    }

    // Pick up changes made elsewhere, e.g. state restore
    void ToneView::refreshContours()
    {
        const auto latest = processor.contourVersion();
        if (std::exchange(version, latest) == latest)
            return;
        state.contours = processor.getContours();
        dragged = hovered = -1;
        dirty = true;
    }

    void ToneView::updateShape()
    {
        const auto load = [](const std::atomic<float>& v) { return v.load(std::memory_order_relaxed); };
        const float shift = state.selected == Stage::gate ? -load(gateThreshold) : state.selected == Stage::comp ? -load(compThreshold) : load(satDrive);
        const bool sat = state.selected == Stage::sat;
        const auto [low, high] = std::minmax({load(rangeLow), load(rangeHigh)});
        ToneState next = state;
        next.low = ToneScale::positionOf(low);
        next.high = ToneScale::positionOf(high);
        next.tint = sat ? ToneState::Tint::aboveZero : state.selected == Stage::gate ? ToneState::Tint::belowLine : ToneState::Tint::aboveLine;
        for (size_t i = 0; i < next.levels.size(); ++i)
        {
            const float position = static_cast<float>(i) / static_cast<float>(ToneState::numLevels - 1);
            const float moved = sat ? std::max(shift + contour().at(position), 0.0f) : shift;
            next.levels[i] = ToneScale::heightOf(levels.decibels()[i] + moved);
        }
        dirty = dirty || levels.isMoving() || next.levels != state.levels || next.low != state.low || next.high != state.high || next.tint != state.tint;
        state = next;
    }

    void ToneView::tick(const float seconds)
    {
        refreshContours();
        if (processor.spectrumFeed().pull())
            levels.observe(processor.spectrumFeed().readBuffer(), state.selected);
        levels.advance(seconds);
        updateShape();
        if (std::exchange(dirty, false))
            repaint();
    }

    void ToneView::select(const Stage stage)
    {
        if (std::exchange(state.selected, stage) == stage)
            return;
        hovered = -1;
        updateShape();
        dirty = true;
        repaint();
        if (onSelect)
            onSelect(stage);
    }

    void ToneView::edit(const Contour& newContour)
    {
        state.contours[static_cast<size_t>(state.selected)] = newContour;
        version = processor.setContour(state.selected, newContour);
        changed = true;
        dirty = true;
        repaint();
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
        for (size_t s = 0; s < stageNames.size(); ++s)
        {
            const bool selected = s == static_cast<size_t>(state.selected);
            const float y = ToneScale::heightOf(state.contours[s].at(labelPosition[s])) * bounds.getHeight();
            const float height = 18.0f * scale, below = y - 0.5f * bounds.getHeight();
            const bool above = y > height * 1.5f && (below < 2.0f * scale || below > height + 6.0f * scale);
            g.setFont(font(selected ? 14.0f : 12.5f, scale, selected ? Weight::medium : Weight::regular));
            g.setColour(selected ? Colours::text : Colours::textDim);
            g.drawText(stageNames[s], juce::Rectangle<float>(labelPosition[s] * bounds.getWidth(), above ? y - height - 4.0f * scale : y + 6.0f * scale,
                                                             50.0f * scale, height), juce::Justification::centredLeft, false);
        }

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
        const float shown = std::abs(p.decibels) < 0.05f ? 0.0f : p.decibels;
        g.drawText((shown > 0.0f ? "+" : "") + juce::String(shown, 1) + " dB", inner, juce::Justification::centredRight, false);
    }

    // Inset so the end handles are not cut
    juce::Point<float> ToneView::pointPosition(const int point) const
    {
        const auto& p = contour().points[static_cast<size_t>(point)];
        const float width = static_cast<float>(getWidth()), height = static_cast<float>(getHeight()), edge = 9.0f * state.uiScale;
        return {std::clamp(p.position * width, edge, std::max(width - edge, edge)),
                std::clamp(ToneScale::heightOf(p.decibels) * height, edge, std::max(height - edge, edge))};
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

    float ToneView::distanceToLine(const Stage stage, const juce::Point<float> position) const
    {
        const float db = state.contours[static_cast<size_t>(stage)].at(toPosition(position.x));
        return std::abs(ToneScale::heightOf(db) * static_cast<float>(getHeight()) - position.y);
    }

    std::optional<Stage> ToneView::findOtherLine(const juce::Point<float> position) const
    {
        for (const auto stage : {Stage::comp, Stage::gate, Stage::sat})
            if (stage != state.selected && distanceToLine(stage, position) <= 6.0f * state.uiScale)
                return stage;
        return {};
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
        const bool onLine = distanceToLine(state.selected, e.position) <= 8.0f * state.uiScale;
        setMouseCursor(point >= 0 ? juce::MouseCursor::DraggingHandCursor
                       : onLine   ? juce::MouseCursor::CopyingCursor
                       : findOtherLine(e.position) ? juce::MouseCursor::PointingHandCursor
                                                   : juce::MouseCursor::NormalCursor);
    }

    void ToneView::mouseDown(const juce::MouseEvent& e)
    {
        finishDrag();
        refreshContours();
        int point = findPoint(e.position);
        if (e.mods.isPopupMenu())
        {
            removePoint(point);
            return;
        }
        if (!e.mods.isLeftButtonDown())
            return;

        if (point < 0 && distanceToLine(state.selected, e.position) <= 8.0f * state.uiScale)
        {
            const float position = toPosition(e.position.x);
            point = addPoint(position, contour().at(position));
        }
        else if (const auto other = findOtherLine(e.position); point < 0 && other)
        {
            select(*other);
            return;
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
        const float limit = contourLimit(state.selected);
        next.points[i].decibels = std::clamp(dragStart.decibels + ToneScale::decibelsAt(0.5f + moved.y / static_cast<float>(std::max(getHeight(), 1))), -limit, limit);
        if (dragged > 0 && dragged < next.count - 1)
            next.points[i].position = std::clamp(dragStart.position + moved.x / static_cast<float>(std::max(getWidth(), 1)),
                                                 next.points[i - 1].position, next.points[i + 1].position);
        edit(next);
    }

    void ToneView::mouseDoubleClick(const juce::MouseEvent& e)
    {
        // Ignore if the first click added a point or hit one
        if (!e.mods.isLeftButtonDown() || e.mouseWasDraggedSinceMouseDown() || findPoint(e.position) >= 0)
            return;
        addPoint(toPosition(e.position.x), toDecibels(e.position.y));
        finishDrag();
    }

    int ToneView::addPoint(const float position, const float decibels)
    {
        auto next = contour();
        if (next.count >= Contour::maxPoints)
            return -1;
        const float limit = contourLimit(state.selected);
        int i = next.count++;
        for (; i > 1 && (i == next.count - 1 || next.points[static_cast<size_t>(i - 1)].position > position); --i)
            next.points[static_cast<size_t>(i)] = next.points[static_cast<size_t>(i - 1)];
        next.points[static_cast<size_t>(i)] = {position, std::clamp(decibels, -limit, limit)};
        edit(next);
        return i;
    }

    void ToneView::removePoint(const int point)
    {
        auto next = contour();
        if (point <= 0 || point >= next.count - 1)
            return;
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
