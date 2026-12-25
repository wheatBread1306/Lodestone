#include "GpuTone.h"
#include "../Style.h"

#include <Shaders.h>

#include <algorithm>
#include <array>

namespace Gpu
{
    namespace
    {
        enum Colour : size_t { background, gated, silhouette, band, bandEdge, zeroLine, line, outline, numColours };

        // Matches Params in the shader
        struct ParamsData final
        {
            float width, height, originX, originY;
            float lowX, highX, zeroY, zeroHalfWidth;
            float lineHalfWidth, lineCount, bandEdgeWidth, outlineHalfWidth;
            float difference;
            std::array<float, 3> padding;
            std::array<std::array<float, 4>, numColours> colours;
            std::array<std::array<float, 2>, Lodestone::Contour::maxPoints> points;
            std::array<Gui::ToneState::Levels, 3> levels;
        };

        static_assert(sizeof(ParamsData) == (4 + numColours + 8 + 180) * 4 * sizeof(float), "keep in sync with Params");
        static_assert(Gui::ToneScale::outsideRangeGain == 0.45f, "keep in sync with tone.wgsl");
    }

    void ToneRenderer::create(webgpu::Device& device, const WGPUTextureFormat format)
    {
        pipeline = makePipeline(device, {
            .source = {Shaders::tone_wgsl, static_cast<size_t>(Shaders::tone_wgslSize)},
            .name = "tone.wgsl",
            .format = format
        });
        if (!isReady())
            return;
        params = makeBuffer(device, sizeof(ParamsData), WGPUBufferUsage_Uniform);
        group = makeGroup(device, pipeline, {bind(0, params)});
    }

    void ToneRenderer::release() noexcept
    {
        group.reset();
        pipeline.reset();
        params.reset();
    }

    void ToneRenderer::prepare(const webgpu::Device& device, const ToneJob& job) const
    {
        using namespace Gui;
        const auto& state = *job.state;
        const auto width = static_cast<float>(job.area.getWidth()), height = static_cast<float>(job.area.getHeight());
        const float scale = state.uiScale * job.scale;

        const bool gate = state.stage == Lodestone::Stage::gate, sat = state.stage == Lodestone::Stage::sat;
        const auto lane = ToneScale::laneOf(state.stage);

        ParamsData p{};
        p.width = width;
        p.height = height;
        p.originX = static_cast<float>(job.area.getX());
        p.originY = static_cast<float>(job.area.getY());
        p.lowX = state.low * width;
        p.highX = state.high * width;
        p.zeroY = lane.lineHeightOf(0.0f) * height;
        p.zeroHalfWidth = std::max(0.5f, 0.5f * scale);
        p.lineHalfWidth = ToneScale::lineHalfWidth * scale;
        p.lineCount = static_cast<float>(state.line.count);
        p.bandEdgeWidth = ToneScale::bandEdge * scale;
        p.outlineHalfWidth = gate ? -1.0f : ToneScale::outlineHalfWidth * scale;
        p.difference = sat && !state.delta ? 1.0f : 0.0f;
        for (size_t k = 0; k < static_cast<size_t>(state.line.count); ++k)
            p.points[k] = {state.line.points[k].position * width, lane.lineHeightOf(state.line.points[k].decibels) * height};
        const std::array sources{&state.input, &state.shape, &state.reduction};
        for (size_t curve = 0; curve < sources.size(); ++curve)
            for (size_t i = 0; i < p.levels[curve].size(); ++i)
                p.levels[curve][i] = (*sources[curve])[i] * height;

        const auto set = [&p](const Colour index, const juce::Colour c)
        {
            p.colours[index] = {c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), 1.0f};
        };
        set(background, Colours::well);
        set(gated, gate ? Colours::silhouetteGated : Colours::well);     // Comp and Sat outline their input
        set(silhouette, gate ? Colours::accent : sat && state.delta ? Colours::reduction : Colours::silhouette);
        set(band, Colours::reduction);
        set(bandEdge, Colours::accent);
        set(zeroLine, Colours::zeroLine);
        set(line, Colours::text);
        set(outline, Colours::textDim);
        wgpuQueueWriteBuffer(device.getQueue(), params.get(), 0, &p, sizeof(p));
    }

    void ToneRenderer::draw(const WGPURenderPassEncoder pass, const ToneJob& job) const
    {
        wgpuRenderPassEncoderSetPipeline(pass, pipeline.get());
        wgpuRenderPassEncoderSetBindGroup(pass, 0, group.get(), 0, nullptr);
        for (const auto& r : job.scissors)
        {
            wgpuRenderPassEncoderSetScissorRect(pass, static_cast<std::uint32_t>(r.getX()),
                                                static_cast<std::uint32_t>(r.getY()),
                                                static_cast<std::uint32_t>(r.getWidth()),
                                                static_cast<std::uint32_t>(r.getHeight()));
            wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
        }
    }
}
