#include "GpuRenderer.h"
#include "GpuCanvas.h"

#include <Shaders.h>

#include <algorithm>
#include <cstddef>

namespace Gpu
{
    namespace
    {
        constexpr auto backingFormat = WGPUTextureFormat_BGRA8Unorm;

        [[nodiscard]] WGPUVertexAttribute attribute(const std::uint32_t location, const WGPUVertexFormat format,
                                                    const size_t offset)
        {
            WGPUVertexAttribute a = WGPU_VERTEX_ATTRIBUTE_INIT;
            a.shaderLocation = location;
            a.format = format;
            a.offset = offset;
            return a;
        }
    }

    void Renderer::webgpuContextCreated(webgpu::Device& newDevice, const WGPUTextureFormat surfaceFormat)
    {
        device = &newDevice;

        const std::array attributes{
            attribute(0, WGPUVertexFormat_Float32x4, offsetof(Instance, rect)),
            attribute(1, WGPUVertexFormat_Float32x4, offsetof(Instance, clip)),
            attribute(2, WGPUVertexFormat_Float32x4, offsetof(Instance, colour)),
            attribute(3, WGPUVertexFormat_Float32x2, offsetof(Instance, atlas)),
            attribute(4, WGPUVertexFormat_Uint32, offsetof(Instance, isGlyph))
        };
        WGPUBlendState over{};      // premultiplied over
        over.color = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha};
        over.alpha = over.color;

        uiPipeline = makePipeline(newDevice, {
            .source = {Shaders::ui_wgsl, static_cast<size_t>(Shaders::ui_wgslSize)},
            .name = "ui.wgsl",
            .format = backingFormat,
            .attributes = attributes,
            .stride = sizeof(Instance),
            .blend = &over
        });
        blitPipeline = makePipeline(newDevice, {
            .source = {Shaders::blit_wgsl, static_cast<size_t>(Shaders::blit_wgslSize)},
            .name = "blit.wgsl",
            .format = surfaceFormat
        });
        spectrum.create(newDevice, backingFormat);
        dirtyAll = true;
        if (!isReady())
            return;

        glyphs.create(newDevice);
        globals = makeBuffer(newDevice, 4 * sizeof(float), WGPUBufferUsage_Uniform);
        uiGroup = makeGroup(newDevice, uiPipeline, {bind(0, globals), bind(1, glyphs.getTexture())});
    }

    void Renderer::webgpuContextClosing()
    {
        uiGroup.reset();
        blitGroup.reset();
        uiPipeline.reset();
        blitPipeline.reset();
        globals.reset();
        instanceBuffer.reset();
        instanceCapacity = 0;
        backing.reset();
        glyphs.release();
        spectrum.release();
        device = nullptr;
    }

    void Renderer::addSpectrum(SpectrumJob job)
    {
        jassert(!spectrumJob.has_value());      // one per frame
        spectrumPosition = instances.size();
        spectrumJob = std::move(job);
    }

    void Renderer::resize(const int width, const int height)
    {
        backing.create(*device, width, height, backingFormat,
                       WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
        blitGroup = makeGroup(*device, blitPipeline, {bind(0, backing)});
        const std::array viewport{static_cast<float>(width), static_cast<float>(height), 0.0f, 0.0f};
        wgpuQueueWriteBuffer(device->getQueue(), globals.get(), 0, viewport.data(), sizeof(viewport));
        dirtyAll = true;

        // The first frame after a resize may not be shown: present another
        if (onNeedsRepaint)
            onNeedsRepaint();
    }

    void Renderer::renderWebGPU(const webgpu::Frame& frame)
    {
        if (!isReady())
        {
            wgpuRenderPassEncoderEnd(beginPass(frame.encoder, frame.target, true).get());
            return;
        }

        if (backing.width != frame.width || backing.height != frame.height)
            resize(frame.width, frame.height);

        if (dirtyAll || !dirty.isEmpty())
        {
            record(frame);
            encode(frame);
        }

        const auto pass = beginPass(frame.encoder, frame.target, true);
        wgpuRenderPassEncoderSetPipeline(pass.get(), blitPipeline.get());
        wgpuRenderPassEncoderSetBindGroup(pass.get(), 0, blitGroup.get(), 0, nullptr);
        wgpuRenderPassEncoderDraw(pass.get(), 3, 1, 0, 0);
        wgpuRenderPassEncoderEnd(pass.get());

        // Atlas full: clear it and redraw everything next frame
        if (glyphs.isFull())
        {
            glyphs.clear();
            dirtyAll = true;
            if (onNeedsRepaint)
                onNeedsRepaint();
        }
    }

    void Renderer::record(const webgpu::Frame& frame)
    {
        const juce::Rectangle<int> bounds(frame.width, frame.height);
        juce::RectangleList<int> clip;
        if (dirtyAll)
        {
            clip.add(bounds);
        }
        else
        {
            for (const auto& r : dirty)
                clip.add((r.toFloat() * frame.scale).getSmallestIntegerContainer().getIntersection(bounds));
        }
        dirty.clear();
        dirtyAll = false;
        instances.clear();
        spectrumJob.reset();

        if (clip.isEmpty())
            return;
        Canvas canvas(*this, clip, frame.scale);
        juce::Graphics g(canvas);
        onPaint(g);
    }

    void Renderer::encode(const webgpu::Frame& frame)
    {
        if (spectrumJob)
            spectrum.prepare(*device, frame.encoder, *spectrumJob);

        const size_t bytes = instances.size() * sizeof(Instance);
        if (!instanceBuffer || bytes > instanceCapacity)
        {
            instanceCapacity = std::max(bytes * 2, size_t{64} * 1024);
            instanceBuffer = makeBuffer(*device, instanceCapacity, WGPUBufferUsage_Vertex);
        }
        if (bytes > 0)
            wgpuQueueWriteBuffer(device->getQueue(), instanceBuffer.get(), 0, instances.data(), bytes);

        const auto pass = beginPass(frame.encoder, backing.view.get(), false);
        wgpuRenderPassEncoderSetVertexBuffer(pass.get(), 0, instanceBuffer.get(), 0, instanceCapacity);
        const size_t split = spectrumJob ? spectrumPosition : instances.size();
        drawInstances(pass.get(), 0, split);
        if (spectrumJob)
        {
            spectrum.draw(pass.get(), *spectrumJob);
            wgpuRenderPassEncoderSetScissorRect(pass.get(), 0, 0, static_cast<std::uint32_t>(frame.width),
                                                static_cast<std::uint32_t>(frame.height));
            drawInstances(pass.get(), split, instances.size());
        }
        wgpuRenderPassEncoderEnd(pass.get());
    }

    void Renderer::drawInstances(const WGPURenderPassEncoder pass, const size_t begin, const size_t end) const
    {
        if (begin == end)
            return;
        wgpuRenderPassEncoderSetPipeline(pass, uiPipeline.get());
        wgpuRenderPassEncoderSetBindGroup(pass, 0, uiGroup.get(), 0, nullptr);
        wgpuRenderPassEncoderDraw(pass, 4, static_cast<std::uint32_t>(end - begin), 0,
                                  static_cast<std::uint32_t>(begin));
    }
}
