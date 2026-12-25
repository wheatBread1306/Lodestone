#include "Fft.h"

#include "../Util/ApproxMath.h"

#include <algorithm>

namespace Lodestone
{
    namespace
    {
        struct Outputs final
        {
            float r0, i0, r1, i1, r2, i2, r3, i3;
        };

        FORCE_INLINE Outputs butterfly(const float ar, const float ai, const float br, const float bi,
                                       const float cr, const float ci, const float dr, const float di) noexcept
        {
            const float sumR = ar + cr, sumI = ai + ci, difR = ar - cr, difI = ai - ci;
            const float oddR = br + dr, oddI = bi + di;
            const float rotR = bi - di, rotI = dr - br;     // -j(b - d)
            return {sumR + oddR, sumI + oddI, difR + rotR, difI + rotI,
                    sumR - oddR, sumI - oddI, difR - rotR, difI - rotI};
        }

        // First stage (stride 1), vectorized over p
        void firstStage(const int size, const float* const __restrict xr, const float* const __restrict xi,
                        float* const __restrict yr, float* const __restrict yi,
                        const float* const __restrict wr, const float* const __restrict wi) noexcept
        {
            const int m = size / 4;
            for (int p = 0; p < m; ++p)
            {
                const Outputs o = butterfly(xr[p], xi[p], xr[p + m], xi[p + m],
                                            xr[p + 2 * m], xi[p + 2 * m], xr[p + 3 * m], xi[p + 3 * m]);
                yr[4 * p] = o.r0;
                yi[4 * p] = o.i0;
                yr[4 * p + 1] = o.r1 * wr[p] - o.i1 * wi[p];
                yi[4 * p + 1] = o.r1 * wi[p] + o.i1 * wr[p];
                yr[4 * p + 2] = o.r2 * wr[p + m] - o.i2 * wi[p + m];
                yi[4 * p + 2] = o.r2 * wi[p + m] + o.i2 * wr[p + m];
                yr[4 * p + 3] = o.r3 * wr[p + 2 * m] - o.i3 * wi[p + 2 * m];
                yi[4 * p + 3] = o.r3 * wi[p + 2 * m] + o.i3 * wr[p + 2 * m];
            }
        }

        // Second stage (stride 4): 8 values at a time over two p.
        // Its twiddles are stored repeated 4 times.
        void secondStage(const int size, const float* const __restrict xr, const float* const __restrict xi,
                         float* const __restrict yr, float* const __restrict yi,
                         const float* const __restrict wr, const float* const __restrict wi) noexcept
        {
            const int m = size;     // input spacing = stride * (size / 4)
            for (int start = 0; start < m; start += 8)
            {
                const float* const __restrict ar = xr + start;
                const float* const __restrict ai = xi + start;
                const float* const __restrict ur = wr + start;
                const float* const __restrict ui = wi + start;
                alignas(32) float tr[4][8], ti[4][8];
                for (int i = 0; i < 8; ++i)
                {
                    const Outputs o = butterfly(ar[i], ai[i], ar[i + m], ai[i + m],
                                                ar[i + 2 * m], ai[i + 2 * m], ar[i + 3 * m], ai[i + 3 * m]);
                    tr[0][i] = o.r0;
                    ti[0][i] = o.i0;
                    tr[1][i] = o.r1 * ur[i] - o.i1 * ui[i];
                    ti[1][i] = o.r1 * ui[i] + o.i1 * ur[i];
                    tr[2][i] = o.r2 * ur[i + m] - o.i2 * ui[i + m];
                    ti[2][i] = o.r2 * ui[i + m] + o.i2 * ur[i + m];
                    tr[3][i] = o.r3 * ur[i + 2 * m] - o.i3 * ui[i + 2 * m];
                    ti[3][i] = o.r3 * ui[i + 2 * m] + o.i3 * ur[i + 2 * m];
                }

                float* const __restrict br = yr + 4 * start;
                float* const __restrict bi = yi + 4 * start;
                for (int r = 0; r < 4; ++r)
                    for (int q = 0; q < 4; ++q)
                    {
                        br[4 * r + q] = tr[r][q];
                        bi[4 * r + q] = ti[r][q];
                        br[16 + 4 * r + q] = tr[r][4 + q];
                        bi[16 + 4 * r + q] = ti[r][4 + q];
                    }
            }
        }

        FORCE_INLINE void strideLoop(const int stride, const int m,
                                     const float* const __restrict xr, const float* const __restrict xi,
                                     float* const __restrict yr, float* const __restrict yi,
                                     const float w1r, const float w1i, const float w2r, const float w2i,
                                     const float w3r, const float w3i) noexcept
        {
            const int in = stride * m;
            for (int q = 0; q < stride; ++q)
            {
                const Outputs o = butterfly(xr[q], xi[q], xr[q + in], xi[q + in],
                                            xr[q + 2 * in], xi[q + 2 * in], xr[q + 3 * in], xi[q + 3 * in]);
                yr[q] = o.r0;
                yi[q] = o.i0;
                yr[q + stride] = o.r1 * w1r - o.i1 * w1i;
                yi[q + stride] = o.r1 * w1i + o.i1 * w1r;
                yr[q + 2 * stride] = o.r2 * w2r - o.i2 * w2i;
                yi[q + 2 * stride] = o.r2 * w2i + o.i2 * w2r;
                yr[q + 3 * stride] = o.r3 * w3r - o.i3 * w3i;
                yi[q + 3 * stride] = o.r3 * w3i + o.i3 * w3r;
            }
        }

        // Stages with stride >= 16, vectorized over q
        void middleStage(const int size, const int stride,
                         const float* const __restrict xr, const float* const __restrict xi,
                         float* const __restrict yr, float* const __restrict yi,
                         const float* const __restrict wr, const float* const __restrict wi) noexcept
        {
            const int m = size / 4;
            for (int p = 0; p < m; ++p)
                strideLoop(stride, m, xr + stride * p, xi + stride * p, yr + 4 * stride * p, yi + 4 * stride * p,
                           wr[p], wi[p], wr[p + m], wi[p + m], wr[p + 2 * m], wi[p + 2 * m]);
        }

        // All twiddles are 1 in the last stage
        void lastStage(const int m, const float* const __restrict xr, const float* const __restrict xi,
                       float* const __restrict yr, float* const __restrict yi) noexcept
        {
            for (int q = 0; q < m; ++q)
            {
                const Outputs o = butterfly(xr[q], xi[q], xr[q + m], xi[q + m],
                                            xr[q + 2 * m], xi[q + 2 * m], xr[q + 3 * m], xi[q + 3 * m]);
                yr[q] = o.r0;
                yi[q] = o.i0;
                yr[q + m] = o.r1;
                yi[q + m] = o.i1;
                yr[q + 2 * m] = o.r2;
                yi[q + 2 * m] = o.i2;
                yr[q + 3 * m] = o.r3;
                yi[q + 3 * m] = o.i3;
            }
        }

        // Same read and write indices, so in-place is safe
        void lastStageInPlace(const int m, float* const __restrict r, float* const __restrict i) noexcept
        {
            float* const __restrict r1 = r + m;
            float* const __restrict r2 = r + 2 * m;
            float* const __restrict r3 = r + 3 * m;
            float* const __restrict i1 = i + m;
            float* const __restrict i2 = i + 2 * m;
            float* const __restrict i3 = i + 3 * m;
            for (int q = 0; q < m; ++q)
            {
                const Outputs o = butterfly(r[q], i[q], r1[q], i1[q], r2[q], i2[q], r3[q], i3[q]);
                r[q] = o.r0;
                i[q] = o.i0;
                r1[q] = o.r1;
                i1[q] = o.i1;
                r2[q] = o.r2;
                i2[q] = o.i2;
                r3[q] = o.r3;
                i3[q] = o.i3;
            }
        }

        void lastStageRadix2(const int m, float* const __restrict r, float* const __restrict i) noexcept
        {
            float* const __restrict r1 = r + m;
            float* const __restrict i1 = i + m;
            for (int q = 0; q < m; ++q)
            {
                const float ar = r[q], ai = i[q], br = r1[q], bi = i1[q];
                r[q] = ar + br;
                i[q] = ai + bi;
                r1[q] = ar - br;
                i1[q] = ai - bi;
            }
        }

        void transform(const int order, float* const __restrict dataR, float* const __restrict dataI,
                       float* const __restrict scratchR, float* const __restrict scratchI,
                       const float* const __restrict wr, const float* const __restrict wi) noexcept
        {
            const int size = 1 << order;
            firstStage(size, dataR, dataI, scratchR, scratchI, wr, wi);
            int offset = 3 * (size / 4);
            int n = size / 4;
            secondStage(n, scratchR, scratchI, dataR, dataI, wr + offset, wi + offset);
            offset += 3 * n;
            n /= 4;

            for (int stride = 16; n >= 32; stride *= 16)
            {
                middleStage(n, stride, dataR, dataI, scratchR, scratchI, wr + offset, wi + offset);
                offset += 3 * (n / 4);
                n /= 4;
                middleStage(n, stride * 4, scratchR, scratchI, dataR, dataI, wr + offset, wi + offset);
                offset += 3 * (n / 4);
                n /= 4;
            }

            // Pick the stages so the result always ends in data
            if (n == 16)        // 4096
            {
                middleStage(n, size / 16, dataR, dataI, scratchR, scratchI, wr + offset, wi + offset);
                lastStage(size / 4, scratchR, scratchI, dataR, dataI);
            }
            else if (n == 4)    // 16384
                lastStageInPlace(size / 4, dataR, dataI);
            else                // 8192
                lastStageRadix2(size / 2, dataR, dataI);
        }
    }

    void Fft::prepare(const int order) noexcept
    {
        fftOrder = order;
        float* const __restrict wr = twiddles.re.data();
        float* const __restrict wi = twiddles.im.data();

        // w^p, w^2p, w^3p per stage, w = e^{-j2pi/n}
        const int size = 1 << order;
        int offset = 0;
        for (int n = size; n >= 8; n /= 4)
        {
            const int copies = n == size / 4 ? 4 : 1;
            const int m = n / 4;
            const float scale = 1.0f / static_cast<float>(n);
            for (int power = 1; power <= 3; ++power)
            {
                for (int p = 0; p < m; ++p)
                {
                    const float cycles = static_cast<float>(power * p) * scale;
                    std::fill_n(wr + offset, copies, ApproxMath::precise_cos_cycle(cycles));
                    std::fill_n(wi + offset, copies, -ApproxMath::precise_sin_cycle(cycles));
                    offset += copies;
                }
            }
        }
    }

    void Fft::forward(Buffer& data) noexcept
    {
        transform(fftOrder, data.re.data(), data.im.data(), scratch.re.data(), scratch.im.data(),
                  twiddles.re.data(), twiddles.im.data());
    }

    // Inverse = forward with re and im swapped
    void Fft::inverse(Buffer& data) noexcept
    {
        transform(fftOrder, data.im.data(), data.re.data(), scratch.im.data(), scratch.re.data(),
                  twiddles.re.data(), twiddles.im.data());
    }
}
