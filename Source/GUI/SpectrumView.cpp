#include "SpectrumView.h"
#include "Style.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace Gui
{
    namespace
    {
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
                                  const std::vector<float>& bottoms, const float y) noexcept
    {
        const float* const __restrict top = tops.data();
        const float* const __restrict bottom = bottoms.data();
        float* const __restrict a = coverage.data();
        const size_t width = coverage.size();
        for (size_t x = 0; x < width; ++x)
            a[x] = std::max(std::min(y + 1.0f, bottom[x]) - std::max(y, top[x]), 0.0f);
        blend(colour);
    }

    void SpectrumImage::blendLevel(const juce::Colour colour, const float db, const float alpha,
                                   const float lineHalfWidth, const float y) noexcept
    {
        const float height = static_cast<float>(target.getHeight());
        const float centre = std::clamp(db / SpectrumScale::minDb * height, lineHalfWidth, height - lineHalfWidth);
        const float amount = std::clamp(lineHalfWidth + 0.5f - std::abs(y + 0.5f - centre), 0.0f, 1.0f) * alpha;
        if (amount <= 0.0f)
            return;
        std::fill(coverage.begin(), coverage.end(), amount);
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
        const float gateAlpha = state.gateOn ? 1.0f : SpectrumScale::inactiveLineAlpha;
        const float compAlpha = state.compOn ? 1.0f : SpectrumScale::inactiveLineAlpha;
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
                blendLine(Colours::sidechain, sidechainTop, sidechainBottom, y);
            blendLine(Colours::accent, outputTop, outputBottom, y);
            applyShade();
            blendLevel(Colours::gateLine, state.gateDb, gateAlpha, lineHalfWidth, y);
            blendLevel(Colours::compLine, state.compDb, compAlpha, lineHalfWidth, y);

            pack(red.data(), green.data(), blue.data(), reinterpret_cast<std::uint32_t*>(bitmap.getLinePointer(row)),
                 red.size());
        }
    }

    SpectrumView::SpectrumView(KeySnapAudioProcessor& p)
        : processor(p),
          gate{*p.apvts.getParameter(Parameters::GATE_THRESHOLD_ID),
               {*p.apvts.getParameter(Parameters::GATE_THRESHOLD_ID), [this](const float v)
               {
                   state.gateDb = v;
                   state.gateOn = v > KeySnap::SpectralGate::offDecibels;
                   stateChanged();
               }}},
          comp{*p.apvts.getParameter(Parameters::COMP_THRESHOLD_ID),
               {*p.apvts.getParameter(Parameters::COMP_THRESHOLD_ID), [this](const float v)
               {
                   state.compDb = v;
                   stateChanged();
               }}},
          compOn(*p.apvts.getParameter(Parameters::COMP_ON_ID), [this](const float v)
          {
              state.compOn = v > 0.5f;
              stateChanged();
          }),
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
        for (auto* a : {&gate.attachment, &comp.attachment, &compOn, &rangeLow, &rangeHigh})
            a->sendInitialUpdate();

        if (SpectrumGpu::isEnabled())
            gpu = std::make_unique<SpectrumGpu>(*this, processor.spectrumFeed(), state);
        vblank = juce::VBlankAttachment(this, [this](const double time) { onVBlank(time); });
        startTimerHz(2);
    }

    SpectrumView::~SpectrumView()
    {
        stopTimer();
        vblank = {};
        finishDrag();
        gpu.reset();
        processor.spectrumFeed().setActive(false);
    }

    void SpectrumView::updateActive()
    {
        processor.spectrumFeed().setActive(isShowing());
    }

    void SpectrumView::timerCallback()
    {
        updateActive();
        if (gpu != nullptr && !gpu->check())
        {
            gpu.reset();
            repaint();
        }
    }

    void SpectrumView::stateChanged()
    {
        const auto [low, high] = std::minmax({rangeHz[0], rangeHz[1]});
        state.lowHz = low;
        state.highHz = high;
        fallbackDirty = true;
        if (gpu != nullptr)
            gpu->stateChanged();
    }

    void SpectrumView::onVBlank(const double time)
    {
        if (gpu != nullptr)
        {
            if (processor.spectrumFeed().pull())
                gpu->frameChanged();
            return;
        }

        if (time - lastFallbackTime < fallbackInterval - 0.002)
            return;
        if (processor.spectrumFeed().pull())
            fallbackDirty = true;
        if (std::exchange(fallbackDirty, false))
        {
            lastFallbackTime = time;
            repaint();
        }
    }

    void SpectrumView::paint(juce::Graphics& g)
    {
        if (gpu != nullptr)
        {
            g.fillAll(Colours::plot);
            return;
        }

        // 1:1 with physical pixels
        const float pixelScale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const int width = scaled(static_cast<float>(getWidth()), pixelScale);
        const int height = scaled(static_cast<float>(getHeight()), pixelScale);
        if (width <= 0 || height <= 0)
            return;
        fallback.render(processor.spectrumFeed().readBuffer(), state, width, height, state.uiScale * pixelScale);
        g.addTransform(juce::AffineTransform::scale(static_cast<float>(getWidth()) / static_cast<float>(width),
                                                    static_cast<float>(getHeight()) / static_cast<float>(height)));
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        g.drawImageAt(fallback.image(), 0, 0);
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
            g.drawText(juce::String(db), plot.getX() - mark - gap - textWidth, y - textHeight / 2, textWidth, textHeight,
                       juce::Justification::centredRight, false);
        }
    }

    float SpectrumView::yOf(const Threshold& t) const
    {
        const float db = t.parameter.convertFrom0to1(t.parameter.getValue());
        return db / SpectrumScale::minDb * static_cast<float>(getHeight());
    }

    SpectrumView::Threshold* SpectrumView::thresholdAt(const float y)
    {
        const float toComp = std::abs(yOf(comp) - y), toGate = std::abs(yOf(gate) - y);
        const float reach = 6.0f * state.uiScale;
        if (std::min(toComp, toGate) > reach)
            return nullptr;
        return toComp <= toGate ? &comp : &gate;
    }

    void SpectrumView::mouseMove(const juce::MouseEvent& e)
    {
        setMouseCursor(thresholdAt(e.position.y) != nullptr ? juce::MouseCursor::UpDownResizeCursor
                                                            : juce::MouseCursor::NormalCursor);
    }

    void SpectrumView::mouseDown(const juce::MouseEvent& e)
    {
        if (!e.mods.isLeftButtonDown())
            return;
        dragged = thresholdAt(e.position.y);
        if (dragged != nullptr)
            dragStartDb = dragged->parameter.convertFrom0to1(dragged->parameter.getValue());
    }

    void SpectrumView::mouseDrag(const juce::MouseEvent& e)
    {
        if (dragged == nullptr)
            return;
        if (!std::exchange(dragging, true))
            dragged->attachment.beginGesture();

        const float moved = e.position.y - e.mouseDownPosition.y;
        const auto& range = dragged->parameter.getNormalisableRange();
        const float db = dragStartDb + moved / static_cast<float>(std::max(getHeight(), 1)) * SpectrumScale::minDb;
        dragged->attachment.setValueAsPartOfGesture(std::clamp(db, range.start, range.end));
    }

    void SpectrumView::finishDrag()
    {
        if (std::exchange(dragging, false))
            dragged->attachment.endGesture();
        dragged = nullptr;
    }
}
