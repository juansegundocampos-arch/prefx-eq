#pragma once
// Reciprocal EQ - linear phase mode.
//
// The whole EQ is rendered as a 2x2 zero-phase FIR matrix (needed because bands can sit on
// L, R, Mid or Side). The Post renders the exact per-frequency inverse matrix of the
// mirrorable bands, so Pre x Post == identity up to FIR truncation (~ -60 dB or better).
#include "LinkFrame.h"
#include <atomic>
#include <complex>
#include <functional>
#include <memory>
#include <vector>

namespace rq
{
// ---------------------------------------------------------------- FFT (radix-2, double)
class FFT
{
public:
    explicit FFT (int order = 9);
    int size() const noexcept { return n; }
    void forward (std::complex<double>* data) const noexcept { run (data, false); }
    void inverse (std::complex<double>* data) const noexcept; // includes 1/N scaling

private:
    void run (std::complex<double>* data, bool inv) const noexcept;
    int n;
    std::vector<std::complex<double>> tw;
    std::vector<int> rev;
};

// ---------------------------------------------------------------- static response description
struct StaticBand
{
    bool active = false;
    FilterType type = FilterType::Bell;
    int slopeIndex = 3;
    Placement place = Placement::Stereo;
    double f = 1000, g = 0, q = 0.7071, mirror = 1;
};

struct StaticResponse
{
    std::array<StaticBand, kMaxBands> bands {};
    double driveDb = 0.0;
    double globalMirror = 1.0;

    static StaticResponse fromParams (const EqParams& p);
    static StaticResponse fromFrame (const LinkFrame& f);
    bool needsMatrix (bool post) const noexcept; // any non-stereo placement involved
};

using Mat2 = std::array<double, 4>; // row major [LL, LR, RL, RR]

// Per-frequency 2x2 magnitude matrix. post=true -> inverse of mirrorable bands * amounts.
Mat2 responseMatrix (const StaticResponse& r, double freqHz, bool post) noexcept;

// Convenience for tests: L->L magnitude (exact when all bands are stereo).
double linearMagnitude (const EqParams& p, double freqHz, double fs, bool post, double unused);

int linearFirLength (double fs, int quality) noexcept;

// Designs a zero-phase FIR (delay N/2) from a magnitude function.
void designLinearPhaseFir (const std::function<double (double)>& mag, double fs, int N, std::vector<double>& out);

// Designs the four FIRs of the matrix. Returns false if the matrix is diagonal & identical
// (then only out[0] is valid and should be used for both channels).
bool designLinearPhaseMatrix (const StaticResponse& r, bool post, double fs, int N, std::array<std::vector<double>, 4>& out);

// ---------------------------------------------------------------- partitioned convolver
// Uniform partitioned overlap-save, fixed latency = partition size B. 2x2 matrix capable.
// Impulse updates are prepared off the audio thread and crossfaded in.
class PartitionedConvolver
{
public:
    void prepare (int numChannels, int maxTaps, int partition);
    int latency() const noexcept { return B; }

    // Non-realtime: prepare a new filter. Returns false if a previous one is still pending.
    bool setImpulse (const std::vector<double>& h, bool immediate = false);
    bool setMatrix (const std::array<std::vector<double>, 4>& h, bool immediate = false);
    bool hasPending() const noexcept { return pending.load (std::memory_order_acquire); }

    void process (double* const* ch, int numCh, int n) noexcept;
    void reset() noexcept;

private:
    struct Filter
    {
        bool matrix = false;
        int parts = 0;
        // [pair][part][bin] pair: 0 LL, 1 LR, 2 RL, 3 RR (shared mode uses pair 0)
        std::vector<std::complex<double>> spec;
        std::complex<double>* at (int pair, int part) { return spec.data() + ((size_t) pair * maxParts + (size_t) part) * bins; }
        int maxParts = 0, bins = 0;
    };

    bool stage (const std::vector<double>* hs, int count, bool matrix, bool immediate);
    void processBlock() noexcept;
    void convolve (Filter& f, int outCh, std::complex<double>* acc) noexcept;

    int B = 256, numCh = 2, maxParts = 0, bins = 0;
    std::unique_ptr<FFT> fft;
    std::unique_ptr<Filter> cur, next, staging;
    std::atomic<bool> pending { false };
    int fadePos = -1;      // >=0 while crossfading cur -> next
    static constexpr int kFadeBlocks = 8;

    std::vector<std::complex<double>> fdl;   // [ch][part][bin]
    int fdlHead = 0;
    std::vector<double> inBuf[2], prevIn[2], outBuf[2];
    int fill = 0;
    std::vector<std::complex<double>> work, acc, acc2;
    std::vector<double> fadeTmp;
};

} // namespace rq
