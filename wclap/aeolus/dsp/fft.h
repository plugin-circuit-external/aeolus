// Replaces Source/aeolus/dsp/fft.h and fft.cpp, whose origin has no licence.

#pragma once

#include "aeolus/globals.h"
#include "aeolus/simd.h"

#include <array>
#include <cmath>
#include <utility>

AEOLUS_NAMESPACE_BEGIN

namespace dsp {

/** The factors that join two transforms of N / 2 values: exp(-2 pi i k / N) for k < N / 2, real and imaginary part in turn. */
template <unsigned N>
struct FftFactors
{
    alignas(32) inline static const std::array<float, N> table = [] {
        std::array<float, N> t{};

        for (unsigned k = 0; k < N / 2; ++k) {
            const double angle = juce::MathConstants<double>::twoPi * k / N;
            t[2 * k] = (float) std::cos(angle);
            t[2 * k + 1] = (float) -std::sin(angle);
        }

        return t;
    }();
};

/** Fourier transform of N complex values, real and imaginary part in turn, in place. N is a power of two from 8 up. */
template <unsigned N, typename T = float>
struct GFFT
{
    static_assert(N >= 8 && (N & (N - 1)) == 0);

    static void fft(T* data)
    {
        for (unsigned i = 0, j = 0; i < N; ++i) {
            if (j > i) {
                std::swap(data[2 * i], data[2 * j]);
                std::swap(data[2 * i + 1], data[2 * j + 1]);
            }

            // Counts j up from its highest bit
            unsigned bit = N / 2;
            for (; bit != 0 && (j & bit) != 0; bit /= 2)
                j ^= bit;
            j |= bit;
        }

        for (unsigned i = 0; i < 2 * N; i += 8)
            transformFour(data + i);

        join<8>(data);
    }

    /// For real values, followed by as many zeros.
    static void fft_real_padded(T* data) { fft(data); }

private:
    static void transformFour(T* x)
    {
        const T sumRe = x[0] + x[2], sumIm = x[1] + x[3], difRe = x[0] - x[2], difIm = x[1] - x[3];
        const T sumRe2 = x[4] + x[6], sumIm2 = x[5] + x[7];
        const T turnedRe = x[5] - x[7], turnedIm = x[6] - x[4]; // the second difference times -i

        x[0] = sumRe + sumRe2;
        x[1] = sumIm + sumIm2;
        x[2] = difRe + turnedRe;
        x[3] = difIm + turnedIm;
        x[4] = sumRe - sumRe2;
        x[5] = sumIm - sumIm2;
        x[6] = difRe - turnedRe;
        x[7] = difIm - turnedIm;
    }

    template <unsigned Size>
    static void join(T* data)
    {
        for (unsigned i = 0; i < 2 * N; i += 2 * Size)
            simd::fft_step(data + i, FftFactors<Size>::table.data(), Size);

        if constexpr (Size < N)
            join<2 * Size>(data);
    }
};

} // namespace dsp

AEOLUS_NAMESPACE_END
