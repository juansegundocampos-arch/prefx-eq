#pragma once
// Reciprocal EQ - filter design.
//
// Every band is a cascade of up to kMaxSections biquads (first-order sections
// are biquads with b2 = a2 = 0). Invertible types (bell, shelves, tilt) are
// always a single minimum-phase section, so swapping numerator and
// denominator gives a stable, exact inverse.
//
// Above fs/8 we use a magnitude-matched design (impulse-invariant poles,
// zeros fitted to the analog magnitude at DC, a mid point and Nyquist) so the
// curve does not "cramp" near Nyquist like a plain bilinear EQ. Below that,
// prewarped bilinear is already essentially identical to the analog curve.
#include "Types.h"
#include <complex>

namespace rq
{
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    // Inverse filter: swap numerator / denominator, normalise by b0.
    Biquad inverse() const noexcept
    {
        Biquad r;
        const double inv = 1.0 / b0;
        r.b0 = inv;            // a0 / b0 with a0 == 1
        r.b1 = a1 * inv;
        r.b2 = a2 * inv;
        r.a1 = b1 * inv;
        r.a2 = b2 * inv;
        return r;
    }

    std::complex<double> response (double w) const noexcept
    {
        const std::complex<double> z1 = std::polar (1.0, -w);
        const std::complex<double> z2 = z1 * z1;
        return (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
    }

    bool operator== (const Biquad& o) const noexcept
    {
        return b0 == o.b0 && b1 == o.b1 && b2 == o.b2 && a1 == o.a1 && a2 == o.a2;
    }
};

struct BandDesign
{
    int numSections = 0;
    std::array<Biquad, kMaxSections> sections {};

    std::complex<double> response (double w) const noexcept
    {
        std::complex<double> h (1.0, 0.0);
        for (int i = 0; i < numSections; ++i)
            h *= sections[(size_t) i].response (w);
        return h;
    }

    double magnitudeDb (double freqHz, double fs) const noexcept;
};

// Design the digital filter for a band. gainDb is the effective gain
// (static + dynamic, already multiplied by any mirror amount).
BandDesign designBand (FilterType type, double freqHz, double gainDb, double q, int slopeIndex,
                       double fs) noexcept;

// Ideal analog magnitude (linear) of a band at a frequency (used for linear phase
// and for tests).
double analogMagnitude (FilterType type, double freqHz, double gainDb, double q, int slopeIndex,
                        double atHz) noexcept;

// Minimum-phase check of a single section (all zeros strictly inside unit circle).
bool isMinimumPhase (const Biquad& b) noexcept;
bool isStable (const Biquad& b) noexcept;

} // namespace rq
