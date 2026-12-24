#include "SpectrumGpu.h"
#include "Style.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace Gui
{
    namespace
    {
        enum Colour : size_t { background, inputFill, removed, sidechain, output, compBand, gateLine, compLine, numColours };

        // Matches Params in the shader
        struct ParamsData final
        {
            float width, height, binHz, lastBin;
            float lowX, highX, gateDb, compDb;
            float lineHalfWidth, gateAlpha, compAlpha, sidechainActive;
            std::array<std::array<float, 4>, numColours> colours;
        };

        constexpr std::uint64_t binStride = static_cast<std::uint64_t>(KeySnap::padded(KeySnap::maxBins));
        constexpr std::uint64_t binArrays = 5;
        constexpr auto columnsFormat = WGPUTextureFormat_RGBA32Float;

        constexpr std::string_view commonSource = R"(
struct Params {
    size : vec2f,
    binHz : f32,
    lastBin : f32,
    lowX : f32,
    highX : f32,
    gateDb : f32,
    compDb : f32,
    lineHalfWidth : f32,
    gateAlpha : f32,
    compAlpha : f32,
    sidechainActive : f32,
    colours : array<vec4f, 8>,
}
@group(0) @binding(0) var<uniform> params : Params;

@vertex
fn vs(@builtin(vertex_index) i : u32) -> @builtin(position) vec4f {
    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0);
}
)";

        constexpr std::string_view columnsSource = R"(
@group(0) @binding(1) var<storage, read> bins : array<f32>;

const stride = 8200u;
const floorGain = 1.0e-7;
const maxBinsPerPixel = 64;

fn toDb(gain : vec4f) -> vec4f { return 6.0205999 * log2(max(gain, vec4f(floorGain))); }

fn levels(i : u32) -> vec4f {
    let input = bins[i];
    return vec4f(input, input * bins[3u * stride + i], bins[stride + i],
                 select(0.0, bins[2u * stride + i], params.sidechainActive > 0.5));
}

fn gains(i : u32) -> vec4f { return vec4f(bins[4u * stride + i]); }

fn levelsAt(b : f32) -> vec4f {
    let i = u32(b);
    return mix(toDb(levels(i)), toDb(levels(min(i + 1u, u32(params.lastBin)))), fract(b));
}

fn gainsAt(b : f32) -> vec4f {
    let i = u32(b);
    return mix(toDb(gains(i)), toDb(gains(min(i + 1u, u32(params.lastBin)))), fract(b));
}

fn binAt(x : f32) -> f32 { return 20.0 * exp2(x / params.size.x * 9.9657843) / params.binHz; }

@fragment
fn fs(@builtin(position) pos : vec4f) -> @location(0) vec4f {
    let wantLevels = pos.y < 1.0;
    let begin = binAt(floor(pos.x));
    if (params.binHz <= 0.0 || begin > params.lastBin) {
        return select(vec4f(0.0), vec4f(-140.0), wantLevels);
    }

    let end = min(binAt(floor(pos.x) + 1.0), params.lastBin);
    let first = i32(ceil(begin));
    let last = min(i32(floor(end)), first + maxBinsPerPixel - 1);
    if (wantLevels) {
        var peak = vec4f(0.0);
        for (var i = first; i <= last; i++) { peak = max(peak, levels(u32(i))); }
        return max(toDb(peak), max(levelsAt(begin), levelsAt(end)));
    }
    var lowest = vec4f(1.0);
    for (var i = first; i <= last; i++) { lowest = min(lowest, gains(u32(i))); }
    return -min(toDb(lowest), min(gainsAt(begin), gainsAt(end)));
}
)";

        constexpr std::string_view drawSource = R"(
@group(0) @binding(2) var columns : texture_2d<f32>;

fn toY(db : f32) -> f32 { return db / -120.0 * params.size.y; }

fn pointAt(x : i32, channel : i32) -> vec2f {
    let c = clamp(x, 0, i32(params.size.x) - 1);
    return vec2f(f32(x) + 0.5, toY(textureLoad(columns, vec2i(c, 0), 0)[channel]));
}

fn trace(p : vec2f, channel : i32) -> f32 {
    let x = i32(p.x);
    var nearest = 1.0e9;
    var a = pointAt(x - 3, channel);
    for (var k = -2; k <= 3; k++) {
        let b = pointAt(x + k, channel);
        let ab = b - a;
        let t = clamp(dot(p - a, ab) / dot(ab, ab), 0.0, 1.0);
        nearest = min(nearest, distance(p, a + ab * t));
        a = b;
    }
    return clamp(params.lineHalfWidth + 0.5 - nearest, 0.0, 1.0);
}

fn level(p : vec2f, db : f32) -> f32 {
    let h = params.lineHalfWidth;
    let y = clamp(toY(db), h, params.size.y - h);
    return clamp(h + 0.5 - abs(p.y - y), 0.0, 1.0);
}

@fragment
fn fs(@builtin(position) pos : vec4f) -> @location(0) vec4f {
    let p = pos.xy;
    let values = textureLoad(columns, vec2i(i32(p.x), 0), 0);
    let reduction = textureLoad(columns, vec2i(i32(p.x), 1), 0).x;

    let underInput = clamp(p.y - toY(values.x) + 0.5, 0.0, 1.0);
    let underGated = clamp(p.y - toY(values.y) + 0.5, 0.0, 1.0);
    var c = params.colours[0].rgb;
    c = mix(c, params.colours[2].rgb, underInput);
    c = mix(c, params.colours[1].rgb, underGated);
    c = mix(c, params.colours[5].rgb, clamp(-toY(reduction) - p.y + 0.5, 0.0, 1.0));
    if (params.sidechainActive > 0.5) { c = mix(c, params.colours[3].rgb, trace(p, 3)); }
    c = mix(c, params.colours[4].rgb, trace(p, 2));

    let inside = clamp(p.x - params.lowX + 0.5, 0.0, 1.0) * clamp(params.highX - p.x + 0.5, 0.0, 1.0);
    c *= mix(0.35, 1.0, inside);

    c = mix(c, params.colours[6].rgb, level(p, params.gateDb) * params.gateAlpha);
    c = mix(c, params.colours[7].rgb, level(p, params.compDb) * params.compAlpha);
    return vec4f(c, 1.0);
}
)";
        static_assert(binStride == 8200, "keep in sync with stride in columnsSource");
        static_assert(SpectrumScale::outsideRangeGain == 0.35f, "keep in sync with drawSource");

        [[nodiscard]] webgpu::Buffer makeBuffer(const webgpu::Device& device, const std::uint64_t size,
                                                const WGPUBufferUsage usage)
        {
            WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
            desc.usage = usage | WGPUBufferUsage_CopyDst;
            desc.size = size;
            return webgpu::Buffer(wgpuDeviceCreateBuffer(device.getDevice(), &desc));
        }

        [[nodiscard]] webgpu::RenderPipeline makePipeline(const webgpu::Device& device, const std::string_view source,
                                                          const WGPUTextureFormat format)
        {
            const auto module = device.createShaderModule(std::string(commonSource) + std::string(source),
                                                          "KeySnap spectrum");
            WGPUColorTargetState colour = WGPU_COLOR_TARGET_STATE_INIT;
            colour.format = format;

            WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
            fragment.module = module.get();
            fragment.entryPoint = webgpu::toStringView("fs");
            fragment.targetCount = 1;
            fragment.targets = &colour;

            WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
            desc.vertex.module = module.get();
            desc.vertex.entryPoint = webgpu::toStringView("vs");
            desc.primitive.topology = WGPUPrimitiveTopology_TriangleList;
            desc.fragment = &fragment;
            return webgpu::RenderPipeline(wgpuDeviceCreateRenderPipeline(device.getDevice(), &desc));
        }

        [[nodiscard]] webgpu::BindGroup makeGroup(const webgpu::Device& device, const webgpu::RenderPipeline& pipeline,
                                                  const std::span<const WGPUBindGroupEntry> entries)
        {
            const webgpu::BindGroupLayout layout(wgpuRenderPipelineGetBindGroupLayout(pipeline.get(), 0));
            WGPUBindGroupDescriptor desc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
            desc.layout = layout.get();
            desc.entryCount = entries.size();
            desc.entries = entries.data();
            return webgpu::BindGroup(wgpuDeviceCreateBindGroup(device.getDevice(), &desc));
        }

        [[nodiscard]] WGPUBindGroupEntry bufferEntry(const uint32_t binding, const webgpu::Buffer& buffer)
        {
            WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
            entry.binding = binding;
            entry.buffer = buffer.get();
            entry.size = WGPU_WHOLE_SIZE;
            return entry;
        }

        void drawPass(const WGPUCommandEncoder encoder, const WGPUTextureView view,
                      const webgpu::RenderPipeline& pipeline, const webgpu::BindGroup& group)
        {
            WGPURenderPassColorAttachment colour = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            colour.view = view;
            colour.loadOp = WGPULoadOp_Clear;
            colour.storeOp = WGPUStoreOp_Store;
            colour.clearValue = webgpu::toColor(Colours::plot);

            WGPURenderPassDescriptor desc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            desc.colorAttachmentCount = 1;
            desc.colorAttachments = &colour;

            const webgpu::RenderPassEncoder pass(wgpuCommandEncoderBeginRenderPass(encoder, &desc));
            if (pipeline && group)
            {
                wgpuRenderPassEncoderSetPipeline(pass.get(), pipeline.get());
                wgpuRenderPassEncoderSetBindGroup(pass.get(), 0, group.get(), 0, nullptr);
                wgpuRenderPassEncoderDraw(pass.get(), 3, 1, 0, 0);
            }
            wgpuRenderPassEncoderEnd(pass.get());
        }
    }

    bool SpectrumGpu::isEnabled()
    {
        const auto value = juce::SystemStats::getEnvironmentVariable("KEYSNAP_GPU", {});
        if (value.isNotEmpty())
            return value.getIntValue() != 0;
       #if JUCE_WINDOWS
        return true;
       #else
        return false; // juce-webgpu is only verified on Windows
       #endif
    }

    SpectrumGpu::SpectrumGpu(juce::Component& targetComponent, const KeySnap::SpectrumFeed& feedToRead,
                             const SpectrumState& stateToRead)
        : target(targetComponent), feed(feedToRead), state(stateToRead), watcher(targetComponent, context)
    {
        context.setRenderer(this);
        context.setPresentation(webgpu::Context::Presentation::nativeSurface);
        context.setContinuousRepainting(false);
        context.setMaximumFrameRate(60.0);
        context.attachTo(target);
    }

    SpectrumGpu::~SpectrumGpu()
    {
        context.detach();
    }

    void SpectrumGpu::frameChanged() noexcept
    {
        binsChanged = true;
        context.triggerRepaint();
    }

    bool SpectrumGpu::check()
    {
        const auto* peer = target.getPeer();
        if (!target.isShowing() || peer == nullptr || peer->isMinimised())
        {
            failures = 0;
            return true;
        }

        // HWNDComponent does not follow DPI changes: reattach
        const double scale = peer->getPlatformScaleFactor();
        const bool scaleChanged = platformScale > 0.0 && scale != platformScale;
        platformScale = scale;
        if (scaleChanged)
        {
            context.detach();
            context.attachTo(target);
            failures = 0;
            return true;
        }

        if (context.isActive() && context.isUsingNativeSurface() && columnsPipeline && drawPipeline)
        {
            failures = 0;
            return true;
        }
        return ++failures < 2;
    }

    void SpectrumGpu::webgpuContextCreated(webgpu::Device& device, const WGPUTextureFormat format)
    {
        device.pushErrorScope();
        params = makeBuffer(device, sizeof(ParamsData), WGPUBufferUsage_Uniform);
        bins = makeBuffer(device, binArrays * binStride * sizeof(float), WGPUBufferUsage_Storage);
        columnsPipeline = makePipeline(device, columnsSource, columnsFormat);
        drawPipeline = makePipeline(device, drawSource, format);
        columnsGroup = makeGroup(device, columnsPipeline, std::array{bufferEntry(0, params), bufferEntry(1, bins)});
        createColumns(device, 1);

        if (const auto error = device.popErrorScope())
        {
            DBG("SpectrumGpu: " << *error);
            webgpuContextClosing();
        }
        binsChanged = true;
    }

    void SpectrumGpu::webgpuContextClosing()
    {
        columnsGroup.reset();
        drawGroup.reset();
        columnsPipeline.reset();
        drawPipeline.reset();
        columnsView.reset();
        columns.reset();
        params.reset();
        bins.reset();
        columnsWidth = 0;
    }

    void SpectrumGpu::createColumns(webgpu::Device& device, const int width)
    {
        WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
        desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
        desc.size = {static_cast<uint32_t>(width), 2, 1};
        desc.format = columnsFormat;
        columns.reset(wgpuDeviceCreateTexture(device.getDevice(), &desc));
        columnsView.reset(wgpuTextureCreateView(columns.get(), nullptr));
        columnsWidth = width;

        WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
        entry.binding = 2;
        entry.textureView = columnsView.get();
        drawGroup = makeGroup(device, drawPipeline, std::array{bufferEntry(0, params), entry});
    }

    void SpectrumGpu::uploadBins(const WGPUQueue queue) const
    {
        const auto& frame = feed.readBuffer();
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

    void SpectrumGpu::uploadParams(const webgpu::Frame& frame) const
    {
        const auto& spectrum = feed.readBuffer();
        const auto width = static_cast<float>(frame.width);
        ParamsData p{
            .width = width,
            .height = static_cast<float>(frame.height),
            .binHz = spectrum.layout.binHz,
            .lastBin = static_cast<float>(spectrum.layout.bins() - 1),
            .lowX = SpectrumScale::positionOf(state.lowHz) * width,
            .highX = SpectrumScale::positionOf(state.highHz) * width,
            .gateDb = state.gateDb,
            .compDb = state.compDb,
            .lineHalfWidth = SpectrumScale::lineHalfWidth * state.uiScale * frame.scale,
            .gateAlpha = state.gateOn ? 1.0f : SpectrumScale::inactiveLineAlpha,
            .compAlpha = state.compOn ? 1.0f : SpectrumScale::inactiveLineAlpha,
            .sidechainActive = spectrum.sidechainActive ? 1.0f : 0.0f,
            .colours = {}
        };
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
        wgpuQueueWriteBuffer(frame.device.getQueue(), params.get(), 0, &p, sizeof(p));
    }

    void SpectrumGpu::renderWebGPU(const webgpu::Frame& frame)
    {
        if (!columnsPipeline || !drawPipeline)
        {
            drawPass(frame.encoder, frame.target, drawPipeline, drawGroup);
            return;
        }

        uploadParams(frame);
        const bool resized = columnsWidth != frame.width;
        if (resized)
            createColumns(frame.device, frame.width);
        if (binsChanged)
            uploadBins(frame.device.getQueue());
        if (binsChanged || resized)
            drawPass(frame.encoder, columnsView.get(), columnsPipeline, columnsGroup);
        binsChanged = false;

        drawPass(frame.encoder, frame.target, drawPipeline, drawGroup);
    }
}
