#pragma once

#include <juce_graphics/juce_graphics.h>
#include <WebGPU/WebGPUDevice.h>

#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>

// Message thread only
namespace Gpu
{
    struct Texture2D final
    {
        webgpu::Texture texture;
        webgpu::TextureView view;
        int width = 0, height = 0;

        void create(const webgpu::Device& device, int newWidth, int newHeight, WGPUTextureFormat format,
                    WGPUTextureUsage usage);
        void reset() noexcept;
    };

    struct PipelineSpec final
    {
        std::string_view source, name;
        WGPUTextureFormat format;
        // per instance; empty = full-screen triangle
        std::span<const WGPUVertexAttribute> attributes{};
        size_t stride = 0;
        const WGPUBlendState* blend = nullptr;
    };

    // null on a shader or pipeline error
    [[nodiscard]] webgpu::RenderPipeline makePipeline(webgpu::Device& device, const PipelineSpec& spec);

    [[nodiscard]] webgpu::Buffer makeBuffer(const webgpu::Device& device, std::uint64_t size, WGPUBufferUsage usage);
    [[nodiscard]] WGPUBindGroupEntry bind(std::uint32_t binding, const webgpu::Buffer& buffer);
    [[nodiscard]] WGPUBindGroupEntry bind(std::uint32_t binding, const Texture2D& texture);
    [[nodiscard]] webgpu::BindGroup makeGroup(const webgpu::Device& device, const webgpu::RenderPipeline& pipeline,
                                              std::initializer_list<WGPUBindGroupEntry> entries);

    [[nodiscard]] webgpu::RenderPassEncoder beginPass(WGPUCommandEncoder encoder, WGPUTextureView view, bool clear);
}
