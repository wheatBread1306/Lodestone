#pragma once

#include "SpectralTypes.h"

namespace KeySnap
{
    struct BinSaturator final
    {
        BinSaturator() = delete;
        static void process(Spectrum& spectrum, float driveDb, BinRange range) noexcept;
    };
}
