#include "FilterDesign.h"
#include <algorithm>
#include <cmath>

namespace rq
{
namespace
{
using cd = std::complex<double>;

// Analog section in normalised s (s / w0). First-order sections have n2 = d2 = 0.
struct Analog
{
    double n2 = 0, n1 = 0, n0 = 1, d2 = 0, d1 = 0, d0 = 1;

    bool firstOrder() const noexcept { return d2 == 0.0; }

    cd eval (cd s) const noexcept { return (n2 * s * s + n1 * s + n0) / (d2 * s * s + d1 * s + d0); }
    double mag2 (double wNorm) const noexcept { return std::norm (eval (cd (0.0, wNorm))); }
};

struct AnalogCascade
{
    int num = 0;
    std::array<Analog, kMaxSections> s {};
    void add (const Analog& a) noexcept
    {
        if (num < kMaxSections)
            s[(size_t) num++] = a;
    }
};

inline bool finite (const Biquad& b) noexcept
{
    return std::isfinite (b.b0) && std::isfinite (b.b1) && std::isfinite (b.b2) && std::isfinite (b.a1)
        && std::isfinite (b.a2);
}

// ---------------------------------------------------------------- prototypes
AnalogCascade prototype (FilterType type, double gainDb, double q, int slopeIndex)
{
    AnalogCascade c;
    q = std::clamp (q, 0.025, 40.0);

    switch (type)
    {
        case FilterType::Bell:
        {
            const double A = std::pow (10.0, gainDb / 40.0);
            c.add ({ 1.0, A / q, 1.0, 1.0, 1.0 / (A * q), 1.0 });
            break;
        }
        case FilterType::LowShelf:
        {
            const double A = std::pow (10.0, gainDb / 40.0), sA = std::sqrt (A);
            // A * (s^2 + sqrt(A)/Q s + A) / (A s^2 + sqrt(A)/Q s + 1)
            c.add ({ A, A * sA / q, A * A, A, sA / q, 1.0 });
            break;
        }
        case FilterType::HighShelf:
        {
            const double A = std::pow (10.0, gainDb / 40.0), sA = std::sqrt (A);
            // A * (A s^2 + sqrt(A)/Q s + 1) / (s^2 + sqrt(A)/Q s + A)
            c.add ({ A * A, A * sA / q, A, 1.0, sA / q, A });
            break;
        }
        case FilterType::TiltShelf:
        {
            const double g = std::pow (10.0, gainDb / 40.0);
            // (g s + 1) / (s + g): -G/2 at DC, +G/2 at the top, pivot at w0.
            c.add ({ 0.0, g, 1.0, 0.0, 1.0, g });
            break;
        }
        case FilterType::Notch:
            c.add ({ 1.0, 0.0, 1.0, 1.0, 1.0 / q, 1.0 });
            break;
        case FilterType::BandPass:
            c.add ({ 0.0, 1.0 / q, 0.0, 1.0, 1.0 / q, 1.0 });
            break;
        case FilterType::LowCut:
        case FilterType::HighCut:
        {
            const bool hp   = type == FilterType::LowCut;
            const int slope = kCutSlopes[(size_t) std::clamp (slopeIndex, 0, (int) kCutSlopes.size() - 1)];
            const int order = slope / 6;
            const double qScale = q / 0.70710678118654752;

            if (order % 2 == 1)
                c.add (hp ? Analog { 0, 1, 0, 0, 1, 1 } : Analog { 0, 0, 1, 0, 1, 1 });

            const int pairs = order / 2;
            for (int k = 0; k < pairs; ++k)
            {
                double qk = (order % 2 == 0) ? 1.0 / (2.0 * std::cos (kPi * (2 * k + 1) / (2.0 * order)))
                                             : 1.0 / (2.0 * std::cos (kPi * (k + 1) / (double) order));
                // Resonance control: scales the highest-Q section (k == 0 for even, last pair for odd order).
                const bool resonant = (order % 2 == 0) ? (k == 0) : (k == pairs - 1);
                if (resonant)
                    qk *= qScale;
                if (pairs == 1 && order == 2)
                    qk = q;
                c.add (hp ? Analog { 1, 0, 0, 1, 1.0 / qk, 1 } : Analog { 0, 0, 1, 1, 1.0 / qk, 1 });
            }
            break;
        }
        default:
            c.add ({});
            break;
    }
    return c;
}

// ---------------------------------------------------------------- bilinear
Biquad bilinear (const Analog& a, double w0)
{
    w0 = std::clamp (w0, 1.0e-6, kPi * 0.9995);
    const double c  = 1.0 / std::tan (w0 * 0.5);
    const double c2 = c * c;
    if (a.firstOrder())
    {
        const double A0 = a.d1 * c + a.d0;
        Biquad b;
        b.b0 = (a.n1 * c + a.n0) / A0;
        b.b1 = (a.n0 - a.n1 * c) / A0;
        b.a1 = (a.d0 - a.d1 * c) / A0;
        return b;
    }
    const double B0 = a.n2 * c2 + a.n1 * c + a.n0;
    const double B1 = 2.0 * (a.n0 - a.n2 * c2);
    const double B2 = a.n2 * c2 - a.n1 * c + a.n0;
    const double A0 = a.d2 * c2 + a.d1 * c + a.d0;
    const double A1 = 2.0 * (a.d0 - a.d2 * c2);
    const double A2 = a.d2 * c2 - a.d1 * c + a.d0;
    Biquad b;
    b.b0 = B0 / A0;
    b.b1 = B1 / A0;
    b.b2 = B2 / A0;
    b.a1 = A1 / A0;
    b.a2 = A2 / A0;
    return b;
}

// ---------------------------------------------------------------- magnitude matched
bool matched (const Analog& a, double w0, double wm, Biquad& out)
{
    if (a.firstOrder())
    {
        if (a.d1 == 0.0)
            return false;
        const double wp = w0 * a.d0 / a.d1;
        if (! (wp > 0.0) || wp > 0.9 * kPi)
            return false;
        const double a1  = -std::exp (-wp);
        const double h0  = std::sqrt (a.mag2 (0.0));
        const double hN  = std::sqrt (a.mag2 (kPi / w0));
        const double sum = h0 * (1.0 + a1);
        const double dif = hN * (1.0 - a1);
        out.b0 = 0.5 * (sum + dif);
        out.b1 = 0.5 * (sum - dif);
        out.b2 = 0.0;
        out.a1 = a1;
        out.a2 = 0.0;
        return finite (out) && out.b0 > 0.0;
    }

    // Poles: monic denominator s^2 + p1 s + p0 (normalised) -> natural freq & damping.
    const double p1 = a.d1 / a.d2, p0 = a.d0 / a.d2;
    if (! (p0 > 0.0) || ! (p1 > 0.0))
        return false;
    const double wn   = w0 * std::sqrt (p0);
    const double zeta = p1 / (2.0 * std::sqrt (p0));

    double a1, a2;
    if (zeta < 1.0)
    {
        const double wd = wn * std::sqrt (1.0 - zeta * zeta);
        if (wd > 0.9 * kPi)
            return false;
        const double r = std::exp (-zeta * wn);
        a1 = -2.0 * r * std::cos (wd);
        a2 = r * r;
    }
    else
    {
        const double sq = std::sqrt (zeta * zeta - 1.0);
        const double r1 = std::exp (-wn * (zeta - sq));
        const double r2 = std::exp (-wn * (zeta + sq));
        a1 = -(r1 + r2);
        a2 = r1 * r2;
    }

    const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2);
    const double A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
    const double A2 = -4.0 * a2;

    const double B0 = A0 * a.mag2 (0.0);
    const double B1 = A1 * a.mag2 (kPi / w0);

    const double phi1 = std::pow (std::sin (wm * 0.5), 2.0);
    const double phi0 = 1.0 - phi1;
    const double phi2 = 4.0 * phi0 * phi1;
    if (phi2 < 1.0e-9)
        return false;
    const double Hm2 = a.mag2 (wm / w0);
    const double B2  = (Hm2 * (A0 * phi0 + A1 * phi1 + A2 * phi2) - B0 * phi0 - B1 * phi1) / phi2;

    const double sB0 = std::sqrt (std::max (0.0, B0));
    const double sB1 = std::sqrt (std::max (0.0, B1));
    const double W   = 0.5 * (sB0 + sB1);
    const double disc = W * W + B2;
    if (disc < 0.0)
        return false;
    out.b0 = 0.5 * (W + std::sqrt (disc));
    if (! (out.b0 > 0.0))
        return false;
    out.b1 = 0.5 * (sB0 - sB1);
    out.b2 = -B2 / (4.0 * out.b0);
    out.a1 = a1;
    out.a2 = a2;
    return finite (out);
}

double designError (const Biquad& b, const Analog& a, double w0) noexcept
{
    // Max dB deviation from the analog prototype at a few probe points up to ~0.95 Nyquist.
    double worst = 0.0;
    for (double w : { 0.05, 0.15, 0.3, 0.45, 0.6, 0.72, 0.82, 0.9, 0.95 })
    {
        const double wd = w * kPi;
        const double dig = std::abs (b.response (wd));
        const double ana = std::sqrt (a.mag2 (wd / w0));
        worst = std::max (worst, std::abs (20.0 * std::log10 (std::max (dig, 1e-9) / std::max (ana, 1e-9))));
    }
    return worst;
}

Biquad designSection (const Analog& a, double w0, double wm, bool requireMinPhase, bool allowMatched)
{
    const Biquad bl = bilinear (a, w0);
    if (allowMatched && w0 > kPi / 4.0)
    {
        Biquad m;
        if (matched (a, w0, wm, m) && isStable (m) && (! requireMinPhase || isMinimumPhase (m))
            && designError (m, a, w0) < designError (bl, a, w0))
            return m;
    }
    return bl;
}
} // namespace

// ---------------------------------------------------------------- public
bool isStable (const Biquad& b) noexcept
{
    // Jury criterion for 1 + a1 z^-1 + a2 z^-2
    return std::abs (b.a2) < 1.0 && std::abs (b.a1) < 1.0 + b.a2;
}

bool isMinimumPhase (const Biquad& b) noexcept
{
    if (b.b0 == 0.0)
        return false;
    Biquad t;
    t.a1 = b.b1 / b.b0;
    t.a2 = b.b2 / b.b0;
    return isStable (t);
}

BandDesign designBand (FilterType type, double freqHz, double gainDb, double q, int slopeIndex,
                       double fs) noexcept
{
    BandDesign d;
    const double w0 = 2.0 * kPi * std::clamp (freqHz, 1.0, 0.4999 * fs) / fs;
    const AnalogCascade proto = prototype (type, gainDb, q, slopeIndex);
    const bool invertible     = isInvertible (type);
    const bool allowMatched   = type != FilterType::Notch && type != FilterType::BandPass;
    const double wm           = std::min (w0, 0.8 * kPi);

    d.numSections = proto.num;
    for (int i = 0; i < proto.num; ++i)
        d.sections[(size_t) i] = designSection (proto.s[(size_t) i], w0, wm, invertible, allowMatched);
    return d;
}

double BandDesign::magnitudeDb (double freqHz, double fs) const noexcept
{
    const double w = 2.0 * kPi * std::min (freqHz, 0.49999 * fs) / fs;
    return 20.0 * std::log10 (std::max (1.0e-12, std::abs (response (w))));
}

double analogMagnitude (FilterType type, double freqHz, double gainDb, double q, int slopeIndex,
                        double atHz) noexcept
{
    const AnalogCascade proto = prototype (type, gainDb, q, slopeIndex);
    double m = 1.0;
    for (int i = 0; i < proto.num; ++i)
        m *= std::sqrt (proto.s[(size_t) i].mag2 (atHz / freqHz));
    return m;
}

} // namespace rq
