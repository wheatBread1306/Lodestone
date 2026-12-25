#pragma once

#include "GpuAtlas.h"
#include "GpuTone.h"

#include <WebGPU/WebGPUContext.h>

#include <functional>
#include <optional>
#include <vector>

namespace Gpu
{
    // Matches VertexIn in ui.wgsl. Destination pixels.
    struct Instance final
    {
        std::array<float, 4> rect{}, clip{};    // left, top, right, bottom
        std::array<float, 4> colour{};          // premultiplied
        std::array<float, 4> data{};            // depends on kind
        enum class Kind : std::uint32_t { rectangle, glyph, rounded, taper } kind = Kind::rectangle;
    };

    /**
     * Draws the editor with WebGPU. Message thread only.
     *
     * onPaint records the dirty area into a Gpu::Canvas, which is drawn over the previous frame
     * (backing) and copied to the surface.
     */
    class Renderer final : public webgpu::Renderer
    {
    public:
        std::function<void(juce::Graphics&)> onPaint;       // only for frames with a dirty area
        std::function<void()> onNeedsRepaint;

        // logical
        void invalidate(const juce::Rectangle<int> area) { dirty.add(area); }
        void invalidateAll() noexcept { dirtyAll = true; }

        // false on a shader error
        [[nodiscard]] bool isReady() const noexcept { return uiPipeline && blitPipeline && tone.isReady(); }

        void webgpuContextCreated(webgpu::Device& newDevice, WGPUTextureFormat surfaceFormat) override;
        void renderWebGPU(const webgpu::Frame& frame) override;
        void webgpuContextClosing() override;

        // Used by Gpu::Canvas
        void add(const Instance& instance) { instances.push_back(instance); }
        void addTone(ToneJob job);
        [[nodiscard]] const GlyphAtlas::Entry* glyph(const juce::Font& font, const GlyphAtlas::FontKey& key,
                                                     std::uint16_t index, float scale, juce::Point<int> subPixel)
        {
            return glyphs.get(*device, font, key, index, scale, subPixel);
        }

    private:
        void resize(int width, int height);
        void record(const webgpu::Frame& frame);
        void encode(const webgpu::Frame& frame);
        void drawInstances(WGPURenderPassEncoder pass, size_t begin, size_t end) const;

        webgpu::Device* device = nullptr;
        webgpu::RenderPipeline uiPipeline, blitPipeline;
        webgpu::Buffer globals, instanceBuffer;
        size_t instanceCapacity = 0;
        webgpu::BindGroup uiGroup, blitGroup;
        Texture2D backing;
        GlyphAtlas glyphs;
        ToneRenderer tone;

        std::vector<Instance> instances;
        std::optional<ToneJob> toneJob;
        size_t tonePosition = 0;            // drawn before instances[tonePosition]

        juce::RectangleList<int> dirty;
        bool dirtyAll = true;
    };
}
