#pragma once

#include <cmath>
#include <complex>
#include <utility>
#include <vector>

namespace gs
{
// In-place iterative radix-2 FFT. Size must be a power of two.
// The inverse transform is scaled by 1/N, so fft(fft(x), true) == x.
template <typename T>
void fft (std::vector<std::complex<T>>& a, bool inverse)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }

    const double sign = inverse ? 1.0 : -1.0;
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const size_t half = len / 2;
        std::vector<std::complex<T>> tw (half);
        for (size_t k = 0; k < half; ++k)
        {
            const double ang = sign * 2.0 * 3.14159265358979323846 * (double) k / (double) len;
            tw[k] = { (T) std::cos (ang), (T) std::sin (ang) };
        }
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < half; ++k)
            {
                const auto u = a[i + k];
                const auto v = a[i + k + half] * tw[k];
                a[i + k] = u + v;
                a[i + k + half] = u - v;
            }
    }

    if (inverse)
        for (auto& v : a) v /= (T) n;
}

inline size_t nextPow2 (size_t n)
{
    size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}
} // namespace gs
