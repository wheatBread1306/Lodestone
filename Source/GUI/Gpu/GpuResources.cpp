#include "GpuResources.h"

namespace Gpu
{
    void Texture2D::create(const webgpu::Device& device, const int newWidth, const int newHeight,
                           const WGPUTextureFormat format, const WGPUTextureUsage usage)
    {
        WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
        desc.usage = usage;
        desc.size = {static_cast<std::uint32_t>(newWidth), static_cast<std::uint32_t>(newHeight), 1};
        desc.format = format;
        texture.reset(wgpuDeviceCreateTexture(device.getDevice(), &desc));
        view.reset(wgpuTextureCreateView(texture.get(), nullptr));
        width = newWidth;
        height = newHeight;
    }

    void Texture2D::reset() noexcept
    {
        view.reset();
        texture.reset();
        width = height = 0;
    }

    webgpu::RenderPipeline makePipeline(webgpu::Device& device, const PipelineSpec& spec)
    {
        device.pushErrorScope();
        const auto module = device.createShaderModule(spec.source, spec.name);

        WGPUVertexBufferLayout vertices = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        vertices.stepMode = WGPUVertexStepMode_Instance;
        vertices.arrayStride = spec.stride;
        vertices.attributeCount = spec.attributes.size();
        vertices.attributes = spec.attributes.data();

        WGPUColorTargetState colour = WGPU_COLOR_TARGET_STATE_INIT;
        colour.format = spec.format;
        colour.blend = spec.blend;

        WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
        fragment.module = module.get();
        fragment.entryPoint = webgpu::toStringView("fs");
        fragment.targetCount = 1;
        fragment.targets = &colour;

        WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        desc.label = webgpu::toStringView(spec.name);
        desc.vertex.module = module.get();
        desc.vertex.entryPoint = webgpu::toStringView("vs");
        desc.vertex.bufferCount = spec.attributes.empty() ? 0 : 1;
        desc.vertex.buffers = spec.attributes.empty() ? nullptr : &vertices;
        desc.primitive.topology = WGPUPrimitiveTopology_TriangleStrip;
        desc.fragment = &fragment;
        webgpu::RenderPipeline pipeline(wgpuDeviceCreateRenderPipeline(device.getDevice(), &desc));

        if (const auto error = device.popErrorScope())
        {
            DBG("Gpu: " << juce::String(spec.name.data(), spec.name.size()) << ": " << *error);
            return {};
        }
        return pipeline;
    }

    webgpu::Buffer makeBuffer(const webgpu::Device& device, const std::uint64_t size, const WGPUBufferUsage usage)
    {
        WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
        desc.usage = usage | WGPUBufferUsage_CopyDst;
        desc.size = size;
        return webgpu::Buffer(wgpuDeviceCreateBuffer(device.getDevice(), &desc));
    }

    WGPUBindGroupEntry bind(const std::uint32_t binding, const webgpu::Buffer& buffer)
    {
        WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
        entry.binding = binding;
        entry.buffer = buffer.get();
        entry.size = WGPU_WHOLE_SIZE;
        return entry;
    }

    WGPUBindGroupEntry bind(const std::uint32_t binding, const Texture2D& texture)
    {
        WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
        entry.binding = binding;
        entry.textureView = texture.view.get();
        return entry;
    }

    webgpu::BindGroup makeGroup(const webgpu::Device& device, const webgpu::RenderPipeline& pipeline,
                                const std::initializer_list<WGPUBindGroupEntry> entries)
    {
        const webgpu::BindGroupLayout layout(wgpuRenderPipelineGetBindGroupLayout(pipeline.get(), 0));
        WGPUBindGroupDescriptor desc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        desc.layout = layout.get();
        desc.entryCount = entries.size();
        desc.entries = entries.begin();
        return webgpu::BindGroup(wgpuDeviceCreateBindGroup(device.getDevice(), &desc));
    }

    webgpu::RenderPassEncoder beginPass(const WGPUCommandEncoder encoder, const WGPUTextureView view, const bool clear)
    {
        WGPURenderPassColorAttachment colour = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        colour.view = view;
        colour.loadOp = clear ? WGPULoadOp_Clear : WGPULoadOp_Load;
        colour.storeOp = WGPUStoreOp_Store;

        WGPURenderPassDescriptor desc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        desc.colorAttachmentCount = 1;
        desc.colorAttachments = &colour;
        return webgpu::RenderPassEncoder(wgpuCommandEncoderBeginRenderPass(encoder, &desc));
    }
}
