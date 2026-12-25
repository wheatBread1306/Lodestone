#pragma once

#include "GpuRenderer.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace Gpu
{
    /**
     * Draws the whole editor into one WebGPU surface. Message thread only. Destroy before target.
     *
     * Installed as target's CachedComponentImage, so paint() is unchanged and only its destination differs.
     * Removes itself and leaves painting to JUCE if WebGPU is unavailable.
     */
    class EditorSurface final : private juce::Timer, private juce::AsyncUpdater
    {
    public:
        explicit EditorSurface(juce::Component& targetComponent);
        ~EditorSurface() override;

        // LODESTONE_GPU: 0 = off, 1 = on. Unset: Windows and macOS.
        [[nodiscard]] static bool isEnabled();

    private:
        class Cache;

        // The child window can resize later without telling webgpu::Context
        struct Watcher final : juce::ComponentMovementWatcher
        {
            Watcher(juce::Component& c, webgpu::Context& ctx) : juce::ComponentMovementWatcher(&c), context(ctx) {}
            using juce::ComponentMovementWatcher::componentMovedOrResized;
            using juce::ComponentMovementWatcher::componentVisibilityChanged;
            void componentMovedOrResized(bool, bool) override { context.triggerRepaint(); }
            void componentPeerChanged() override { context.triggerRepaint(); }
            void componentVisibilityChanged() override {}
            webgpu::Context& context;
        };

        void timerCallback() override;
        void handleAsyncUpdate() override { context.triggerRepaint(); }
        void fallBack();

        juce::Component& target;
        Renderer renderer;
        webgpu::Context context;
        Watcher watcher;
        bool attached = false;
        int failures = 0;
        double platformScale = 0.0;     // 0 = unknown

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EditorSurface)
    };
}
