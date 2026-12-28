#pragma once
#include <array>
#include <complex>
#include <numbers>
#include <utility>

namespace dj::wave::spectrum
{
inline constexpr std::size_t kWindow = 4096;
using Spectrum = std::array<std::complex<double>, kWindow>;

// Offline radix-2 transform. Sample sparse windows across the whole track.
template <std::size_t Size> void transform(std::array<std::complex<double>, Size> &spectrum)
{
    static_assert(Size > 1 && (Size & (Size - 1)) == 0);
    for (std::size_t i = 1, j = 0; i < Size; ++i)
    {
        auto bit = Size / 2;
        while (j & bit)
        {
            j ^= bit;
            bit >>= 1;
        }
        j ^= bit;
        if (i < j)
            std::swap(spectrum[i], spectrum[j]);
    }
    for (std::size_t length = 2; length <= Size; length *= 2)
    {
        const auto step = std::polar(1., -2. * std::numbers::pi / static_cast<double>(length));
        for (std::size_t begin = 0; begin < Size; begin += length)
        {
            std::complex<double> factor{1., 0.};
            for (std::size_t i = begin; i < begin + length / 2; ++i)
            {
                const auto odd = factor * spectrum[i + length / 2];
                spectrum[i + length / 2] = spectrum[i] - odd;
                spectrum[i] += odd;
                factor *= step;
            }
        }
    }
}

} // namespace dj::wave::spectrum
