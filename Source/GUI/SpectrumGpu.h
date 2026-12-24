#pragma once

#include "../DSP/SpectrumFeed.h"
#include "../Util/ApproxMath.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <WebGPU/WebGPUContext.h>

namespace Gui
{
    namespace SpectrumScale
    {
        inline constexpr float minHz = 20.0f, maxHz = 20000.0f;
        inline constexpr float log2Range = 9.965784284662087f;      // log2(maxHz / minHz)
        inline constexpr float minDb = -120.0f;
        inline constexpr float lineHalfWidth = 0.75f;
        inline constexpr float inactiveLineAlpha = 0.4f;
        inline constexpr float outsideRangeGain = 0.35f;            // brightness outside Low / High

        [[nodiscard]] inline float positionOf(const float hz) noexcept
        {
            return ApproxMath::precise_log2(hz / minHz) / log2Range;
        }
    }

    struct SpectrumState final
    {
        float lowHz = SpectrumScale::minHz, highHz = SpectrumScale::maxHz;     // low <= high
        float gateDb = SpectrumScale::minDb;
        float compDb = 0.0f;
        bool gateOn = false;
        bool compOn = false;
        float uiScale = 1.0f;
    };

    class SpectrumGpu final : private webgpu::Renderer
    {
    public:
        SpectrumGpu(juce::Component& targetComponent, const KeySnap::SpectrumFeed& feedToRead,
                    const SpectrumState& stateToRead);
        ~SpectrumGpu() override;

        // LODESTONE_GPU: 0 = off, 1 = on. Unset: Windows only.
        [[nodiscard]] static bool isEnabled();

        void frameChanged() noexcept;
        void stateChanged() noexcept { context.triggerRepaint(); }

        [[nodiscard]] bool check();

    private:
        // The child window can resize later without telling webgpu::Context
        struct Watcher final : juce::ComponentMovementWatcher
        {
            Watcher(juce::Component& c, webgpu::Context& ctx) : juce::ComponentMovementWatcher(&c), context(ctx) {}
            using juce::ComponentMovementWatcher::componentMovedOrResized;
            using juce::ComponentMovementWatcher::componentVisibilityChanged;
            void componentMovedOrResized(bool, bool) override { context.triggerRepaint(); }
            void componentPeerChanged() override { context.triggerRepaint(); }
            void componentVisibilityChanged() override {}
            webgpu::Context& context;
        };

        void webgpuContextCreated(webgpu::Device& device, WGPUTextureFormat format) override;
        void renderWebGPU(const webgpu::Frame& frame) override;
        void webgpuContextClosing() override;

        void createColumns(webgpu::Device& device, int width);
        void uploadBins(WGPUQueue queue) const;
        void uploadParams(const webgpu::Frame& frame) const;

        juce::Component& target;
        const KeySnap::SpectrumFeed& feed;
        const SpectrumState& state;

        webgpu::Buffer params, bins;
        webgpu::RenderPipeline columnsPipeline, drawPipeline;
        webgpu::BindGroup columnsGroup, drawGroup;
        webgpu::Texture columns;
        webgpu::TextureView columnsView;
        int columnsWidth = 0;
        bool binsChanged = true;

        webgpu::Context context;
        Watcher watcher;
        int failures = 0;
        double platformScale = 0.0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumGpu)
    };
}
