#pragma once
#include <algorithm>
#include <cmath>
#include <bit>
#include <cstdint>
#include <limits>
#include <type_traits>

#if defined(_MSC_VER)
// MSVC or clang-cl in MSVC mode
#define FORCE_INLINE __forceinline
#elif defined(__clang__)
// Clang native
#define FORCE_INLINE [[clang::always_inline]] inline
#endif

struct ApproxMath final
{
    ApproxMath() = delete;

private:
    template <class T>
        requires std::is_floating_point_v<T>
    FORCE_INLINE static constexpr T absImpl(const T val) noexcept
    {
        if consteval
        {
            // std::signbit is not constexpr everywhere
            return signBitImpl(val) ? -val : val;
        }
        return std::abs(val);
    }

    template <class T>
        requires std::is_floating_point_v<T>
    FORCE_INLINE static constexpr bool signBitImpl(const T val) noexcept
    {
        if constexpr (sizeof(T) == 4)
            return (std::bit_cast<uint32_t>(val) >> 31) != 0;
        else
            return (std::bit_cast<uint64_t>(val) >> 63) != 0;
    }

    // std::copysign, constexpr and vectorizable
    FORCE_INLINE static constexpr float copySignImpl(const float mag, const float sgn) noexcept
    {
        return std::bit_cast<float>((std::bit_cast<uint32_t>(mag) & 0x7FFFFFFFu)
                                    | (std::bit_cast<uint32_t>(sgn) & 0x80000000u));
    }

    template <class T>
        requires std::is_floating_point_v<T>
    FORCE_INLINE static constexpr T floorImpl(const T val) noexcept
    {
        if consteval
        {
            if (val == static_cast<T>(0))
            {
                return val;
            }

            if (val != val || val == std::numeric_limits<T>::infinity() || val == -std::numeric_limits<T>::infinity())
            {
                return val;
            }

            constexpr T max_exact = static_cast<T>(1ULL << std::numeric_limits<T>::digits);
            if (val >= max_exact || val <= -max_exact)
            {
                return val;
            }

            auto ival = static_cast<int64_t>(val);
            auto fval = static_cast<T>(ival);

            if (val >= 0 || val == fval)
            {
                return fval;
            }
            return fval - static_cast<T>(1);
        }
        return std::floor(val);
    }

public:
    // constexpr std::floor
    FORCE_INLINE static constexpr float floor(const float x) noexcept
    {
        return floorImpl(x);
    }

    FORCE_INLINE static constexpr float fast_osc_exp2(float const x) noexcept
    {
        const float i = floorImpl(x);
        const float f = x - i;

        const float r = 1.0000000f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f *
            0.0013333f))));

        const auto exponentBits = static_cast<uint32_t>(static_cast<int32_t>(i)) * (1u << 23);
        return std::bit_cast<float>(std::bit_cast<uint32_t>(r) + exponentBits);
    }

    // x > 0
    FORCE_INLINE static constexpr float fast_log2(float const x) noexcept
    {
        return precise_log2(x);
    }

    FORCE_INLINE static constexpr float fast_exp(float const x) noexcept
    {
        constexpr float LOG2_E = 1.4426950408889634f;
        return fast_osc_exp2(x * LOG2_E);
    }

    FORCE_INLINE static constexpr float fast_log(float const x) noexcept
    {
        return fast_log2(x) * 0.6931471805599453f;
    }

    FORCE_INLINE static constexpr float fastDecibelsToGain(const float decibels) noexcept
    {
        if (decibels <= -100.0f) return 0.0f;

        return fast_osc_exp2(decibels * 0.166096404744368f);
    }

    template <bool isMinusCheckNeeded = true>
    FORCE_INLINE static constexpr float fast_pow(const float x, const float y) noexcept
    {
        if constexpr (isMinusCheckNeeded)
        {
            const auto isOK = (x > 0.0f);
            const auto clamped = std::max(0.00000001f,x);
            return fast_osc_exp2(y * fast_log2(clamped)) * isOK;
        }else
        {
            return fast_osc_exp2(y * fast_log2(x));
        }
    }

    FORCE_INLINE static constexpr float fastSin_cycle_0to1(const float x) noexcept
    {
        const float t = x - 0.5f;
        const float abs_t = absImpl(t);
        const float r = 0.25f - absImpl(abs_t - 0.25f);
        const float r2 = r * r;

        constexpr float N0 =  6.283185307f;   // 2π
        constexpr float N1 = -33.19854446f;
        constexpr float N2 =  32.44212370f;

        constexpr float D1 =  1.29601358f;
        constexpr float D2 =  0.70280844f;

        const float num = (N2 * r2 + N1) * r2 + N0;
        const float den = (D2 * r2 + D1) * r2 + 1.0f;

        const float p = (num / den) * r;

        return copySignImpl(p, t);
    }

    FORCE_INLINE static constexpr float fastCos_cycle_0to1(const float x) noexcept
    {
        const float d = 0.25f - absImpl(x - 0.5f);
        const float r = absImpl(d);
        const float r2 = r * r;

        constexpr float N0 =  6.283185307f;
        constexpr float N1 = -33.19854446f;
        constexpr float N2 =  32.44212370f;

        constexpr float D1 =  1.29601358f;
        constexpr float D2 =  0.70280844f;

        const float num = (N2 * r2 + N1) * r2 + N0;
        const float den = (D2 * r2 + D1) * r2 + 1.0f;

        const float p = (num / den) * r;

        return copySignImpl(p, d);
    }

    // ---- High precision, for coefficients. Branchless and vectorizable. ----

    // 2^x, relative error ~2e-7. Cephes exp2f coefficients.
    FORCE_INLINE static constexpr float precise_exp2(const float x) noexcept
    {
        const float cx = std::clamp(x, -125.0f, 127.0f);
        const float i = floorImpl(cx + 0.5f);
        const float f = cx - i;

        const float p = 1.0f + f * (6.931472028550421e-1f + f * (2.402264791363012e-1f + f * (5.550332471162809e-2f
            + f * (9.618437357674640e-3f + f * (1.339887440266574e-3f + f * 1.535336188319500e-4f)))));

        const auto exponentBits = static_cast<uint32_t>(static_cast<int32_t>(i)) * (1u << 23);
        return std::bit_cast<float>(std::bit_cast<uint32_t>(p) + exponentBits);
    }

    // e^x
    FORCE_INLINE static constexpr float precise_exp(const float x) noexcept
    {
        constexpr float LOG2_E = 1.4426950408889634f;
        return precise_exp2(x * LOG2_E);
    }

    // log2(x), x > 0 and normalized, absolute error ~1e-7
    FORCE_INLINE static constexpr float precise_log2(const float x) noexcept
    {
        const auto bits = std::bit_cast<uint32_t>(x);
        float e = static_cast<float>(static_cast<int32_t>(bits >> 23) - 127);
        float m = std::bit_cast<float>((bits & 0x007FFFFFu) | 0x3F800000u); // [1, 2)

        // mantissa to [sqrt(1/2), sqrt(2))
        const bool high = m > 1.41421356f;
        m = high ? m * 0.5f : m;
        e = high ? e + 1.0f : e;

        // log2(m) = (2 / ln2) * atanh(z), z = (m - 1) / (m + 1), |z| <= 0.1716
        const float z = (m - 1.0f) / (m + 1.0f);
        const float z2 = z * z;
        const float series = z * (1.0f + z2 * (3.3333333e-1f + z2 * (2.0e-1f + z2 * (1.4285714e-1f
            + z2 * 1.1111111e-1f))));
        return e + 2.8853900817779268f * series;
    }

    // 20 * log10(gain), gain > 0
    FORCE_INLINE static constexpr float fastGainToDecibels(const float gain) noexcept
    {
        return 6.020599913279624f * precise_log2(gain);
    }

    // 10 * log10(power), power > 0
    FORCE_INLINE static constexpr float fastPowerToDecibels(const float power) noexcept
    {
        return 3.010299956639812f * precise_log2(power);
    }

    // sin(2 pi x), relative error ~1e-7, x in cycles
    FORCE_INLINE static constexpr float precise_sin_cycle(const float x) noexcept
    {
        // Wrap to [-1/2, 1/2), then fold to [-1/4, 1/4]
        float t = x - floorImpl(x + 0.5f);
        const float h = copySignImpl(0.5f, t);
        t = absImpl(t) > 0.25f ? h - t : t;

        // Taylor, 13th order, error ~7e-10
        const float th = t * 6.283185307179586f;
        const float s = th * th;
        return th * (1.0f + s * (-1.6666667e-1f + s * (8.3333333e-3f + s * (-1.9841270e-4f
            + s * (2.7557319e-6f + s * (-2.5052108e-8f + s * 1.6059044e-10f))))));
    }

    // cos(2 pi x), x in cycles
    FORCE_INLINE static constexpr float precise_cos_cycle(const float x) noexcept
    {
        return precise_sin_cycle(x + 0.25f);
    }

    // atan2(y, x), absolute error ~2e-6 rad, 0 at (0, 0)
    FORCE_INLINE static constexpr float fast_atan2(const float y, const float x) noexcept
    {
        const float ax = absImpl(x);
        const float ay = absImpl(y);
        const float a = std::min(ax, ay) / std::max(std::max(ax, ay), 1.0e-30f);
        const float s = a * a;

        float r = a * (0.99997726f + s * (-0.33262347f + s * (0.19354346f + s * (-0.11643287f
            + s * (0.05265332f + s * -0.01172120f)))));
        r = ay > ax ? 1.5707963267948966f - r : r;
        r = x < 0.0f ? 3.141592653589793f - r : r;
        return copySignImpl(r, y);
    }

    FORCE_INLINE static constexpr float fastSin_minimal(const float x) noexcept
    {
        const float t = x * 2.0f - 1.0f;
        return -4.0f * t * (1.0f - absImpl(t));
    }

    FORCE_INLINE static constexpr float fastCos_minimal(const float x) noexcept
    {
        const float t = absImpl(x * 2.0f - 1.0f) - 0.5f;
        return 4.0f * t * (1.0f - absImpl(t));
    }
};
