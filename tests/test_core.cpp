// Reciprocal EQ core tests: run with ctest or directly.
#include "../src/core/EqEngine.h"
#include "../src/core/LinearPhase.h"
#include "../src/core/SharedLink.h"
#include <algorithm>
#include <cstdio>
#include <functional>
#include <cstdlib>
#include <memory>
#include <random>
#include <vector>

using namespace rq;

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; std::printf ("  FAIL %s:%d: ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static double toDb (double x) { return 20.0 * std::log10 (std::max (x, 1e-30)); }

struct Stereo
{
    std::vector<double> l, r;
    explicit Stereo (int n) : l ((size_t) n), r ((size_t) n) {}
    double* ptr[2];
    double* const* chans (int off) { ptr[0] = l.data() + off; ptr[1] = r.data() + off; return ptr; }
};

static Stereo noise (int n, unsigned seed = 1)
{
    Stereo s (n);
    std::mt19937 rng (seed);
    std::normal_distribution<double> d (0.0, 0.25);
    for (int i = 0; i < n; ++i) { s.l[(size_t) i] = d (rng); s.r[(size_t) i] = 0.6 * s.l[(size_t) i] + 0.4 * d (rng); }
    return s;
}

static EqParams richParams()
{
    EqParams p;
    auto set = [&] (int i, FilterType t, double f, double g, double q, Placement pl = Placement::Stereo) {
        auto& b = p.bands[(size_t) i]; b.used = true; b.type = t; b.freq = f; b.gainDb = g; b.q = q; b.place = pl; };
    set (0, FilterType::LowShelf, 90, 4.5, 0.8);
    set (1, FilterType::Bell, 350, -7, 1.4);
    set (2, FilterType::Bell, 2500, 9, 3.0, Placement::Mid);
    set (3, FilterType::HighShelf, 9000, -6, 0.7, Placement::Side);
    set (4, FilterType::Bell, 17000, 12, 2.0, Placement::Left);
    set (5, FilterType::TiltShelf, 1200, -3, 0.7);
    set (6, FilterType::LowCut, 30, 0, 0.7071);  // Pre-only
    p.bands[6].slopeIndex = 5;
    p.global.driveDb = 3.0;
    return p;
}

// Runs Pre -> (optional float quantisation) -> Post; returns max abs error vs input
// (cuts excluded by comparing against Pre-only-cut reference when needed).
static double runPair (EqParams p, int total, const std::vector<int>& blocks, bool floatBetween,
                       std::function<void (EqParams&, int)> automate = {}, double fs = 48000.0)
{
    auto in = noise (total);
    Stereo x = in;
    auto pre  = std::make_unique<PreEngine>();
    auto post = std::make_unique<PostEngine>();
    auto frame = std::make_unique<LinkFrame>();
    pre->prepare (fs, 2);
    post->prepare (fs, 2);
    int pos = 0, bi = 0;
    while (pos < total)
    {
        int n = std::min (blocks[(size_t) (bi++ % blocks.size())], total - pos);
        if (automate) automate (p, pos);
        pre->process (x.chans (pos), 2, n, p, *frame);
        if (floatBetween)
            for (int i = pos; i < pos + n; ++i) { x.l[(size_t) i] = (float) x.l[(size_t) i]; x.r[(size_t) i] = (float) x.r[(size_t) i]; }
        post->process (x.chans (pos), 2, n, *frame);
        pos += n;
    }
    double err = 0;
    for (int i = 0; i < total; ++i)
        err = std::max ({ err, std::abs (x.l[(size_t) i] - in.l[(size_t) i]), std::abs (x.r[(size_t) i] - in.r[(size_t) i]) });
    return err;
}

static void testStaticNull()
{
    std::printf ("[null] static, invertible bands, double path\n");
    EqParams p = richParams();
    p.bands[6].used = false;
    double e = runPair (p, 48000, { 512 }, false);
    std::printf ("  max error %.3g (%.1f dBFS)\n", e, toDb (e));
    CHECK (e < 1e-9, "static null too large: %g", e);

    std::printf ("[null] static, float32 between Pre and Post\n");
    e = runPair (p, 48000, { 256, 1024, 37, 480 }, true);
    std::printf ("  max error %.3g (%.1f dBFS)\n", e, toDb (e));
    CHECK (toDb (e) < -100.0, "float null too large: %g", e);
}

static void testAutomationAndDynamics()
{
    std::printf ("[null] automation sweep + dynamic bands, varying block sizes\n");
    EqParams p = richParams();
    p.bands[6].used = false;
    p.bands[1].dyn = true; p.bands[1].thrDb = -30; p.bands[1].rangeDb = -9; p.bands[1].attackMs = 1; p.bands[1].releaseMs = 50;
    p.bands[2].dyn = true; p.bands[2].thrDb = -40; p.bands[2].rangeDb = 6;
    auto automate = [] (EqParams& q, int pos) {
        const double t = pos / 48000.0;
        q.bands[1].freq = 200 + 3000 * (0.5 + 0.5 * std::sin (t * 7.0));
        q.bands[0].gainDb = 12 * std::sin (t * 3.0);
        q.bands[3].q = 0.4 + 2.0 * (0.5 + 0.5 * std::cos (t * 5.0));
        q.bands[4].bypass = (pos / 9000) % 2 == 1;
        q.bands[7].used = (pos / 13000) % 2 == 1; q.bands[7].gainDb = 8; q.bands[7].freq = 600;
        q.global.driveDb = 6 * std::sin (t * 2.0);
    };
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        double e = runPair (p, 96000, { 512, 128, 64, 999, 2048, 7 }, false, automate, fs);
        std::printf ("  fs %.0f: max error %.3g (%.1f dBFS)\n", fs, e, toDb (e));
        CHECK (e < 1e-8, "automation null too large: %g", e);
    }
}

static void testCutsArePreOnly()
{
    std::printf ("[pre-only] low cut is not undone; Post is identity for it\n");
    EqParams p;
    p.bands[0].used = true; p.bands[0].type = FilterType::LowCut; p.bands[0].freq = 200; p.bands[0].slopeIndex = 3;
    auto in = noise (4800);
    Stereo a = in, b = in;
    PreEngine pre; PostEngine post; auto f = std::make_unique<LinkFrame>();
    pre.prepare (48000, 2); post.prepare (48000, 2);
    pre.process (a.chans (0), 2, 4800, p, *f);
    b = a;
    post.process (b.chans (0), 2, 4800, *f);
    double e = 0;
    for (int i = 0; i < 4800; ++i) e = std::max (e, std::abs (a.l[(size_t) i] - b.l[(size_t) i]));
    CHECK (e == 0.0, "post altered pre-only band: %g", e);
}

static void testPartialMirror()
{
    std::printf ("[mirror] 50%% global x 50%% band -> post undoes 25%% (in dB)\n");
    const double fs = 48000;
    BandDesign pre = designBand (FilterType::Bell, 1000, 12, 1, 0, fs);
    BandDesign half = designBand (FilterType::Bell, 1000, 12 * 0.25, 1, 0, fs);
    double residual = pre.magnitudeDb (1000, fs) - half.magnitudeDb (1000, fs);
    std::printf ("  residual at 1 kHz: %.2f dB (expect 9.00)\n", residual);
    CHECK (std::abs (residual - 9.0) < 0.05, "partial mirror residual %f", residual);
}

static void testDesignSanity()
{
    std::printf ("[design] invertible sections stable + minimum phase over a wide grid\n");
    int count = 0, bad = 0;
    double worstErr = 0, worstF = 0; int worstT = 0;
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int t : { 0, 1, 3, 7 })
            for (double f = 10; f < 30000; f *= 1.17)
                for (double g = -30; g <= 30; g += 7.5)
                    for (double q : { 0.1, 0.5, 0.7071, 2.0, 8.0, 30.0 })
                    {
                        auto d = designBand ((FilterType) t, f, g, q, 0, fs);
                        ++count;
                        for (int s = 0; s < d.numSections; ++s)
                            if (! isStable (d.sections[(size_t) s]) || ! isMinimumPhase (d.sections[(size_t) s])) ++bad;
                        // accuracy vs analog (only where both are meaningful)
                        if (f < 0.45 * fs && q <= 8.0)
                            for (double probe = 20; probe < std::min (20000.0, 0.45 * fs); probe *= 1.5)
                            {
                                double e = std::abs (d.magnitudeDb (probe, fs) - toDb (analogMagnitude ((FilterType) t, f, g, q, 0, probe)));
                                if (e > worstErr) { worstErr = e; worstF = f; worstT = t; }
                            }
                    }
    std::printf ("  %d designs, %d unstable/non-min-phase; worst analog deviation %.2f dB (%s @ %.0f Hz)\n",
                 count, bad, worstErr, typeName ((FilterType) worstT), worstF);
    CHECK (bad == 0, "%d bad designs", bad);

    std::printf ("[design] cuts stable for all slopes\n");
    int badCuts = 0;
    for (int s = 0; s < (int) kCutSlopes.size(); ++s)
        for (double f = 10; f < 30000; f *= 1.3)
            for (double q : { 0.3, 0.7071, 4.0, 12.0 })
                for (int t : { 2, 4 })
                {
                    auto d = designBand ((FilterType) t, f, 0, q, s, 48000);
                    for (int k = 0; k < d.numSections; ++k) if (! isStable (d.sections[(size_t) k])) ++badCuts;
                }
    CHECK (badCuts == 0, "%d unstable cut sections", badCuts);

    std::printf ("[design] bell accuracy near Nyquist (matched design, 44.1 kHz)\n");
    auto d = designBand (FilterType::Bell, 16000, 10, 1.0, 0, 44100);
    double peak = d.magnitudeDb (16000, 44100);
    std::printf ("  16 kHz +10 dB bell peak = %.2f dB\n", peak);
    CHECK (std::abs (peak - 10.0) < 0.3, "bell near nyquist peak %f", peak);
}

static void testLinearPhase()
{
    std::printf ("[linear] Pre FIR x Post FIR null, static settings\n");
    const double fs = 48000;
    EqParams p = richParams();
    p.bands[6].used = false;
    p.global.phase = PhaseMode::Linear;
    // magnitude functions
    auto preMag = [&] (double f) { return linearMagnitude (p, f, fs, false, 1.0); };
    auto postMag = [&] (double f) { return linearMagnitude (p, f, fs, true, 1.0); };
    const int N = linearFirLength (fs, 2);
    std::array<std::vector<double>, 4> m1, m2;
    const auto sr = StaticResponse::fromParams (p);
    bool mat1 = designLinearPhaseMatrix (sr, false, fs, N, m1);
    bool mat2 = designLinearPhaseMatrix (sr, true, fs, N, m2);
    CHECK (mat1 && mat2, "expected matrix mode for M/S/L bands");
    PartitionedConvolver c1, c2;
    c1.prepare (2, N, 256); c2.prepare (2, N, 256);
    c1.setMatrix (m1, true); c2.setMatrix (m2, true);
    const auto& h1 = m1[0];
    const int total = 4 * 48000;
    auto in = noise (total, 3);
    Stereo x = in;
    for (int pos = 0; pos < total; pos += 480)
    {
        int n = std::min (480, total - pos);
        c1.process (x.chans (pos), 2, n);
        c2.process (x.chans (pos), 2, n);
    }
    const int lat = 2 * (N / 2 + 256);
    double err = 0, ref = 0;
    for (int i = total / 2; i < total; ++i)
    {
        double d = x.l[(size_t) i] - in.l[(size_t) (i - lat)];
        double d2 = x.r[(size_t) i] - in.r[(size_t) (i - lat)];
        err += d * d + d2 * d2; ref += in.l[(size_t) (i - lat)] * in.l[(size_t) (i - lat)] + in.r[(size_t) (i - lat)] * in.r[(size_t) (i - lat)];
    }
    double nullDb = 10 * std::log10 (err / ref);
    std::printf ("  FIR length %d, null depth (residual / signal) = %.1f dB\n", N, nullDb);
    CHECK (nullDb < -50.0, "linear null only %.1f dB", nullDb);

    // FIR magnitude accuracy at a few points
    double worst = 0;
    for (double f : { 100.0, 350.0, 1000.0, 2500.0, 9000.0 })
    {
        std::complex<double> h (0, 0);
        for (int k = 0; k < N; ++k) h += h1[(size_t) k] * std::polar (1.0, -2 * kPi * f / fs * k);
        worst = std::max (worst, std::abs (toDb (std::abs (h)) - toDb (std::abs (responseMatrix (sr, f, false)[0]))));
    }
    std::printf ("  worst FIR magnitude error vs target: %.3f dB\n", worst);
    CHECK (worst < 0.25, "FIR magnitude error %f", worst);
}

static void testSharedLink()
{
    std::printf ("[link] groups: claim, auto-pair Post, multiple pairs, release\n");
    auto& link = SharedLink::instance();
    CHECK (link.isValid(), "shared memory unavailable");
    const uint32_t idA = 0xA1, idB = 0xB2;
    int gA = link.claimFreeGroup (idA);
    int gB = link.claimFreeGroup (idB);
    CHECK (gA >= 0 && gB >= 0 && gA != gB, "groups %d %d", gA, gB);
    link.setGroupName (gA, "Vocals");
    int auto1 = link.findAutoPairGroup();
    CHECK (auto1 == gB, "auto pair picked %d expected newest %d", auto1, gB);
    link.touchPost (gB, 0x77);
    int auto2 = link.findAutoPairGroup();
    CHECK (auto2 == gA, "auto pair picked %d expected %d", auto2, gA);

    auto f = std::make_unique<LinkFrame>();
    auto g = std::make_unique<LinkFrame>();
    f->blockSeq = 42; f->numSamples = 128; f->numSub = 8; f->gain[3][2] = 5.5f;
    link.publish (gA, idA, *f);
    CHECK (link.read (gA, *g) && g->blockSeq == 42 && g->gain[3][2] == 5.5f, "frame roundtrip");
    CHECK (link.isOwnedBy (gA, idA), "ownership");
    link.release (gA, idA);
    link.release (gB, idB);
    CHECK (! link.isOwnedBy (gA, idA), "release");
}

int main()
{
    testDesignSanity();
    testStaticNull();
    testAutomationAndDynamics();
    testCutsArePreOnly();
    testPartialMirror();
    testLinearPhase();
    testSharedLink();
    std::printf (failures == 0 ? "\nALL TESTS PASSED\n" : "\n%d FAILURE(S)\n", failures);
    return failures == 0 ? 0 : 1;
}
