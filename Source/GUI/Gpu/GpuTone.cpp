#include "GpuTone.h"
#include "../Style.h"

#include <Shaders.h>

#include <algorithm>
#include <array>

namespace Gpu
{
    namespace
    {
        enum Colour : size_t { background, silhouette, tinted, zeroLine, otherLine, selectedLine, numColours };

        // Matches Params in the shader
        struct ParamsData final
        {
            float width, height, originX, originY;
            float lowX, highX, zeroHalfWidth, tint;
            std::array<float, 4> selected, lineHalfWidth, lineCount;
            std::array<std::array<float, 4>, numColours> colours;
            std::array<std::array<std::array<float, 2>, KeySnap::Contour::maxPoints>, KeySnap::numStages> points;
            Gui::ToneState::Levels levels;
        };

        static_assert(sizeof(ParamsData) == (5 + numColours + 24 + 60) * 4 * sizeof(float), "keep in sync with Params");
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

        ParamsData p{};
        p.width = width;
        p.height = height;
        p.originX = static_cast<float>(job.area.getX());
        p.originY = static_cast<float>(job.area.getY());
        p.lowX = state.low * width;
        p.highX = state.high * width;
        p.zeroHalfWidth = std::max(0.5f, 0.5f * scale);
        p.tint = static_cast<float>(state.tint);
        p.selected[0] = static_cast<float>(state.selected);
        for (size_t i = 0; i < state.contours.size(); ++i)
        {
            const auto& contour = state.contours[i];
            p.lineHalfWidth[i] = (i == static_cast<size_t>(state.selected) ? ToneScale::selectedHalfWidth : ToneScale::otherHalfWidth) * scale;
            p.lineCount[i] = static_cast<float>(contour.count);
            for (size_t k = 0; k < static_cast<size_t>(contour.count); ++k)
                p.points[i][k] = {contour.points[k].position * width, ToneScale::heightOf(contour.points[k].decibels) * height};
        }
        for (size_t i = 0; i < p.levels.size(); ++i)
            p.levels[i] = state.levels[i] * height;

        const auto set = [&p](const Colour index, const juce::Colour c)
        {
            p.colours[index] = {c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), 1.0f};
        };
        set(background, Colours::well);
        set(silhouette, Colours::silhouette);
        set(tinted, Colours::silhouetteTint);
        set(zeroLine, Colours::zeroLine);
        set(otherLine, Colours::textDim);
        set(selectedLine, Colours::text);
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
