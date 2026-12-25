#include "GpuEditorSurface.h"

namespace Gpu
{
    // owned by target
    class EditorSurface::Cache final : public juce::CachedComponentImage
    {
    public:
        explicit Cache(EditorSurface& s) : surface(s) {}

        void paint(juce::Graphics&) override {}

        bool invalidateAll() override
        {
            surface.renderer.invalidateAll();
            surface.context.triggerRepaint();
            return true;
        }

        bool invalidate(const juce::Rectangle<int>& area) override
        {
            surface.renderer.invalidate(area);
            surface.context.triggerRepaint();
            return true;
        }

        void releaseResources() override {}

    private:
        EditorSurface& surface;
    };

    bool EditorSurface::isEnabled()
    {
        const auto value = juce::SystemStats::getEnvironmentVariable("LODESTONE_GPU", {});
        if (value.isNotEmpty())
            return value.getIntValue() != 0;
       #if JUCE_WINDOWS || JUCE_MAC
        return true;
       #else
        return false; // juce-webgpu has no native surface here
       #endif
    }

    EditorSurface::EditorSurface(juce::Component& targetComponent)
        : target(targetComponent), watcher(targetComponent, context)
    {
        renderer.onPaint = [this](juce::Graphics& g) { target.paintEntireComponent(g, false); };
        // Context clears requests made while drawing, so ask again from the message loop
        renderer.onNeedsRepaint = [this] { triggerAsyncUpdate(); };

        context.setRenderer(&renderer);
        context.setPresentation(webgpu::Context::Presentation::nativeSurface);
        context.setContinuousRepainting(false);
        context.setMaximumFrameRate(60.0);

        target.setCachedComponentImage(new Cache(*this));
        attached = true;
        context.attachTo(target);
        startTimerHz(2);
    }

    EditorSurface::~EditorSurface()
    {
        cancelPendingUpdate();
        stopTimer();
        context.detach();
        if (attached)
            target.setCachedComponentImage(nullptr);
    }

    void EditorSurface::timerCallback()
    {
        const auto* peer = target.getPeer();
        if (!target.isShowing() || peer == nullptr || peer->isMinimised())
        {
            failures = 0;
            return;
        }

        // HWNDComponent does not follow DPI changes: reattach
        const double scale = peer->getPlatformScaleFactor();
        const bool scaleChanged = platformScale > 0.0 && scale != platformScale;
        platformScale = scale;
        if (scaleChanged)
        {
            context.detach();
            renderer.invalidateAll();
            context.attachTo(target);
            failures = 0;
            return;
        }

        if (context.isActive() && context.isUsingNativeSurface() && renderer.isReady())
            failures = 0;
        else if (++failures >= 2)
            fallBack();
    }

    void EditorSurface::fallBack()
    {
        stopTimer();
        context.detach();
        attached = false;
        target.setCachedComponentImage(nullptr);
        target.repaint();
    }
}
