#pragma once

#include "SpectralTypes.h"

namespace Lodestone
{
    // Order is saved in parameters: append only
    enum class SaturatorShape { soft, tanh, hard, linear, sine };

    // Magnitude x -> f(drive * x) * level. A negative result flips the bin's phase.
    struct BinSaturator final
    {
        BinSaturator() = delete;
        static void process(Spectrum& spectrum, const BinArray& drive, SaturatorShape shape, float levelDb,
                            BinRange range) noexcept;

        [[nodiscard]] static float shape(float u, SaturatorShape shape) noexcept;
    };
}
