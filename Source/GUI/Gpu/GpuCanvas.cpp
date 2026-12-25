#include "GpuCanvas.h"

#include <cmath>

namespace Gpu
{
    namespace
    {
        [[nodiscard]] std::array<float, 4> edges(const juce::Rectangle<float> r) noexcept
        {
            return {r.getX(), r.getY(), r.getRight(), r.getBottom()};
        }
    }

    Canvas::Canvas(Renderer& destination, const juce::RectangleList<int>& clip, const float scale)
        : renderer(destination)
    {
        static std::uint64_t counter = 0;
        frameId = ++counter;
        stack.push_back({.transform = juce::AffineTransform::scale(scale), .clip = clip, .colour = {}, .fontKey = {}});
    }

    void Canvas::setOrigin(const juce::Point<int> origin)
    {
        addTransform(juce::AffineTransform::translation(origin.toFloat()));
    }

    void Canvas::addTransform(const juce::AffineTransform& t)
    {
        auto& current = state().transform;
        current = t.followedBy(current);
        jassert(current.mat01 == 0.0f && current.mat10 == 0.0f);
    }

    juce::Rectangle<int> Canvas::toPixels(const juce::Rectangle<int> r) const
    {
        return r.toFloat().transformedBy(state().transform).toNearestIntEdges();
    }

    bool Canvas::clipToRectangle(const juce::Rectangle<int>& r)
    {
        return state().clip.clipTo(toPixels(r));
    }

    bool Canvas::clipToRectangleList(const juce::RectangleList<int>& list)
    {
        juce::RectangleList<int> pixels;
        for (const auto& r : list)
            pixels.add(toPixels(r));
        return state().clip.clipTo(pixels);
    }

    void Canvas::excludeClipRectangle(const juce::Rectangle<int>& r) { state().clip.subtract(toPixels(r)); }

    bool Canvas::clipRegionIntersects(const juce::Rectangle<int>& r)
    {
        return state().clip.intersectsRectangle(toPixels(r));
    }

    juce::Rectangle<int> Canvas::getClipBounds() const
    {
        return state().clip.getBounds().toFloat().transformedBy(state().transform.inverted())
                      .getSmallestIntegerContainer();
    }

    void Canvas::restoreState()
    {
        jassert(stack.size() > 1);
        if (stack.size() > 1)
            stack.pop_back();
    }

    void Canvas::setFill(const juce::FillType& fill)
    {
        jassert(fill.isColour());
        state().colour = fill.colour;
    }

    void Canvas::emit(Instance instance, const juce::Rectangle<float> pixels)
    {
        const auto& s = state();
        const float alpha = s.colour.getFloatAlpha();
        if (alpha <= 0.0f || pixels.isEmpty())
            return;

        instance.rect = edges(pixels);
        instance.colour = {s.colour.getFloatRed() * alpha, s.colour.getFloatGreen() * alpha,
                           s.colour.getFloatBlue() * alpha, alpha};
        for (const auto& r : s.clip)
        {
            instance.clip = edges(r.toFloat());
            if (r.toFloat().intersects(pixels))
                renderer.add(instance);
        }
    }

    void Canvas::fillRect(const juce::Rectangle<int>& r, bool) { fillRect(r.toFloat()); }

    void Canvas::fillRect(const juce::Rectangle<float>& r) { emit({}, r.transformedBy(state().transform)); }

    void Canvas::fillRectList(const juce::RectangleList<float>& list)
    {
        for (const auto& r : list)
            fillRect(r);
    }

    void Canvas::fillRounded(const juce::Rectangle<float> r, const float radius)
    {
        emit({.data = {radius * getPhysicalPixelScaleFactor()}, .kind = Instance::Kind::rounded},
             r.transformedBy(state().transform));
    }

    void Canvas::fillTaper(const Gui::Taper& t)
    {
        const float scale = getPhysicalPixelScaleFactor();
        emit({.data = {t.leftHalf * scale, t.rightHalf * scale, t.leftAlpha, t.rightAlpha}, .kind = Instance::Kind::taper},
             t.bounds().transformedBy(state().transform));
    }

    void Canvas::drawTone(const juce::Rectangle<int> area, const Gui::ToneState& toneState)
    {
        ToneJob job{
            .state = &toneState,
            .area = toPixels(area),
            .scale = getPhysicalPixelScaleFactor(),
            .scissors = {}
        };
        for (const auto& r : state().clip)
            if (const auto visible = r.getIntersection(job.area); !visible.isEmpty())
                job.scissors.push_back(visible);
        if (!job.scissors.empty())
            renderer.addTone(std::move(job));
    }

    void Canvas::setFont(const juce::Font& font)
    {
        state().font = font;
        state().fontKeyValid = false;
    }

    void Canvas::drawGlyphs(const juce::Span<const std::uint16_t> glyphs,
                            const juce::Span<const juce::Point<float>> positions, const juce::AffineTransform& t)
    {
        auto& s = state();
        if (!s.fontKeyValid)
        {
            s.fontKey = GlyphAtlas::makeFontKey(s.font);
            s.fontKeyValid = true;
        }

        const auto full = t.followedBy(s.transform);
        jassert(full.mat01 == 0.0f && full.mat10 == 0.0f);
        constexpr auto steps = static_cast<float>(GlyphAtlas::subPixelSteps);
        for (size_t i = 0; i < glyphs.size(); ++i)
        {
            const auto p = positions[i].transformedBy(full);
            const float quarterX = std::floor(p.x * steps + 0.5f), quarterY = std::floor(p.y * steps + 0.5f);
            const float x = std::floor(quarterX / steps), y = std::floor(quarterY / steps);
            const juce::Point<int> subPixel{static_cast<int>(quarterX - x * steps),
                                            static_cast<int>(quarterY - y * steps)};

            const auto* entry = renderer.glyph(s.font, s.fontKey, glyphs[i], full.mat00, subPixel);
            if (entry == nullptr || entry->area.isEmpty())
                continue;
            emit({.data = {static_cast<float>(entry->area.getX()), static_cast<float>(entry->area.getY())},
                  .kind = Instance::Kind::glyph},
                 entry->area.withPosition(entry->offset).toFloat().translated(x, y));
        }
    }

    std::unique_ptr<juce::ImageType> Canvas::getPreferredImageTypeForTemporaryImages() const
    {
        return std::make_unique<juce::SoftwareImageType>();
    }
}
