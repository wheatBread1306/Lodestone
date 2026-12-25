#include "GpuSpectrum.h"
#include "../Style.h"

#include <Shaders.h>

#include <array>

namespace Gpu
{
    namespace
    {
        enum Colour : size_t { background, inputFill, removed, sidechain, output, compBand, gateLine, compLine, satLine, numColours };

        // Matches Params in the shader
        struct ParamsData final
        {
            float width, height, binHz, lastBin;
            float lowX, highX, lineHalfWidth, sidechainActive;
            float originX, originY;
            std::array<float, 2> padding;
            std::array<float, 4> lineAlpha, lineCount;
            std::array<std::array<float, 4>, numColours> colours;
            std::array<std::array<Gui::ContourLine::Point, KeySnap::Contour::maxPoints>, KeySnap::numStages> points;
        };

        constexpr std::uint64_t binStride = static_cast<std::uint64_t>(KeySnap::padded(KeySnap::maxBins));
        constexpr std::uint64_t binArrays = 5;
        constexpr auto columnsFormat = WGPUTextureFormat_RGBA32Float;

        static_assert(sizeof(ParamsData) == (5 + numColours + 24) * 4 * sizeof(float), "keep in sync with Params");
        static_assert(binStride == 8200, "keep in sync with stride in spectrum_columns.wgsl");
        static_assert(Gui::SpectrumScale::outsideRangeGain == 0.35f, "keep in sync with spectrum_draw.wgsl");
    }

    void SpectrumRenderer::create(webgpu::Device& device, const WGPUTextureFormat format)
    {
        columnsPipeline = makePipeline(device, {
            .source = {Shaders::spectrum_columns_wgsl, static_cast<size_t>(Shaders::spectrum_columns_wgslSize)},
            .name = "spectrum_columns.wgsl",
            .format = columnsFormat
        });
        drawPipeline = makePipeline(device, {
            .source = {Shaders::spectrum_draw_wgsl, static_cast<size_t>(Shaders::spectrum_draw_wgslSize)},
            .name = "spectrum_draw.wgsl",
            .format = format
        });
        if (!isReady())
            return;

        params = makeBuffer(device, sizeof(ParamsData), WGPUBufferUsage_Uniform);
        bins = makeBuffer(device, binArrays * binStride * sizeof(float), WGPUBufferUsage_Storage);
        columnsGroup = makeGroup(device, columnsPipeline, {bind(0, params), bind(1, bins)});
        uploaded = false;
    }

    void SpectrumRenderer::release() noexcept
    {
        columnsGroup.reset();
        drawGroup.reset();
        columnsPipeline.reset();
        drawPipeline.reset();
        columns.reset();
        params.reset();
        bins.reset();
        uploaded = false;
    }

    void SpectrumRenderer::prepare(const webgpu::Device& device, const WGPUCommandEncoder encoder,
                                   const SpectrumJob& job)
    {
        uploadParams(device.getQueue(), job);

        const bool newFrame = !uploaded || uploadedFrame != job.frameNumber;
        if (newFrame)
            uploadBins(device.getQueue(), *job.frame);
        uploaded = true;
        uploadedFrame = job.frameNumber;

        const bool resized = columns.width != job.area.getWidth();
        if (resized)
        {
            columns.create(device, job.area.getWidth(), 2, columnsFormat,
                           WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
            drawGroup = makeGroup(device, drawPipeline, {bind(0, params), bind(2, columns)});
        }
        if (!newFrame && !resized)
            return;

        const auto pass = beginPass(encoder, columns.view.get(), true);
        wgpuRenderPassEncoderSetPipeline(pass.get(), columnsPipeline.get());
        wgpuRenderPassEncoderSetBindGroup(pass.get(), 0, columnsGroup.get(), 0, nullptr);
        wgpuRenderPassEncoderDraw(pass.get(), 3, 1, 0, 0);
        wgpuRenderPassEncoderEnd(pass.get());
    }

    void SpectrumRenderer::draw(const WGPURenderPassEncoder pass, const SpectrumJob& job) const
    {
        wgpuRenderPassEncoderSetPipeline(pass, drawPipeline.get());
        wgpuRenderPassEncoderSetBindGroup(pass, 0, drawGroup.get(), 0, nullptr);
        for (const auto& r : job.scissors)
        {
            wgpuRenderPassEncoderSetScissorRect(pass, static_cast<std::uint32_t>(r.getX()),
                                                static_cast<std::uint32_t>(r.getY()),
                                                static_cast<std::uint32_t>(r.getWidth()),
                                                static_cast<std::uint32_t>(r.getHeight()));
            wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
        }
    }

    void SpectrumRenderer::uploadBins(const WGPUQueue queue, const KeySnap::SpectrumFrame& frame) const
    {
        const auto size = static_cast<size_t>(frame.layout.bins()) * sizeof(float);
        const auto upload = [&](const std::uint64_t index, const KeySnap::BinArray& data)
        {
            wgpuQueueWriteBuffer(queue, bins.get(), index * binStride * sizeof(float), data.data(), size);
        };
        upload(0, frame.input);
        upload(1, frame.output);
        if (frame.sidechainActive)
            upload(2, frame.sidechain);
        upload(3, frame.gateGain);
        upload(4, frame.compGain);
    }

    void SpectrumRenderer::uploadParams(const WGPUQueue queue, const SpectrumJob& job) const
    {
        using namespace Gui;
        const auto& frame = *job.frame;
        const auto& state = *job.state;
        const auto width = static_cast<float>(job.area.getWidth());
        ParamsData p{
            .width = width,
            .height = static_cast<float>(job.area.getHeight()),
            .binHz = frame.layout.binHz,
            .lastBin = static_cast<float>(frame.layout.bins() - 1),
            .lowX = SpectrumScale::positionOf(state.lowHz) * width,
            .highX = SpectrumScale::positionOf(state.highHz) * width,
            .lineHalfWidth = SpectrumScale::lineHalfWidth * state.uiScale * job.scale,
            .sidechainActive = frame.sidechainActive ? 1.0f : 0.0f,
            .originX = static_cast<float>(job.area.getX()),
            .originY = static_cast<float>(job.area.getY()),
            .padding = {},
            .lineAlpha = {},
            .lineCount = {},
            .colours = {},
            .points = {}
        };
        for (size_t i = 0; i < state.lines.size(); ++i)
        {
            const auto& line = state.lines[i];
            p.lineAlpha[i] = line.alpha;
            p.lineCount[i] = static_cast<float>(line.count);
            for (size_t k = 0; k < static_cast<size_t>(line.count); ++k)
                p.points[i][k] = {line.points[k].x * p.width, line.points[k].y * p.height};
        }
        const auto set = [&p](const Colour index, const juce::Colour c)
        {
            p.colours[index] = {c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), 1.0f};
        };
        set(background, Colours::plot);
        set(inputFill, Colours::inputFill);
        set(removed, Colours::gateRemoved);
        set(sidechain, Colours::sidechain);
        set(output, Colours::accent);
        set(compBand, Colours::compBand);
        set(gateLine, Colours::gateLine);
        set(compLine, Colours::compLine);
        set(satLine, Colours::satLine);
        wgpuQueueWriteBuffer(queue, params.get(), 0, &p, sizeof(p));
    }
}
