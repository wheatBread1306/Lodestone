#pragma once

#include "GpuResources.h"

#include <array>
#include <unordered_map>
#include <vector>

namespace Gpu
{
    // Glyph coverage atlas (R8), rasterized by JUCE's software renderer. Message thread only.
    class GlyphAtlas final
    {
    public:
        static constexpr int size = 2048;
        static constexpr int subPixelSteps = 4;

        struct Entry final
        {
            juce::Rectangle<int> area;      // empty for blanks
            juce::Point<int> offset;        // from the glyph origin (floored) to the top left
        };

        // Typeface lookup is slow: build once per font change
        struct FontKey final
        {
            std::uint64_t face = 0;
            std::uint32_t height = 0, horizontalScale = 0;
        };
        [[nodiscard]] static FontKey makeFontKey(const juce::Font& font);

        void create(const webgpu::Device& device);
        void release() noexcept;
        void clear() noexcept;

        // subPixel: 0..subPixelSteps-1. nullptr if full, then isFull() is true.
        [[nodiscard]] const Entry* get(const webgpu::Device& device, const juce::Font& font, const FontKey& fontKey,
                                       std::uint16_t glyph, float scale, juce::Point<int> subPixel);

        [[nodiscard]] const Texture2D& getTexture() const noexcept { return texture; }
        [[nodiscard]] bool isFull() const noexcept { return full; }

    private:
        using Key = std::array<std::uint32_t, 7>;
        struct KeyHash final
        {
            size_t operator()(const Key& key) const noexcept;
        };

        [[nodiscard]] Entry rasterise(const webgpu::Device& device, const juce::Font& font, std::uint16_t glyph,
                                      float scale, juce::Point<int> subPixel);
        [[nodiscard]] bool allocate(int width, int height, juce::Point<int>& position) noexcept;

        Texture2D texture;
        std::unordered_map<Key, Entry, KeyHash> entries;
        juce::Image scratch;
        std::vector<std::uint8_t> pixels;
        int nextX = 0, rowY = 0, rowHeight = 0;
        bool full = false;
    };
}
