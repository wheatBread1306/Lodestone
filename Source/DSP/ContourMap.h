#pragma once

#include "Contour.h"
#include "SpectralTypes.h"

namespace Lodestone
{
    // Per-bin thresholds and drive from the contours. Recomputes only what changed.
    class ContourMap final
    {
    public:
        static constexpr float maxDriveDb = 72.0f;

        void prepare(const FftLayout& layout) noexcept;
        void update(const Contours& contours, float gateDb, float driveDb) noexcept;

        [[nodiscard]] const BinArray& gatePower() const noexcept { return gate; }       // magnitude squared, 0 = off
        [[nodiscard]] const BinArray& compOffset() const noexcept { return comp; }      // dB
        [[nodiscard]] const BinArray& drive() const noexcept { return driveGain; }      // linear

    private:
        void evaluate(const Contour& contour, BinArray& dest) const noexcept;

        int numBins = 0;
        bool stale = true;
        Contours current{};
        float currentGateDb = 0.0f, currentDriveDb = 0.0f;

        BinArray position;      // Contour position of each bin
        BinArray gateOffset, driveOffset;
        BinArray gate, comp, driveGain;
    };
}
