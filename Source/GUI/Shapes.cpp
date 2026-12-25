#include "Shapes.h"
#include "Gpu/GpuCanvas.h"
#include "Style.h"

#include <Fonts.h>

#include <algorithm>
#include <cmath>

namespace Gui
{
    Typefaces::Typefaces()
        : regular(juce::Typeface::createSystemTypefaceFor(FontData::IBMPlexSansRegular_ttf, static_cast<size_t>(FontData::IBMPlexSansRegular_ttfSize))),
          medium(juce::Typeface::createSystemTypefaceFor(FontData::IBMPlexSansMedium_ttf, static_cast<size_t>(FontData::IBMPlexSansMedium_ttfSize))),
          semiBold(juce::Typeface::createSystemTypefaceFor(FontData::IBMPlexSansSemiBold_ttf, static_cast<size_t>(FontData::IBMPlexSansSemiBold_ttfSize)))
    {
    }

    juce::Font font(const float height, const float scale, const Weight weight)
    {
        const juce::SharedResourcePointer<Typefaces> faces;
        const auto& face = weight == Weight::regular ? faces->regular : weight == Weight::medium ? faces->medium : faces->semiBold;
        return {juce::FontOptions{face}.withPointHeight(height * scale)};
    }

    void fillRounded(juce::Graphics& g, const juce::Rectangle<float> r, float radius)
    {
        if (auto* const canvas = dynamic_cast<Gpu::Canvas*>(&g.getInternalContext()))
        {
            canvas->fillRounded(r, radius);
            return;
        }

        // One rect per pixel row: painting a pixel twice leaves a seam
        radius = std::min(radius, 0.5f * std::min(r.getWidth(), r.getHeight()));
        const float pixels = g.getInternalContext().getPhysicalPixelScaleFactor();
        const int middleTop = static_cast<int>(std::ceil((r.getY() + radius) * pixels));
        const int middleBottom = static_cast<int>(std::floor((r.getBottom() - radius) * pixels));
        const int last = static_cast<int>(std::ceil(r.getBottom() * pixels));
        for (int row = static_cast<int>(std::floor(r.getY() * pixels)); row < last;)
        {
            const int next = row == middleTop && middleBottom > middleTop ? middleBottom : row + 1;
            const float top = std::max(static_cast<float>(row) / pixels, r.getY());
            const float bottom = std::min(static_cast<float>(next) / pixels, r.getBottom());
            const float y = 0.5f * (top + bottom);
            const float away = std::max({r.getY() + radius - y, y - (r.getBottom() - radius), 0.0f});
            const float inset = radius - std::sqrt(std::max(radius * radius - away * away, 0.0f));
            if (bottom > top)
                g.fillRect(r.getX() + inset, top, r.getWidth() - 2.0f * inset, bottom - top);
            row = next;
        }
    }

    void fillCircle(juce::Graphics& g, const juce::Point<float> centre, const float radius)
    {
        fillRounded(g, juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre), radius);
    }

    void fillTaper(juce::Graphics& g, const Taper& t, const juce::Colour colour)
    {
        if (t.right <= t.left)
            return;
        g.setColour(colour);
        if (auto* const canvas = dynamic_cast<Gpu::Canvas*>(&g.getInternalContext()))
        {
            canvas->fillTaper(t);
            return;
        }

        const float pixels = g.getInternalContext().getPhysicalPixelScaleFactor();
        const int last = static_cast<int>(std::ceil(t.right * pixels));
        for (int column = static_cast<int>(std::floor(t.left * pixels)); column < last; column += 2)
        {
            const float x = std::max(static_cast<float>(column) / pixels, t.left);
            const float width = std::min(static_cast<float>(column + 2) / pixels, t.right) - x;
            const float position = (x + 0.5f * width - t.left) / (t.right - t.left);
            const float half = t.leftHalf + (t.rightHalf - t.leftHalf) * position;
            g.setColour(colour.withMultipliedAlpha(t.leftAlpha + (t.rightAlpha - t.leftAlpha) * position));
            g.fillRect(x, t.centreY - half, width, half * 2.0f);
        }
        g.setColour(colour);
    }

    void fillArrow(juce::Graphics& g, const juce::Rectangle<float> r)
    {
        const float step = 1.0f / g.getInternalContext().getPhysicalPixelScaleFactor();
        for (float y = 0.0f; y < r.getHeight(); y += step)
        {
            const float width = r.getWidth() * (1.0f - (y + 0.5f * step) / r.getHeight());
            if (width > 0.0f)
                g.fillRect(r.getCentreX() - 0.5f * width, r.getY() + y, width, step);
        }
    }
}
