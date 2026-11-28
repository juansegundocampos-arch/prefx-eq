#include "LinearPhase.h"
#include "FilterDesign.h"
#include <algorithm>
#include <cmath>

namespace rq
{
using cd = std::complex<double>;

// ================================================================ FFT
FFT::FFT (int order) : n (1 << order), tw ((size_t) n / 2), rev ((size_t) n)
{
    for (int i = 0; i < n / 2; ++i)
        tw[(size_t) i] = std::polar (1.0, -2.0 * kPi * i / n);
    for (int i = 0; i < n; ++i)
    {
        int r = 0;
        for (int b = 0; b < order; ++b)
            if (i & (1 << b)) r |= 1 << (order - 1 - b);
        rev[(size_t) i] = r;
    }
}

void FFT::run (cd* d, bool inv) const noexcept
{
    for (int i = 0; i < n; ++i)
        if (i < rev[(size_t) i]) std::swap (d[i], d[rev[(size_t) i]]);
    for (int len = 2; len <= n; len <<= 1)
    {
        const int half = len >> 1, step = n / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < half; ++k)
            {
                cd w = tw[(size_t) (k * step)];
                if (inv) w = std::conj (w);
                const cd u = d[i + k], v = d[i + k + half] * w;
                d[i + k]        = u + v;
                d[i + k + half] = u - v;
            }
    }
}

void FFT::inverse (cd* d) const noexcept
{
    run (d, true);
    const double s = 1.0 / n;
    for (int i = 0; i < n; ++i) d[i] *= s;
}

// ================================================================ static response
StaticResponse StaticResponse::fromParams (const EqParams& p)
{
    StaticResponse r;
    for (int i = 0; i < kMaxBands; ++i)
    {
        const auto& b = p.bands[(size_t) i];
        auto& s       = r.bands[(size_t) i];
        s.active      = b.used && ! b.bypass;
        s.type        = b.type;
        s.slopeIndex  = b.slopeIndex;
        s.place       = b.place;
        s.f = b.freq; s.g = b.gainDb; s.q = b.q; s.mirror = b.mirror;
    }
    r.driveDb = p.global.driveDb;
    r.globalMirror = p.global.mirror;
    return r;
}

StaticResponse StaticResponse::fromFrame (const LinkFrame& f)
{
    StaticResponse r;
    for (int i = 0; i < kMaxBands; ++i)
    {
        const auto& b = f.bands[(size_t) i];
        auto& s       = r.bands[(size_t) i];
        s.active      = b.used && ! b.bypass;
        s.type        = (FilterType) b.type;
        s.slopeIndex  = b.slopeIndex;
        s.place       = (Placement) b.place;
        s.f = b.tFreq; s.g = b.tGain; s.q = b.tQ; s.mirror = b.mirror;
    }
    r.driveDb = f.tDrive;
    r.globalMirror = f.globalMirror;
    return r;
}

bool StaticResponse::needsMatrix (bool post) const noexcept
{
    for (const auto& b : bands)
        if (b.active && b.place != Placement::Stereo && (! post || isInvertible (b.type)))
            return true;
    return false;
}

namespace
{
inline double dbToGainLP (double db) noexcept { return std::pow (10.0, db / 20.0); }

inline Mat2 mul (const Mat2& a, const Mat2& b) noexcept
{
    return { a[0] * b[0] + a[1] * b[2], a[0] * b[1] + a[1] * b[3], a[2] * b[0] + a[3] * b[2], a[2] * b[1] + a[3] * b[3] };
}

inline Mat2 placementMatrix (Placement p, double g) noexcept
{
    switch (p)
    {
        case Placement::Left:  return { g, 0, 0, 1 };
        case Placement::Right: return { 1, 0, 0, g };
        case Placement::Mid:   return { 0.5 * (g + 1), 0.5 * (g - 1), 0.5 * (g - 1), 0.5 * (g + 1) };
        case Placement::Side:  return { 0.5 * (1 + g), 0.5 * (1 - g), 0.5 * (1 - g), 0.5 * (1 + g) };
        default:               return { g, 0, 0, g };
    }
}
} // namespace

Mat2 responseMatrix (const StaticResponse& r, double hz, bool post) noexcept
{
    Mat2 t { 1, 0, 0, 1 };
    if (! post)
    {
        for (const auto& b : r.bands)
            if (b.active)
                t = mul (placementMatrix (b.place, analogMagnitude (b.type, b.f, b.g, b.q, b.slopeIndex, hz)), t);
        const double d = dbToGainLP (r.driveDb);
        for (auto& v : t) v *= d;
    }
    else
    {
        const double d = 1.0 / dbToGainLP (r.driveDb * r.globalMirror);
        t = { d, 0, 0, d };
        for (int i = kMaxBands - 1; i >= 0; --i)
        {
            const auto& b = r.bands[(size_t) i];
            if (! b.active || ! isInvertible (b.type))
                continue;
            const double k = b.mirror * r.globalMirror;
            const double g = analogMagnitude (b.type, b.f, b.g * k, b.q, b.slopeIndex, hz);
            t = mul (placementMatrix (b.place, 1.0 / g), t);
        }
    }
    return t;
}

double linearMagnitude (const EqParams& p, double hz, double, bool post, double)
{
    return responseMatrix (StaticResponse::fromParams (p), hz, post)[0];
}

int linearFirLength (double fs, int quality) noexcept
{
    int base = quality <= 0 ? 4096 : (quality == 1 ? 8192 : 16384);
    double scale = fs / 48000.0;
    int n = base;
    while (scale > 1.5) { n *= 2; scale /= 2.0; }
    return n;
}

void designLinearPhaseFir (const std::function<double (double)>& mag, double fs, int N, std::vector<double>& out)
{
    const int G = N * 4;
    int order = 0;
    while ((1 << order) < G) ++order;
    FFT fft (order);
    std::vector<cd> buf ((size_t) G);
    for (int k = 0; k <= G / 2; ++k)
    {
        const double m = mag ((double) k * fs / G);
        buf[(size_t) k] = cd (m, 0.0);
        if (k > 0 && k < G / 2) buf[(size_t) (G - k)] = cd (m, 0.0);
    }
    fft.inverse (buf.data());
    out.assign ((size_t) N, 0.0);
    const int half = N / 2;
    for (int n = -half; n < half; ++n)
    {
        // Tukey-style taper on the outer 30% only: keeps low-frequency resolution.
        const double x = std::abs ((double) n) / half;
        double w = 1.0;
        if (x > 0.7) w = 0.5 * (1.0 + std::cos (kPi * (x - 0.7) / 0.3));
        out[(size_t) (n + half)] = buf[(size_t) ((n + G) % G)].real() * w;
    }
}

bool designLinearPhaseMatrix (const StaticResponse& r, bool post, double fs, int N, std::array<std::vector<double>, 4>& out)
{
    if (! r.needsMatrix (post))
    {
        designLinearPhaseFir ([&] (double hz) { return responseMatrix (r, hz, post)[0]; }, fs, N, out[0]);
        return false;
    }
    for (int e = 0; e < 4; ++e)
        designLinearPhaseFir ([&] (double hz) { return responseMatrix (r, hz, post)[(size_t) e]; }, fs, N, out[(size_t) e]);
    return true;
}

// ================================================================ convolver
void PartitionedConvolver::prepare (int nch, int maxTaps, int partition)
{
    numCh = std::clamp (nch, 1, 2);
    B = partition;
    maxParts = (maxTaps + B - 1) / B;
    bins = B + 1;
    int order = 0;
    while ((1 << order) < 2 * B) ++order;
    fft = std::make_unique<FFT> (order);
    auto mk = [&] {
        auto f = std::make_unique<Filter>();
        f->maxParts = maxParts; f->bins = bins;
        f->spec.assign ((size_t) 4 * maxParts * bins, cd {});
        return f;
    };
    cur = mk(); next = mk(); staging = mk();
    fdl.assign ((size_t) 2 * maxParts * bins, cd {});
    for (int c = 0; c < 2; ++c)
    {
        inBuf[c].assign ((size_t) B, 0.0);
        prevIn[c].assign ((size_t) B, 0.0);
        outBuf[c].assign ((size_t) B, 0.0);
    }
    work.assign ((size_t) 2 * B, cd {});
    fadeTmp.assign ((size_t) B, 0.0);
    acc.assign ((size_t) bins, cd {});
    acc2.assign ((size_t) bins, cd {});
    pending.store (false);
    fadePos = -1;
    fill = 0;
    fdlHead = 0;
    std::vector<double> delta { 1.0 };
    setImpulse (delta, true);
}

void PartitionedConvolver::reset() noexcept
{
    std::fill (fdl.begin(), fdl.end(), cd {});
    for (int c = 0; c < 2; ++c)
    {
        std::fill (inBuf[c].begin(), inBuf[c].end(), 0.0);
        std::fill (prevIn[c].begin(), prevIn[c].end(), 0.0);
        std::fill (outBuf[c].begin(), outBuf[c].end(), 0.0);
    }
    fill = 0;
}

bool PartitionedConvolver::setImpulse (const std::vector<double>& h, bool immediate)
{
    return stage (&h, 1, false, immediate);
}

bool PartitionedConvolver::setMatrix (const std::array<std::vector<double>, 4>& h, bool immediate)
{
    return stage (h.data(), 4, true, immediate);
}

bool PartitionedConvolver::stage (const std::vector<double>* hs, int count, bool matrix, bool immediate)
{
    if (! immediate && pending.load (std::memory_order_acquire))
        return false;
    Filter& f = *staging;
    f.matrix  = matrix;
    size_t longest = 0;
    for (int i = 0; i < count; ++i) longest = std::max (longest, hs[i].size());
    f.parts = std::min (maxParts, (int) ((longest + (size_t) B - 1) / (size_t) B));
    std::vector<cd> tmp ((size_t) 2 * B);
    for (int pr = 0; pr < count; ++pr)
        for (int p = 0; p < f.parts; ++p)
        {
            std::fill (tmp.begin(), tmp.end(), cd {});
            for (int i = 0; i < B; ++i)
            {
                const size_t idx = (size_t) (p * B + i);
                if (idx < hs[pr].size()) tmp[(size_t) i] = cd (hs[pr][idx], 0.0);
            }
            fft->forward (tmp.data());
            std::copy (tmp.begin(), tmp.begin() + bins, f.at (pr, p));
        }
    if (immediate)
    {
        std::swap (cur, staging);
        fadePos = -1;
        pending.store (false, std::memory_order_release);
    }
    else
        pending.store (true, std::memory_order_release);
    return true;
}

void PartitionedConvolver::convolve (Filter& f, int outCh, cd* a) noexcept
{
    std::fill (a, a + bins, cd {});
    for (int p = 0; p < f.parts; ++p)
    {
        const int slot = (fdlHead - p + maxParts) % maxParts;
        if (! f.matrix || numCh < 2)
        {
            const cd* x = fdl.data() + ((size_t) outCh * maxParts + (size_t) slot) * bins;
            const cd* h = f.at (0, p);
            for (int k = 0; k < bins; ++k) a[k] += x[k] * h[k];
        }
        else
            for (int in = 0; in < 2; ++in)
            {
                const cd* x = fdl.data() + ((size_t) in * maxParts + (size_t) slot) * bins;
                const cd* h = f.at (outCh * 2 + in, p);
                for (int k = 0; k < bins; ++k) a[k] += x[k] * h[k];
            }
    }
}

void PartitionedConvolver::processBlock() noexcept
{
    if (fadePos < 0 && pending.load (std::memory_order_acquire))
    {
        std::swap (next, staging);
        pending.store (false, std::memory_order_release);
        fadePos = 0;
    }

    fdlHead = (fdlHead + 1) % maxParts;
    for (int c = 0; c < numCh; ++c)
    {
        for (int i = 0; i < B; ++i)
        {
            work[(size_t) i]       = cd (prevIn[c][(size_t) i], 0.0);
            work[(size_t) (i + B)] = cd (inBuf[c][(size_t) i], 0.0);
        }
        fft->forward (work.data());
        std::copy (work.begin(), work.begin() + bins, fdl.begin() + (long) (((size_t) c * maxParts + (size_t) fdlHead) * bins));
        std::swap (prevIn[c], inBuf[c]);
    }

    auto toTime = [&] (const std::vector<cd>& spec, std::vector<double>& dst, double gain, bool add) {
        for (int k = 0; k < bins; ++k) work[(size_t) k] = spec[(size_t) k];
        for (int k = 1; k < B; ++k) work[(size_t) (2 * B - k)] = std::conj (spec[(size_t) k]);
        fft->inverse (work.data());
        for (int i = 0; i < B; ++i)
        {
            const double v = work[(size_t) (i + B)].real() * gain;
            dst[(size_t) i] = add ? dst[(size_t) i] + v : v;
        }
    };

    for (int c = 0; c < numCh; ++c)
    {
        convolve (*cur, c, acc.data());
        if (fadePos < 0)
            toTime (acc, outBuf[c], 1.0, false);
        else
        {
            convolve (*next, c, acc2.data());
            toTime (acc, outBuf[c], 1.0, false);
            toTime (acc2, fadeTmp, 1.0, false);
            const double total = (double) kFadeBlocks * B;
            for (int i = 0; i < B; ++i)
            {
                const double t = (fadePos * B + i) / total;
                outBuf[c][(size_t) i] = outBuf[c][(size_t) i] * (1.0 - t) + fadeTmp[(size_t) i] * t;
            }
        }
    }

    if (fadePos >= 0 && ++fadePos >= kFadeBlocks)
    {
        std::swap (cur, next);
        fadePos = -1;
    }
}

void PartitionedConvolver::process (double* const* ch, int nch, int n) noexcept
{
    nch = std::min (nch, numCh);
    for (int i = 0; i < n; ++i)
    {
        for (int c = 0; c < nch; ++c)
        {
            inBuf[c][(size_t) fill] = ch[c][i];
            ch[c][i]               = outBuf[c][(size_t) fill];
        }
        if (++fill == B)
        {
            processBlock();
            fill = 0;
        }
    }
}

} // namespace rq
