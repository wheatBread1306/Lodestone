#pragma once

#include "../Shapes.h"
#include "GpuRenderer.h"

namespace Gpu
{
    /**
     * Records juce::Graphics calls for Gpu::Renderer. One per frame, does not touch the GPU.
     *
     * Supports rects, rounded rects, tapers, solid colours, text and the Tone graph; translation and scale only.
     * Paths, images, gradients and layers assert.
     */
    class Canvas final : public juce::LowLevelGraphicsContext
    {
    public:
        // clip in physical pixels, scale = physical / logical
        Canvas(Renderer& destination, const juce::RectangleList<int>& clip, float scale);

        // Extensions, reached with dynamic_cast
        void drawTone(juce::Rectangle<int> area, const Gui::ToneState& toneState);
        void fillRounded(juce::Rectangle<float> r, float radius);
        void fillTaper(const Gui::Taper& taper);

        bool isVectorDevice() const override { return false; }
        void setOrigin(juce::Point<int> origin) override;
        void addTransform(const juce::AffineTransform& t) override;
        float getPhysicalPixelScaleFactor() const override { return state().transform.mat00; }

        bool clipToRectangle(const juce::Rectangle<int>& r) override;
        bool clipToRectangleList(const juce::RectangleList<int>& list) override;
        void excludeClipRectangle(const juce::Rectangle<int>& r) override;
        bool clipRegionIntersects(const juce::Rectangle<int>& r) override;
        juce::Rectangle<int> getClipBounds() const override;
        bool isClipEmpty() const override { return state().clip.isEmpty(); }

        void saveState() override { stack.push_back(stack.back()); }
        void restoreState() override;

        void setFill(const juce::FillType& fill) override;
        void setOpacity(const float opacity) override { state().colour = state().colour.withAlpha(opacity); }
        void setImageBlendMode(juce::BlendMode) override {}
        void setInterpolationQuality(juce::Graphics::ResamplingQuality) override {}

        void fillRect(const juce::Rectangle<int>& r, bool replaceExistingContents) override;
        void fillRect(const juce::Rectangle<float>& r) override;
        void fillRectList(const juce::RectangleList<float>& list) override;

        void setFont(const juce::Font& font) override;
        const juce::Font& getFont() override { return state().font; }
        void drawGlyphs(juce::Span<const std::uint16_t> glyphs, juce::Span<const juce::Point<float>> positions,
                        const juce::AffineTransform& t) override;

        std::unique_ptr<juce::ImageType> getPreferredImageTypeForTemporaryImages() const override;
        std::uint64_t getFrameId() const override { return frameId; }

        // Unsupported
        void clipToPath(const juce::Path&, const juce::AffineTransform&) override { jassertfalse; }
        void clipToImageAlpha(const juce::Image&, const juce::AffineTransform&) override { jassertfalse; }
        void fillPath(const juce::Path&, const juce::AffineTransform&) override { jassertfalse; }
        void drawImage(const juce::Image&, const juce::AffineTransform&) override { jassertfalse; }
        void drawLine(const juce::Line<float>&) override { jassertfalse; }
        void beginTransparencyLayer(float) override { jassertfalse; }
        void endTransparencyLayer() override { jassertfalse; }

    private:
        struct State final
        {
            juce::AffineTransform transform;    // logical -> physical
            juce::RectangleList<int> clip;      // physical
            juce::Colour colour;
            juce::Font font{juce::FontOptions{}};
            GlyphAtlas::FontKey fontKey;
            bool fontKeyValid = false;
        };

        [[nodiscard]] State& state() noexcept { return stack.back(); }
        [[nodiscard]] const State& state() const noexcept { return stack.back(); }

        // Same rounding for clips and fills, so neighbours leave no gap
        [[nodiscard]] juce::Rectangle<int> toPixels(juce::Rectangle<int> r) const;
        void emit(Instance instance, juce::Rectangle<float> pixels);

        Renderer& renderer;
        std::vector<State> stack;
        std::uint64_t frameId;
    };
}
