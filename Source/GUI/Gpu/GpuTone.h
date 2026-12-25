#pragma once

#include "../ToneState.h"
#include "GpuResources.h"

#include <vector>

namespace Gpu
{
    // Referenced state must not change until the frame is drawn
    struct ToneJob final
    {
        const Gui::ToneState* state = nullptr;
        juce::Rectangle<int> area;                      // destination pixels
        float scale = 1.0f;                             // physical / logical
        std::vector<juce::Rectangle<int>> scissors;     // parts of area to redraw
    };

    class ToneRenderer final
    {
    public:
        void create(webgpu::Device& device, WGPUTextureFormat format);
        void release() noexcept;
        [[nodiscard]] bool isReady() const noexcept { return static_cast<bool>(pipeline); }

        // Uploads; call before the main pass
        void prepare(const webgpu::Device& device, const ToneJob& job) const;

        // Changes the pipeline, group 0 and the scissor
        void draw(WGPURenderPassEncoder pass, const ToneJob& job) const;

    private:
        webgpu::Buffer params;
        webgpu::RenderPipeline pipeline;
        webgpu::BindGroup group;
    };
}
