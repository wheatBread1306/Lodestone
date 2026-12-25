#include "SpectrumView.h"
#include "Gpu/GpuCanvas.h"
#include "Style.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace Gui
{
    using KeySnap::Stage;

    namespace
    {
        [[nodiscard]] constexpr size_t index(const Stage stage) noexcept { return static_cast<size_t>(stage); }

        constexpr float floorGain = 1.0e-7f;
        constexpr float floorDb = -140.0f;
        constexpr double fallbackInterval = 1.0 / 30.0;

        void toDecibels(const float* const __restrict gain, float* const __restrict db, const int count) noexcept
        {
            for (int i = 0; i < count; ++i)
                db[i] = ApproxMath::fastGainToDecibels(std::max(gain[i], floorGain));
        }

        void toDecibels(const float* const __restrict a, const float* const __restrict b, float* const __restrict db,
                        const int count) noexcept
        {
            for (int i = 0; i < count; ++i)
                db[i] = ApproxMath::fastGainToDecibels(std::max(a[i] * b[i], floorGain));
        }

        void toY(const float* const __restrict db, float* const __restrict y, const size_t count,
                 const float pixelsPerDb) noexcept
        {
            for (size_t x = 0; x < count; ++x)
                y[x] = -db[x] * pixelsPerDb;
        }

        void pack(const float* const __restrict r, const float* const __restrict g, const float* const __restrict b,
                  std::uint32_t* const __restrict dest, const size_t count) noexcept
        {
            const auto toByte = [](const float v)
            {
                return static_cast<std::uint32_t>(static_cast<std::int32_t>(v * 255.0f + 0.5f));
            };
            for (size_t x = 0; x < count; ++x)
                dest[x] = 0xff000000u | (toByte(r[x]) << 16) | (toByte(g[x]) << 8) | toByte(b[x]);
        }
    }

    juce::Colour lineColour(const Stage stage)
    {
        return stage == Stage::gate ? Colours::gateLine : stage == Stage::comp ? Colours::compLine : Colours::satLine;
    }

    void SpectrumImage::updateEdges(const KeySnap::FftLayout& layout, const int width)
    {
        const auto count = static_cast<size_t>(width) + 1;
        if (edges.size() == count && edgeLayout.order == layout.order && edgeLayout.binHz == layout.binHz)
            return;

        edgeLayout = layout;
        edges.resize(count);
        const int last = layout.bins() - 1;
        for (size_t x = 0; x < count; ++x)
        {
            const float position = static_cast<float>(x) / static_cast<float>(width);
            const float hz = SpectrumScale::minHz * ApproxMath::precise_exp2(position * SpectrumScale::log2Range);
            const float bin = layout.binHz > 0.0f ? hz / layout.binHz : static_cast<float>(last);
            const int index = static_cast<int>(bin);
            edges[x] = index < last ? Edge{index, bin - static_cast<float>(index)} : Edge{-1, 0.0f};
        }
    }

    void SpectrumImage::updateColumns(const KeySnap::SpectrumFrame& frame, const SpectrumState& state,
                                      const float lineHalfWidth)
    {
        const int bins = frame.layout.bins();
        const size_t width = edges.size() - 1;
        const float pixelsPerDb = static_cast<float>(target.getHeight()) / -SpectrumScale::minDb;

        for (auto* v : {&levels, &inputTop, &gatedTop, &bandBottom, &outputTop, &outputBottom, &sidechainTop,
                        &sidechainBottom, &shade, &red, &green, &blue, &coverage})
            v->resize(width);
        decibels.resize(static_cast<size_t>(bins));
        gatedDecibels.resize(static_cast<size_t>(bins));

        const auto toColumns = [&](const std::vector<float>& source, const float outside, const float sign)
        {
            const float* const __restrict db = source.data();
            float* const __restrict out = levels.data();
            const auto at = [db](const Edge e) { return db[e.bin] + (db[e.bin + 1] - db[e.bin]) * e.fraction; };
            for (size_t x = 0; x < width; ++x)
            {
                const Edge a = edges[x], b = edges[x + 1];
                if (a.bin < 0)
                {
                    out[x] = outside;
                    continue;
                }
                float best = at(a) * sign;
                if (b.bin >= 0)
                    best = std::max(best, at(b) * sign);
                const int end = b.bin >= 0 ? b.bin : bins - 1;
                for (int i = a.bin + 1; i <= end; ++i)
                    best = std::max(best, db[i] * sign);
                out[x] = best * sign;
            }
        };

        const auto toLine = [&](std::vector<float>& tops, std::vector<float>& bottoms)
        {
            const float* const __restrict db = levels.data();
            float* const __restrict top = tops.data();
            float* const __restrict bottom = bottoms.data();
            for (size_t x = 0; x < width; ++x)
            {
                const float y = -db[x] * pixelsPerDb;
                const float left = -0.5f * (db[x] + db[x > 0 ? x - 1 : x]) * pixelsPerDb;
                const float right = -0.5f * (db[x] + db[x + 1 < width ? x + 1 : x]) * pixelsPerDb;
                top[x] = std::min(y, std::min(left, right)) - lineHalfWidth;
                bottom[x] = std::max(y, std::max(left, right)) + lineHalfWidth;
            }
        };

        toDecibels(frame.input.data(), decibels.data(), bins);
        toColumns(decibels, floorDb, 1.0f);
        toY(levels.data(), inputTop.data(), width, pixelsPerDb);

        toDecibels(frame.input.data(), frame.gateGain.data(), gatedDecibels.data(), bins);
        toColumns(gatedDecibels, floorDb, 1.0f);
        toY(levels.data(), gatedTop.data(), width, pixelsPerDb);

        toDecibels(frame.output.data(), decibels.data(), bins);
        toColumns(decibels, floorDb, 1.0f);
        toLine(outputTop, outputBottom);

        if (frame.sidechainActive)
        {
            toDecibels(frame.sidechain.data(), decibels.data(), bins);
            toColumns(decibels, floorDb, 1.0f);
            toLine(sidechainTop, sidechainBottom);
        }

        toDecibels(frame.compGain.data(), decibels.data(), bins);
        toColumns(decibels, 0.0f, -1.0f);
        toY(levels.data(), bandBottom.data(), width, pixelsPerDb);

        const float height = static_cast<float>(target.getHeight());
        const float lowest = (lineHalfWidth - height) / pixelsPerDb, highest = -lineHalfWidth / pixelsPerDb;
        for (size_t i = 0; i < state.lines.size(); ++i)
        {
            const auto& line = state.lines[i];
            contourTop[i].resize(width);
            contourBottom[i].resize(width);
            if (line.alpha <= 0.0f)
                continue;
            size_t segment = 1;
            for (size_t x = 0; x < width; ++x)
            {
                const float position = (static_cast<float>(x) + 0.5f) / static_cast<float>(width);
                while (segment + 1 < static_cast<size_t>(line.count) && position >= line.points[segment].x)
                    ++segment;
                const auto a = line.points[segment - 1], b = line.points[segment];
                const float y = a.y + (b.y - a.y) * (position - a.x) / std::max(b.x - a.x, 1.0e-6f);
                levels[x] = std::clamp(y * SpectrumScale::minDb, lowest, highest);
            }
            toLine(contourTop[i], contourBottom[i]);
        }

        const float low = SpectrumScale::positionOf(state.lowHz) * static_cast<float>(width);
        const float high = SpectrumScale::positionOf(state.highHz) * static_cast<float>(width);
        float* const __restrict gain = shade.data();
        for (size_t x = 0; x < width; ++x)
        {
            const float left = static_cast<float>(x);
            const float inside = std::clamp(left + 1.0f - low, 0.0f, 1.0f) * std::clamp(high - left, 0.0f, 1.0f);
            gain[x] = SpectrumScale::outsideRangeGain + (1.0f - SpectrumScale::outsideRangeGain) * inside;
        }
    }

    void SpectrumImage::blend(const juce::Colour colour) noexcept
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

    void SpectrumImage::blendFill(const juce::Colour colour, const std::vector<float>& tops, const float y) noexcept
    {
        const float* const __restrict top = tops.data();
        float* const __restrict a = coverage.data();
        const size_t width = coverage.size();
        for (size_t x = 0; x < width; ++x)
            a[x] = std::clamp(y + 1.0f - top[x], 0.0f, 1.0f);
        blend(colour);
    }

    void SpectrumImage::blendBand(const juce::Colour colour, const std::vector<float>& bottoms, const float y) noexcept
    {
        const float* const __restrict bottom = bottoms.data();
        float* const __restrict a = coverage.data();
        const size_t width = coverage.size();
        for (size_t x = 0; x < width; ++x)
            a[x] = std::clamp(bottom[x] - y, 0.0f, 1.0f);
        blend(colour);
    }

    void SpectrumImage::blendLine(const juce::Colour colour, const std::vector<float>& tops,
                                  const std::vector<float>& bottoms, const float y, const float alpha) noexcept
    {
        const float* const __restrict top = tops.data();
        const float* const __restrict bottom = bottoms.data();
        float* const __restrict a = coverage.data();
        const size_t width = coverage.size();
        for (size_t x = 0; x < width; ++x)
            a[x] = std::max(std::min(y + 1.0f, bottom[x]) - std::max(y, top[x]), 0.0f) * alpha;
        blend(colour);
    }

    void SpectrumImage::applyShade() noexcept
    {
        float* const __restrict r = red.data();
        float* const __restrict g = green.data();
        float* const __restrict b = blue.data();
        const float* const __restrict gain = shade.data();
        const size_t width = shade.size();
        for (size_t x = 0; x < width; ++x)
        {
            r[x] *= gain[x];
            g[x] *= gain[x];
            b[x] *= gain[x];
        }
    }

    void SpectrumImage::render(const KeySnap::SpectrumFrame& frame, const SpectrumState& state, const int width,
                               const int height, const float pixelScale)
    {
        if (target.getWidth() != width || target.getHeight() != height)
            target = juce::Image(juce::Image::ARGB, width, height, false, juce::SoftwareImageType());

        const float lineHalfWidth = SpectrumScale::lineHalfWidth * pixelScale;
        updateEdges(frame.layout, width);
        updateColumns(frame, state, lineHalfWidth);

        const juce::Image::BitmapData bitmap(target, juce::Image::BitmapData::writeOnly);
        for (int row = 0; row < height; ++row)
        {
            const float y = static_cast<float>(row);
            std::fill(red.begin(), red.end(), Colours::plot.getFloatRed());
            std::fill(green.begin(), green.end(), Colours::plot.getFloatGreen());
            std::fill(blue.begin(), blue.end(), Colours::plot.getFloatBlue());

            blendFill(Colours::gateRemoved, inputTop, y);
            blendFill(Colours::inputFill, gatedTop, y);
            blendBand(Colours::compBand, bandBottom, y);
            if (frame.sidechainActive)
                blendLine(Colours::sidechain, sidechainTop, sidechainBottom, y, 1.0f);
            blendLine(Colours::accent, outputTop, outputBottom, y, 1.0f);
            applyShade();
            for (size_t i = 0; i < state.lines.size(); ++i)
                if (state.lines[i].alpha > 0.0f)
                    blendLine(lineColour(static_cast<Stage>(i)), contourTop[i], contourBottom[i], y, state.lines[i].alpha);

            pack(red.data(), green.data(), blue.data(), reinterpret_cast<std::uint32_t*>(bitmap.getLinePointer(row)),
                 red.size());
        }
    }

    SpectrumView::SpectrumView(KeySnapAudioProcessor& p)
        : processor(p),
          bases{{
              {*p.apvts.getParameter(Parameters::GATE_THRESHOLD_ID), [this](float) { stateChanged(); }},
              {*p.apvts.getParameter(Parameters::COMP_THRESHOLD_ID), [this](float) { stateChanged(); }},
              {*p.apvts.getParameter(Parameters::SAT_DRIVE_ID), [this](float) { stateChanged(); }}
          }},
          rangeLow(*p.apvts.getParameter(Parameters::RANGE_LOW_ID), [this](const float v)
          {
              rangeHz[0] = v;
              stateChanged();
          }),
          rangeHigh(*p.apvts.getParameter(Parameters::RANGE_HIGH_ID), [this](const float v)
          {
              rangeHz[1] = v;
              stateChanged();
          })
    {
        setOpaque(true);
        rangeLow.sendInitialUpdate();
        rangeHigh.sendInitialUpdate();

        vblank = juce::VBlankAttachment(this, [this](const double time) { onVBlank(time); });
        startTimerHz(2);
    }

    SpectrumView::~SpectrumView()
    {
        stopTimer();
        vblank = {};
        finishDrag();
        processor.spectrumFeed().setActive(false);
    }

    void SpectrumView::updateActive()
    {
        processor.spectrumFeed().setActive(isShowing());
    }

    void SpectrumView::timerCallback()
    {
        updateActive();
    }

    void SpectrumView::stateChanged()
    {
        const auto [low, high] = std::minmax({rangeHz[0], rangeHz[1]});
        state.lowHz = low;
        state.highHz = high;
        for (size_t i = 0; i < state.lines.size(); ++i)
        {
            const auto stage = static_cast<Stage>(i);
            const float base = bases[i].value();
            auto& line = state.lines[i];
            line.count = contours[i].count;
            for (size_t k = 0; k < static_cast<size_t>(line.count); ++k)
            {
                const auto& p = contours[i].points[k];
                line.points[k] = {p.position, SpectrumScale::heightOf(stage, base + p.decibels)};
            }
            line.alpha = stage == selected ? 1.0f : stage == Stage::sat ? 0.0f : SpectrumScale::unselectedLineAlpha;
        }
        dirty = true;
    }

    void SpectrumView::select(const Stage stage)
    {
        if (std::exchange(selected, stage) == stage)
            return;
        stateChanged();
        if (onSelect)
            onSelect(stage);
    }

    // Pick up changes made elsewhere, e.g. state restore
    void SpectrumView::refreshContours()
    {
        const auto latest = processor.contourVersion();
        if (std::exchange(contourVersion, latest) == latest)
            return;
        contours = processor.getContours();
        if (drag.kind == Drag::Kind::point)
            drag = {};
        stateChanged();
    }

    void SpectrumView::editContour(const KeySnap::Contour& contour)
    {
        contours[index(selected)] = contour;
        contourVersion = processor.setContour(selected, contour);
        stateChanged();
    }

    void SpectrumView::onVBlank(const double time)
    {
        refreshContours();
        if (!paintedByGpu && time - lastRepaintTime < fallbackInterval - 0.002)
            return;
        if (processor.spectrumFeed().pull())
        {
            ++frameNumber;
            dirty = true;
        }
        if (std::exchange(dirty, false))
        {
            lastRepaintTime = time;
            repaint();
        }
    }

    void SpectrumView::paint(juce::Graphics& g)
    {
        auto* const canvas = dynamic_cast<Gpu::Canvas*>(&g.getInternalContext());
        paintedByGpu = canvas != nullptr;
        if (paintedByGpu)
        {
            canvas->drawSpectrum(getLocalBounds(), processor.spectrumFeed().readBuffer(), frameNumber, state);
            paintHandles(g);
            return;
        }

        // 1:1 with physical pixels
        const float pixelScale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const int width = scaled(static_cast<float>(getWidth()), pixelScale);
        const int height = scaled(static_cast<float>(getHeight()), pixelScale);
        if (width <= 0 || height <= 0)
            return;
        fallback.render(processor.spectrumFeed().readBuffer(), state, width, height, state.uiScale * pixelScale);
        {
            const juce::Graphics::ScopedSaveState saved(g);
            g.addTransform(juce::AffineTransform::scale(static_cast<float>(getWidth()) / static_cast<float>(width),
                                                        static_cast<float>(getHeight()) / static_cast<float>(height)));
            g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
            g.drawImageAt(fallback.image(), 0, 0);
        }
        paintHandles(g);
    }

    void SpectrumView::paintHandles(juce::Graphics& g) const
    {
        const float scale = state.uiScale;
        if (selected == Stage::sat)
        {
            const int width = scaled(30.0f, scale), height = scaled(14.0f, scale);
            g.setFont(font(11.0f, scale));
            g.setColour(Colours::satLine);
            for (const int db : {48, 24, 0, -24})
            {
                const int y = scaled(static_cast<float>(getHeight()),
                                     SpectrumScale::heightOf(Stage::sat, static_cast<float>(db)));
                g.drawText((db > 0 ? "+" : "") + juce::String(db), getWidth() - width - scaled(8.0f, scale),
                           y - height / 2, width, height, juce::Justification::centredRight, false);
            }
        }

        const auto& line = state.lines[index(selected)];
        const float side = 7.0f * scale, border = std::max(1.0f, 1.5f * scale);
        for (int i = 0; i < line.count; ++i)
        {
            const auto centre = handleAt(i);
            const auto box = juce::Rectangle<float>(side, side).withCentre(
                {std::clamp(centre.x, side * 0.5f, static_cast<float>(getWidth()) - side * 0.5f),
                 std::clamp(centre.y, side * 0.5f, static_cast<float>(getHeight()) - side * 0.5f)});
            g.setColour(lineColour(selected));
            g.fillRect(box);
            if (drag.kind != Drag::Kind::point || drag.point != i)
            {
                g.setColour(Colours::plot);
                g.fillRect(box.reduced(border));
            }
        }
    }

    void SpectrumView::drawAxes(juce::Graphics& g, const juce::Rectangle<int> plot, const float scale)
    {
        struct Tick final
        {
            float hz;
            const char* text;
        };
        constexpr std::array<Tick, 10> ticks{{
            {20.0f, "20"}, {50.0f, "50"}, {100.0f, "100"}, {200.0f, "200"}, {500.0f, "500"},
            {1000.0f, "1k"}, {2000.0f, "2k"}, {5000.0f, "5k"}, {10000.0f, "10k"}, {20000.0f, "20k"}
        }};

        const int mark = scaled(4.0f, scale), thin = std::max(1, scaled(1.0f, scale)), gap = scaled(3.0f, scale);
        const int textWidth = scaled(32.0f, scale), textHeight = scaled(14.0f, scale);
        g.setFont(font(11.0f, scale));
        g.setColour(Colours::textDim);

        for (const auto& t : ticks)
        {
            const int x = plot.getX() + scaled(static_cast<float>(plot.getWidth() - thin), SpectrumScale::positionOf(t.hz));
            g.fillRect(x, plot.getBottom(), thin, mark);
            g.drawText(t.text, x - textWidth / 2, plot.getBottom() + mark, textWidth, textHeight,
                       juce::Justification::centred, false);
        }

        for (int db = 0; db >= -120; db -= 20)
        {
            const int y = plot.getY() + (plot.getHeight() - thin) * db / -120;
            g.fillRect(plot.getX() - mark, y, mark, thin);
            g.drawText(static_cast<float>(db) <= Parameters::minusInfinityDb ? juce::String(Parameters::minusInfinityText)
                                                                             : juce::String(db),
                       plot.getX() - mark - gap - textWidth, y - textHeight / 2, textWidth,
                       textHeight, juce::Justification::centredRight, false);
        }
    }

    juce::Point<float> SpectrumView::handleAt(const int point) const
    {
        const auto& p = state.lines[index(selected)].points[static_cast<size_t>(point)];
        return {p.x * static_cast<float>(getWidth()), std::clamp(p.y, 0.0f, 1.0f) * static_cast<float>(getHeight())};
    }

    int SpectrumView::findPoint(const juce::Point<float> position) const
    {
        const float reach = 8.0f * state.uiScale;
        float nearest = reach * reach;
        int found = -1;
        for (int i = 0; i < contours[index(selected)].count; ++i)
        {
            const auto d = handleAt(i) - position;
            const float distance = d.x * d.x + d.y * d.y;
            if (distance <= nearest)
            {
                nearest = distance;
                found = i;
            }
        }
        return found;
    }

    std::optional<Stage> SpectrumView::findLine(const juce::Point<float> position) const
    {
        const float x = position.x / static_cast<float>(std::max(getWidth(), 1));
        const auto distanceTo = [&](const Stage stage)
        {
            const float y = SpectrumScale::heightOf(stage, bases[index(stage)].value() + contours[index(stage)].at(x));
            return std::abs(std::clamp(y, 0.0f, 1.0f) * static_cast<float>(getHeight()) - position.y);
        };
        const float reach = 6.0f * state.uiScale;
        if (distanceTo(selected) <= reach)
            return selected;
        for (const auto stage : {Stage::comp, Stage::gate})
            if (distanceTo(stage) <= reach)
                return stage;
        return {};
    }

    void SpectrumView::mouseMove(const juce::MouseEvent& e)
    {
        setMouseCursor(findPoint(e.position) >= 0 ? juce::MouseCursor::PointingHandCursor
                       : findLine(e.position)     ? juce::MouseCursor::UpDownResizeCursor
                                                  : juce::MouseCursor::NormalCursor);
    }

    void SpectrumView::mouseDown(const juce::MouseEvent& e)
    {
        finishDrag();
        refreshContours();
        const int point = findPoint(e.position);
        if (e.mods.isPopupMenu())
        {
            removePoint(point);
            return;
        }
        if (!e.mods.isLeftButtonDown())
            return;

        if (point >= 0)
        {
            const auto& p = contours[index(selected)].points[static_cast<size_t>(point)];
            const auto handle = handleAt(point);
            drag = {Drag::Kind::point, selected, point, p.position, decibelsAt(handle.y)};
            dirty = true;
        }
        else if (const auto stage = findLine(e.position))
        {
            drag = {Drag::Kind::line, *stage, -1, 0.0f, bases[index(*stage)].value()};
        }
    }

    void SpectrumView::mouseDrag(const juce::MouseEvent& e)
    {
        const auto moved = e.position - e.mouseDownPosition;
        if (drag.kind == Drag::Kind::none || (!drag.moving && moved == juce::Point<float>()))
            return;
        select(drag.stage);
        const float height = static_cast<float>(std::max(getHeight(), 1));
        const float movedDb = moved.y / height / SpectrumScale::heightPerDb(selected);
        if (drag.kind == Drag::Kind::line)
        {
            auto& base = bases[index(selected)];
            if (!std::exchange(drag.moving, true))
                base.attachment.beginGesture();
            const auto& range = base.parameter.getNormalisableRange();
            base.attachment.setValueAsPartOfGesture(std::clamp(drag.startDb + movedDb, range.start, range.end));
        }
        else
        {
            drag.moving = true;
            auto contour = contours[index(selected)];
            const auto i = static_cast<size_t>(drag.point);
            const float limit = contourLimit(selected);
            contour.points[i].decibels = std::clamp(drag.startDb + movedDb, -limit, limit);
            if (drag.point > 0 && drag.point < contour.count - 1)
                contour.points[i].position = std::clamp(
                    drag.startPosition + moved.x / static_cast<float>(std::max(getWidth(), 1)),
                    contour.points[i - 1].position, contour.points[i + 1].position);
            editContour(contour);
        }
    }

    void SpectrumView::mouseDoubleClick(const juce::MouseEvent& e)
    {
        const auto& current = contours[index(selected)];
        if (!e.mods.isLeftButtonDown() || e.mouseWasDraggedSinceMouseDown() || findPoint(e.position) >= 0
            || current.count >= KeySnap::Contour::maxPoints)
            return;

        auto contour = current;
        const float limit = contourLimit(selected);
        const KeySnap::Contour::Point added{
            std::clamp(e.position.x / static_cast<float>(std::max(getWidth(), 1)), 0.0f, 1.0f),
            std::clamp(decibelsAt(e.position.y), -limit, limit)
        };
        int i = contour.count++;
        for (; i > 1 && (i == contour.count - 1 || contour.points[static_cast<size_t>(i - 1)].position > added.position); --i)
            contour.points[static_cast<size_t>(i)] = contour.points[static_cast<size_t>(i - 1)];
        contour.points[static_cast<size_t>(i)] = added;
        editContour(contour);
        changedByUser();
    }

    void SpectrumView::removePoint(const int point)
    {
        auto contour = contours[index(selected)];
        if (point <= 0 || point >= contour.count - 1)
            return;
        for (int i = point; i + 1 < contour.count; ++i)
            contour.points[static_cast<size_t>(i)] = contour.points[static_cast<size_t>(i + 1)];
        --contour.count;
        editContour(contour);
        changedByUser();
    }

    float SpectrumView::decibelsAt(const float y) const
    {
        const float height = y / static_cast<float>(std::max(getHeight(), 1));
        return (height - SpectrumScale::heightOf(selected, 0.0f)) / SpectrumScale::heightPerDb(selected)
            - bases[index(selected)].value();
    }

    // Points are not parameters: tell the host
    void SpectrumView::changedByUser()
    {
        processor.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
    }

    void SpectrumView::finishDrag()
    {
        const auto finished = std::exchange(drag, {});
        if (finished.moving && finished.kind == Drag::Kind::line)
            bases[index(finished.stage)].attachment.endGesture();
        else if (finished.moving)
            changedByUser();
        dirty = true;
    }
}
