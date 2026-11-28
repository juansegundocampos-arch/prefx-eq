#pragma once
// Reciprocal EQ - zero latency (minimum phase) engines.
//
// PreEngine:  runs the EQ and fills a LinkFrame with the exact per sub-block
//             values it used.
// PostEngine: reads that frame and runs the exact inverse (mirrored Direct
//             Form I, reverse band order), scaled by the mirror amounts.
//
// Why it nulls: a DF1 biquad y = B/A x and its DF1 inverse x' = A/B y, fed with
// identical coefficients at every sample, satisfy x' == x algebraically even
// while coefficients change (dynamic EQ, automation), because the inverse's
// recursion only ever uses its own past outputs (== the Pre's past inputs).
#include "FilterDesign.h"
#include "LinkFrame.h"
#include <cmath>
#include <vector>

namespace rq
{
struct DF1
{
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;

    inline double process (double x, const Biquad& c) noexcept
    {
        const double y = c.b0 * x + c.b1 * x1 + c.b2 * x2 - c.a1 * y1 - c.a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }

    void reset() noexcept { x1 = x2 = y1 = y2 = 0; }
};

struct BandRuntime
{
    BandDesign design;
    BandDesign inverse;      // Post only
    DF1 st[2][kMaxSections];  // [channel][section]
    bool wasActive = false;

    // cached design inputs
    int cType = -1, cSlope = -1;
    float cF = -1, cG = 1.0e9f, cQ = -1;

    void reset() noexcept
    {
        for (auto& ch : st)
            for (auto& s : ch)
                s.reset();
    }
};

// Applies a band (forward or inverse sections) to a span of samples honouring placement.
void runBand (BandRuntime& b, const BandDesign& d, bool reverseSections, Placement place, double* const* ch,
              int numCh, int start, int len) noexcept;

class Detector
{
public:
    void prepare (double fs) noexcept { sampleRate = fs; reset(); }
    void reset() noexcept { envDb = -120.0; for (auto& s : st) s.reset(); }
    // Returns the envelope in dB after the span.
    double run (const double* const* ch, int numCh, int start, int len, const BandParams& p, double freq,
                double q) noexcept;
    double envDb = -120.0;

private:
    double sampleRate = 48000.0;
    DF1 st[2];
    Biquad c;
    double lastF = -1, lastQ = -1;
    int lastType = -1;
};

class PreEngine
{
public:
    void prepare (double fs, int numChannels) noexcept;
    void reset() noexcept;
    // Processes in place (double precision). Fills `frame` (numSamples <= kMaxBlock).
    void process (double* const* ch, int numCh, int n, const EqParams& p, LinkFrame& frame) noexcept;

    // Current dynamic offset per band (dB) for metering.
    std::array<float, kMaxBands> dynOffset {};

private:
    double fs = 48000.0;
    std::array<BandRuntime, kMaxBands> bands {};
    std::array<Detector, kMaxBands> detectors {};
    struct Smooth
    {
        double logF = std::log (1000.0), g = 0, logQ = std::log (0.7071), dyn = 0;
        bool init = false;
    };
    std::array<Smooth, kMaxBands> sm {};
    double driveSm = 0.0;
    bool driveInit = false;
};

class PostEngine
{
public:
    void prepare (double fs, int numChannels) noexcept;
    void reset() noexcept;
    // `amountOverride` < 0 means use the frame's mirror amounts.
    void process (double* const* ch, int numCh, int n, const LinkFrame& frame) noexcept;

private:
    double fs = 48000.0;
    std::array<BandRuntime, kMaxBands> bands {};
    std::array<double, kMaxBands> amtSm {};
    double globalSm = 1.0;
    bool init = false;
};

inline double dbToGain (double db) noexcept { return std::pow (10.0, db / 20.0); }

} // namespace rq
