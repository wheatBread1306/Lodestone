#pragma once

#include "SpectralTypes.h"

namespace KeySnap
{
    /**
     * Complex FFT, 4096 / 8192 / 16384 points. Radix-4 Stockham, plus one radix-2 stage for 8192.
     * Allocates nothing.
     */
    class Fft final
    {
    public:
        struct alignas(32) Buffer final
        {
            std::array<float, static_cast<size_t>(maxFftSize)> re{}, im{};
        };

        // Not real-time safe
        void prepare(int order) noexcept;

        // Unnormalized, in place
        void forward(Buffer& data) noexcept;

        // Unnormalized, in place
        void inverse(Buffer& data) noexcept;

    private:
        int fftOrder = 0;
        Buffer twiddles;
        Buffer scratch;
    };
}
