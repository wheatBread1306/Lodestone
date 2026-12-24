#include "GpuAtlas.h"

#include <algorithm>
#include <cmath>

namespace Gpu
{
    size_t GlyphAtlas::KeyHash::operator()(const Key& key) const noexcept
    {
        std::uint64_t hash = 1469598103934665603ull;
        for (const auto v : key)
            hash = (hash ^ v) * 1099511628211ull;
        return static_cast<size_t>(hash);
    }

    GlyphAtlas::FontKey GlyphAtlas::makeFontKey(const juce::Font& font)
    {
        return {
            .face = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(font.getTypefacePtr().get())),
            .height = static_cast<std::uint32_t>(std::lround(font.getHeight() * 64.0f)),
            .horizontalScale = static_cast<std::uint32_t>(std::lround(font.getHorizontalScale() * 1024.0f))
        };
    }

    void GlyphAtlas::create(const webgpu::Device& device)
    {
        texture.create(device, size, size, WGPUTextureFormat_R8Unorm,
                       WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
        clear();
    }

    void GlyphAtlas::release() noexcept
    {
        texture.reset();
        clear();
    }

    void GlyphAtlas::clear() noexcept
    {
        entries.clear();
        nextX = rowY = rowHeight = 0;
        full = false;
    }

    const GlyphAtlas::Entry* GlyphAtlas::get(const webgpu::Device& device, const juce::Font& font,
                                             const FontKey& fontKey, const std::uint16_t glyph, const float scale,
                                             const juce::Point<int> subPixel)
    {
        const Key key{static_cast<std::uint32_t>(fontKey.face), static_cast<std::uint32_t>(fontKey.face >> 32),
                      fontKey.height, fontKey.horizontalScale, glyph,
                      static_cast<std::uint32_t>(std::lround(scale * 1024.0f)),
                      static_cast<std::uint32_t>(subPixel.x + subPixel.y * subPixelSteps)};
        if (const auto it = entries.find(key); it != entries.end())
            return &it->second;
        if (full)
            return nullptr;

        const auto entry = rasterise(device, font, glyph, scale, subPixel);
        return full ? nullptr : &entries.emplace(key, entry).first->second;
    }

    bool GlyphAtlas::allocate(const int width, const int height, juce::Point<int>& position) noexcept
    {
        if (nextX + width > size)
        {
            rowY += rowHeight;
            nextX = rowHeight = 0;
        }
        if (width > size || rowY + height > size)
            return false;
        position = {nextX, rowY};
        nextX += width;
        rowHeight = std::max(rowHeight, height);
        return true;
    }

    GlyphAtlas::Entry GlyphAtlas::rasterise(const webgpu::Device& device, const juce::Font& font,
                                            const std::uint16_t glyph, const float scale,
                                            const juce::Point<int> subPixel)
    {
        const int centre = static_cast<int>(std::ceil(font.getHeight() * scale * 1.5f)) + 4;
        const int side = centre * 2;
        if (!scratch.isValid() || scratch.getWidth() < side)
            scratch = juce::Image(juce::Image::SingleChannel, side, side, true, juce::SoftwareImageType());
        else
            scratch.clear({side, side});

        {
            constexpr float step = 1.0f / static_cast<float>(subPixelSteps);
            const juce::Point<float> origin;
            juce::LowLevelGraphicsSoftwareRenderer renderer(scratch);
            renderer.setFill(juce::Colours::white);
            renderer.setFont(font);
            renderer.drawGlyphs({&glyph, 1}, {&origin, 1},
                                juce::AffineTransform::scale(scale).translated(
                                    static_cast<float>(centre) + static_cast<float>(subPixel.x) * step,
                                    static_cast<float>(centre) + static_cast<float>(subPixel.y) * step));
        }

        const juce::Image::BitmapData bitmap(scratch, 0, 0, side, side, juce::Image::BitmapData::readOnly);
        int left = side, top = side, right = 0, bottom = 0;
        for (int y = 0; y < side; ++y)
        {
            for (int x = 0; x < side; ++x)
            {
                if (*bitmap.getPixelPointer(x, y) == 0)
                    continue;
                left = std::min(left, x);
                right = std::max(right, x + 1);
                top = std::min(top, y);
                bottom = y + 1;
            }
        }
        if (right <= left)
            return {};

        const int width = right - left, height = bottom - top;
        juce::Point<int> position;
        if (!allocate(width, height, position))
        {
            full = true;
            return {};
        }

        pixels.resize(static_cast<size_t>(width * height));
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                pixels[static_cast<size_t>(y * width + x)] = *bitmap.getPixelPointer(left + x, top + y);

        WGPUTexelCopyTextureInfo target = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        target.texture = texture.texture.get();
        target.origin = {static_cast<std::uint32_t>(position.x), static_cast<std::uint32_t>(position.y), 0};
        WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
        layout.bytesPerRow = static_cast<std::uint32_t>(width);
        layout.rowsPerImage = static_cast<std::uint32_t>(height);
        const WGPUExtent3D extent{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
        wgpuQueueWriteTexture(device.getQueue(), &target, pixels.data(), pixels.size(), &layout, &extent);

        return {{position.x, position.y, width, height}, {left - centre, top - centre}};
    }
}
