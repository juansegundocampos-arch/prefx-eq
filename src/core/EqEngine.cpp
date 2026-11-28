#include "EqEngine.h"
#include <algorithm>
#include <cstring>

namespace rq
{
// ------------------------------------------------------------------ runBand
void runBand (BandRuntime& b, const BandDesign& d, bool reverseSections, Placement place, double* const* ch,
              int numCh, int start, int len) noexcept
{
    const int ns = d.numSections;
    if (ns == 0 || len <= 0)
        return;

    auto chain = [&] (int c, double v) noexcept
    {
        if (! reverseSections)
            for (int s = 0; s < ns; ++s)
                v = b.st[c][s].process (v, d.sections[(size_t) s]);
        else
            for (int s = ns - 1; s >= 0; --s)
                v = b.st[c][s].process (v, d.sections[(size_t) s]);
        return v;
    };

    if (numCh < 2)
        place = Placement::Stereo;

    const int end = start + len;
    switch (place)
    {
        case Placement::Left:
        {
            double* x = ch[0];
            for (int i = start; i < end; ++i) x[i] = chain (0, x[i]);
            break;
        }
        case Placement::Right:
        {
            double* x = ch[1];
            for (int i = start; i < end; ++i) x[i] = chain (1, x[i]);
            break;
        }
        case Placement::Mid:
        case Placement::Side:
        {
            double* l = ch[0];
            double* r = ch[1];
            const bool mid = place == Placement::Mid;
            for (int i = start; i < end; ++i)
            {
                double m = 0.5 * (l[i] + r[i]);
                double s = 0.5 * (l[i] - r[i]);
                if (mid) m = chain (0, m);
                else     s = chain (0, s);
                l[i] = m + s;
                r[i] = m - s;
            }
            break;
        }
        case Placement::Stereo:
        default:
            for (int c = 0; c < std::min (numCh, 2); ++c)
            {
                double* x = ch[c];
                for (int i = start; i < end; ++i) x[i] = chain (c, x[i]);
            }
            break;
    }
}

// ------------------------------------------------------------------ Detector
double Detector::run (const double* const* ch, int numCh, int start, int len, const BandParams& p, double freq,
                      double q) noexcept
{
    const int t = (int) p.type;
    if (t != lastType || freq != lastF || q != lastQ)
    {
        lastType = t; lastF = freq; lastQ = q;
        FilterType dt = FilterType::BandPass;
        double dq = q;
        if (p.type == FilterType::LowShelf || p.type == FilterType::LowCut) { dt = FilterType::HighCut; dq = 0.7071; }
        if (p.type == FilterType::HighShelf || p.type == FilterType::HighCut) { dt = FilterType::LowCut; dq = 0.7071; }
        if (p.type == FilterType::TiltShelf) dt = FilterType::NumTypes; // wideband
        if (dt == FilterType::NumTypes) c = Biquad {};
        else
        {
            // Detector: the band's own region (shelf -> the shelved side).
            const auto bd = designBand (dt, freq, 0.0, std::max (0.3, dq), 1, sampleRate);
            c = bd.sections[0];
        }
    }

    const double att = std::exp (-1.0 / (std::max (0.05, p.attackMs) * 0.001 * sampleRate));
    const double rel = std::exp (-1.0 / (std::max (1.0, p.releaseMs) * 0.001 * sampleRate));
    double env = std::pow (10.0, envDb / 20.0);
    const bool stereo = numCh > 1;

    for (int i = start; i < start + len; ++i)
    {
        double lvl;
        switch (stereo ? p.place : Placement::Stereo)
        {
            case Placement::Left:  lvl = std::abs (st[0].process (ch[0][i], c)); break;
            case Placement::Right: lvl = std::abs (st[1].process (ch[1][i], c)); break;
            case Placement::Mid:   lvl = std::abs (st[0].process (0.5 * (ch[0][i] + ch[1][i]), c)); break;
            case Placement::Side:  lvl = std::abs (st[0].process (0.5 * (ch[0][i] - ch[1][i]), c)); break;
            default:
                lvl = std::abs (st[0].process (ch[0][i], c));
                if (stereo) lvl = std::max (lvl, std::abs (st[1].process (ch[1][i], c)));
                break;
        }
        const double k = lvl > env ? att : rel;
        env = k * env + (1.0 - k) * lvl;
    }
    envDb = 20.0 * std::log10 (std::max (env, 1.0e-6));
    return envDb;
}

// ------------------------------------------------------------------ helpers
namespace
{
inline double smoothCoeff (double fs, double ms) noexcept
{
    return 1.0 - std::exp (-(double) kSubBlock / (ms * 0.001 * fs));
}

inline void smoothTo (double& v, double target, double a, double snap) noexcept
{
    v += a * (target - v);
    if (std::abs (target - v) < snap)
        v = target;
}

inline uint32_t fnv (uint32_t h, const void* data, size_t n) noexcept
{
    auto* p = static_cast<const unsigned char*> (data);
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 16777619u; }
    return h;
}

inline bool needsRedesign (BandRuntime& b, int type, int slope, float f, float g, float q) noexcept
{
    if (b.cType == type && b.cSlope == slope && b.cF == f && b.cG == g && b.cQ == q)
        return false;
    b.cType = type; b.cSlope = slope; b.cF = f; b.cG = g; b.cQ = q;
    return true;
}
} // namespace

// ------------------------------------------------------------------ Pre
void PreEngine::prepare (double sampleRate, int) noexcept
{
    fs = sampleRate;
    for (auto& d : detectors) d.prepare (fs);
    reset();
}

void PreEngine::reset() noexcept
{
    for (auto& b : bands) { b.reset(); b.wasActive = false; b.cType = -1; }
    for (auto& d : detectors) d.reset();
    for (auto& s : sm) s.init = false;
    driveInit = false;
    dynOffset.fill (0.0f);
}

void PreEngine::process (double* const* ch, int numCh, int n, const EqParams& p, LinkFrame& frame) noexcept
{
    n = std::min (n, kMaxBlock);
    const int numSub = (n + kSubBlock - 1) / kSubBlock;
    const double a   = smoothCoeff (fs, 30.0);
    const double aDyn = smoothCoeff (fs, 5.0);

    frame.sampleRate   = fs;
    frame.numSamples   = n;
    frame.numSub       = numSub;
    frame.phase        = (int32_t) p.global.phase;
    frame.linQuality   = p.global.linQuality;
    frame.bypass       = p.global.bypass ? 1 : 0;
    frame.globalMirror = (float) p.global.mirror;
    frame.tDrive       = (float) p.global.driveDb;

    uint32_t hash = 2166136261u;
    hash = fnv (hash, &frame.tDrive, sizeof (float));
    hash = fnv (hash, &frame.globalMirror, sizeof (float));
    hash = fnv (hash, &frame.linQuality, sizeof (int32_t));

    // Decide per-band activity for the whole block.
    std::array<bool, kMaxBands> active {};
    for (int bi = 0; bi < kMaxBands; ++bi)
    {
        const auto& bp = p.bands[(size_t) bi];
        auto& s        = sm[(size_t) bi];
        const bool on  = bp.used && ! bp.bypass;
        if (! s.init)
        {
            s.logF = std::log (bp.freq);
            s.logQ = std::log (bp.q);
            s.g    = on ? bp.gainDb : 0.0;
            s.dyn  = 0.0;
            s.init = true;
        }
        if (isInvertible (bp.type))
            active[(size_t) bi] = on || std::abs (s.g) > 1.0e-4 || std::abs (s.dyn) > 1.0e-4;
        else
            active[(size_t) bi] = on;

        auto& br = bands[(size_t) bi];
        if (active[(size_t) bi] != br.wasActive)
        {
            br.reset();
            if (! active[(size_t) bi]) { s.g = 0.0; s.dyn = 0.0; detectors[(size_t) bi].reset(); }
            br.wasActive = active[(size_t) bi];
        }

        auto& st      = frame.bands[(size_t) bi];
        st.type       = (int32_t) bp.type;
        st.slopeIndex = bp.slopeIndex;
        st.place      = (int32_t) bp.place;
        st.active     = active[(size_t) bi] ? 1 : 0;
        st.used       = bp.used ? 1 : 0;
        st.bypass     = bp.bypass ? 1 : 0;
        st.dyn        = bp.dyn ? 1 : 0;
        st.mirror     = (float) bp.mirror;
        st.tFreq      = (float) bp.freq;
        st.tGain      = on ? (float) bp.gainDb : 0.0f;
        st.tQ         = (float) bp.q;
        st.dynRange   = (float) bp.rangeDb;
        st.dynThr     = (float) bp.thrDb;
        if (bp.used)
        {
            hash = fnv (hash, &st.type, sizeof (int32_t) * 3);
            hash = fnv (hash, &st.bypass, sizeof (int32_t));
            hash = fnv (hash, &st.mirror, sizeof (float) * 4);
        }
    }
    frame.paramHash = hash;

    if (! driveInit) { driveSm = p.global.driveDb; driveInit = true; }

    const bool dynAllowed = p.global.phase == PhaseMode::ZeroLatency;

    for (int j = 0; j < numSub; ++j)
    {
        const int start = j * kSubBlock;
        const int len   = std::min (kSubBlock, n - start);

        for (int bi = 0; bi < kMaxBands; ++bi)
        {
            const auto& bp = p.bands[(size_t) bi];
            auto& s        = sm[(size_t) bi];
            auto& br       = bands[(size_t) bi];
            const bool on  = bp.used && ! bp.bypass;

            smoothTo (s.logF, std::log (bp.freq), a, 1.0e-6);
            smoothTo (s.logQ, std::log (bp.q), a, 1.0e-6);
            smoothTo (s.g, on ? bp.gainDb : 0.0, a, 1.0e-5);

            double dynTarget = 0.0;
            if (on && bp.dyn && dynAllowed && isInvertible (bp.type) && active[(size_t) bi])
            {
                const double env  = detectors[(size_t) bi].run (ch, numCh, start, len, bp, std::exp (s.logF),
                                                                std::exp (s.logQ));
                const double over = env - bp.thrDb;
                double t = std::clamp (over / std::max (6.0, std::abs (bp.rangeDb) * 2.0), 0.0, 1.0);
                t = t * t * (3.0 - 2.0 * t);
                dynTarget = bp.rangeDb * t;
            }
            smoothTo (s.dyn, dynTarget, aDyn, 1.0e-5);

            // Quantise to float: these exact values are what the Post receives.
            const float f = (float) std::exp (s.logF);
            const float q = (float) std::exp (s.logQ);
            const float g = (float) (s.g + s.dyn);
            frame.freq[bi][j] = f;
            frame.gain[bi][j] = g;
            frame.q[bi][j]    = q;

            if (! active[(size_t) bi])
                continue;

            if (needsRedesign (br, (int) bp.type, bp.slopeIndex, f, g, q))
                br.design = designBand (bp.type, f, g, q, bp.slopeIndex, fs);

            runBand (br, br.design, false, bp.place, ch, numCh, start, len);
        }

        smoothTo (driveSm, p.global.driveDb, a, 1.0e-5);
        const float dv = (float) driveSm;
        frame.drive[j] = dv;
        if (dv != 0.0f)
        {
            const double gl = dbToGain ((double) dv);
            for (int c = 0; c < numCh; ++c)
                for (int i = start; i < start + len; ++i)
                    ch[c][i] *= gl;
        }
    }

    for (int bi = 0; bi < kMaxBands; ++bi)
    {
        dynOffset[(size_t) bi]   = (float) sm[(size_t) bi].dyn;
        frame.dynOffset[bi]      = (float) sm[(size_t) bi].dyn;
    }
}

// ------------------------------------------------------------------ Post
void PostEngine::prepare (double sampleRate, int) noexcept
{
    fs = sampleRate;
    reset();
}

void PostEngine::reset() noexcept
{
    for (auto& b : bands) { b.reset(); b.wasActive = false; b.cType = -1; }
    init = false;
}

void PostEngine::process (double* const* ch, int numCh, int n, const LinkFrame& frame) noexcept
{
    n = std::min (n, kMaxBlock);
    const int numSub   = (n + kSubBlock - 1) / kSubBlock;
    const bool aligned = frame.numSamples == n && frame.numSub == numSub;
    const double a     = smoothCoeff (fs, 30.0);

    if (! init)
    {
        globalSm = frame.globalMirror;
        for (int bi = 0; bi < kMaxBands; ++bi) amtSm[(size_t) bi] = frame.bands[(size_t) bi].mirror;
        init = true;
    }

    for (int bi = 0; bi < kMaxBands; ++bi)
    {
        auto& br         = bands[(size_t) bi];
        const auto& st   = frame.bands[(size_t) bi];
        const bool act   = st.active != 0 && isInvertible ((FilterType) st.type);
        if (act != br.wasActive) { br.reset(); br.wasActive = act; }
    }

    for (int j = 0; j < numSub; ++j)
    {
        const int start = j * kSubBlock;
        const int len   = std::min (kSubBlock, n - start);
        const int idx   = aligned ? j : std::max (0, frame.numSub - 1);

        smoothTo (globalSm, frame.globalMirror, a, 1.0e-6);

        // Drive was applied last in the Pre, so it is undone first.
        const double dk = (double) frame.drive[idx] * globalSm;
        if (dk != 0.0)
        {
            const double inv = 1.0 / dbToGain (dk);
            for (int c = 0; c < numCh; ++c)
                for (int i = start; i < start + len; ++i)
                    ch[c][i] *= inv;
        }

        for (int bi = kMaxBands - 1; bi >= 0; --bi)
        {
            auto& br       = bands[(size_t) bi];
            const auto& st = frame.bands[(size_t) bi];
            smoothTo (amtSm[(size_t) bi], st.mirror, a, 1.0e-6);
            if (! br.wasActive)
                continue;

            const double k = amtSm[(size_t) bi] * globalSm;
            const float f  = frame.freq[bi][idx];
            const float q  = frame.q[bi][idx];
            // k == 1 -> bit-identical gain to the Pre -> exact inverse.
            const float g  = (float) ((double) frame.gain[bi][idx] * k);

            if (needsRedesign (br, st.type, st.slopeIndex, f, g, q))
            {
                br.design = designBand ((FilterType) st.type, f, g, q, st.slopeIndex, fs);
                br.inverse = br.design;
                for (int s = 0; s < br.design.numSections; ++s)
                    br.inverse.sections[(size_t) s] = br.design.sections[(size_t) s].inverse();
            }
            runBand (br, br.inverse, true, (Placement) st.place, ch, numCh, start, len);
        }
    }
}

} // namespace rq
