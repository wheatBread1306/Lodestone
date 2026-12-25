#pragma once

#include "../DSP/SpectrumFeed.h"
#include "ToneState.h"

#include <vector>

namespace Gui
{
    class ToneLevels final
    {
    public:
        static constexpr float floorDb = -140.0f;

        ToneLevels() { goal.fill(floorDb); current.fill(floorDb); }

        void observe(const KeySnap::SpectrumFrame& frame, KeySnap::Stage stage);
        void advance(float seconds);
        [[nodiscard]] const ToneState::Levels& decibels() const noexcept { return current; }
        [[nodiscard]] bool isMoving() const noexcept { return moving; }

    private:
        std::vector<float> bins;
        ToneState::Levels goal, current;
        float sinceFrame = 0.0f;
        bool moving = false;
    };
}
