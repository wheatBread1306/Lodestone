#pragma once

#include "../../DSP/SpectrumFeed.h"
#include "../SpectrumScale.h"
#include "GpuResources.h"

#include <vector>

namespace Gpu
{
    struct SpectrumJob final
    {
        const KeySnap::SpectrumFrame* frame = nullptr;
        const Gui::SpectrumState* state = nullptr;
        std::uint32_t frameNumber = 0;
        juce::Rectangle<int> area;                      // destination pixels
        float scale = 1.0f;                             // physical / logical
        std::vector<juce::Rectangle<int>> scissors;     // parts of area to redraw
    };

    class SpectrumRenderer final
    {
    public:
        void create(webgpu::Device& device, WGPUTextureFormat format);
        void release() noexcept;
        [[nodiscard]] bool isReady() const noexcept { return columnsPipeline && drawPipeline; }

        void prepare(const webgpu::Device& device, WGPUCommandEncoder encoder, const SpectrumJob& job);

        void draw(WGPURenderPassEncoder pass, const SpectrumJob& job) const;

    private:
        void uploadBins(WGPUQueue queue, const KeySnap::SpectrumFrame& frame) const;
        void uploadParams(WGPUQueue queue, const SpectrumJob& job) const;

        webgpu::Buffer params, bins;
        webgpu::RenderPipeline columnsPipeline, drawPipeline;
        webgpu::BindGroup columnsGroup, drawGroup;
        Texture2D columns;
        std::uint32_t uploadedFrame = 0;
        bool uploaded = false;
    };
}
