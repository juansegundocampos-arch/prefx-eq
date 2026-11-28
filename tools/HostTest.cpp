// Integration test: loads the two real VST3 binaries (separate shared libraries, like a DAW),
// runs Pre -> [compressor] -> Post, checks the null and renders the editors to PNG.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <random>

using namespace juce;

static std::unique_ptr<AudioPluginInstance> load (AudioPluginFormatManager& fm, const String& path, double fs, int bs)
{
    OwnedArray<PluginDescription> types;
    VST3PluginFormat fmt;
    fmt.findAllTypesForFile (types, path);
    if (types.isEmpty()) { std::printf ("no plugin in %s\n", path.toRawUTF8()); return {}; }
    String err;
    auto p = fm.createPluginInstance (*types[0], fs, bs, err);
    if (! p) std::printf ("load error: %s\n", err.toRawUTF8());
    return p;
}

static AudioProcessorParameter* findParam (AudioPluginInstance& p, const String& name)
{
    for (auto* q : p.getParameters())
        if (q->getName (100) == name) return q;
    std::printf ("param not found: %s\n", name.toRawUTF8());
    return nullptr;
}

static void setPlain (AudioPluginInstance& p, const String& name, float plain, float lo, float hi, bool log = false, float centre = 0)
{
    if (auto* q = findParam (p, name))
    {
        float n = (plain - lo) / (hi - lo);
        if (log)
        {
            // JUCE skew-for-centre mapping
            const float skew = std::log (0.5f) / std::log ((centre - lo) / (hi - lo));
            n = std::pow ((plain - lo) / (hi - lo), skew);
        }
        q->setValueNotifyingHost (jlimit (0.0f, 1.0f, n));
    }
}

struct Comp  // simple feed-forward compressor, the "FX in the middle"
{
    float env = 0;
    void process (AudioBuffer<float>& b, double fs)
    {
        const float att = std::exp (-1.0f / (0.003f * (float) fs)), rel = std::exp (-1.0f / (0.1f * (float) fs));
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            float lvl = 0;
            for (int c = 0; c < b.getNumChannels(); ++c) lvl = jmax (lvl, std::abs (b.getSample (c, i)));
            env = lvl > env ? att * env + (1 - att) * lvl : rel * env + (1 - rel) * lvl;
            const float db = Decibels::gainToDecibels (env, -120.0f);
            const float gr = db > -20.0f ? (db + 20.0f) * (1.0f - 1.0f / 4.0f) : 0.0f;
            const float g = Decibels::decibelsToGain (-gr);
            for (int c = 0; c < b.getNumChannels(); ++c) b.setSample (c, i, b.getSample (c, i) * g);
        }
    }
};

static double run (AudioPluginInstance& pre, AudioPluginInstance& post, bool comp, int seconds, double fs, int bs, double* outRms = nullptr)
{
    std::mt19937 rng (7);
    std::normal_distribution<float> d (0, 0.2f);
    AudioBuffer<float> b (2, bs);
    MidiBuffer m;
    Comp c;
    double err = 0, sig = 0;
    const int lat = pre.getLatencySamples() + post.getLatencySamples();
    std::vector<float> hist ((size_t) (seconds * fs + bs) + (size_t) lat, 0.0f);
    int pos = 0;
    const int blocks = (int) (seconds * fs / bs);
    for (int k = 0; k < blocks; ++k)
    {
        for (int i = 0; i < bs; ++i)
        {
            const float v = d (rng) * (0.5f + 0.5f * std::sin ((float) (pos + i) * 0.0003f));
            b.setSample (0, i, v);
            b.setSample (1, i, v * 0.7f + d (rng) * 0.1f);
            hist[(size_t) (pos + i)] = b.getSample (0, i);
        }
        pre.processBlock (b, m);
        if (comp) c.process (b, fs);
        post.processBlock (b, m);
        if (k > blocks / 2)
            for (int i = 0; i < bs; ++i)
            {
                const int src = pos + i - lat;
                if (src < 0) continue;
                const double e = b.getSample (0, i) - hist[(size_t) src];
                err += e * e;
                sig += (double) hist[(size_t) src] * hist[(size_t) src];
            }
        pos += bs;
    }
    if (outRms) *outRms = sig;
    return 10.0 * std::log10 (err / jmax (sig, 1e-20) + 1e-30);
}

static void snapshot (AudioPluginInstance& p, const File& file, std::function<void (AudioProcessorEditor&)> prep = {})
{
    std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
    if (! ed) { std::printf ("no editor\n"); return; }
    ed->setSize (ed->getWidth(), ed->getHeight());
    // let the editor timers run so analyzer + curves update
    for (int i = 0; i < 40; ++i) MessageManager::getInstance()->runDispatchLoopUntil (25);
    if (prep) prep (*ed);
    for (int i = 0; i < 10; ++i) MessageManager::getInstance()->runDispatchLoopUntil (25);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    FileOutputStream os (file);
    PNGImageFormat().writeImageToStream (img, os);
    std::printf ("wrote %s (%dx%d)\n", file.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    if (argc < 4) { std::printf ("usage: HostTest pre.vst3 post.vst3 outdir\n"); return 2; }
    AudioPluginFormatManager fm;
    fm.addDefaultFormats();
    const double fs = 48000;
    const int bs = 512;
    auto pre  = load (fm, argv[1], fs, bs);
    auto post = load (fm, argv[2], fs, bs);
    if (! pre || ! post) return 1;
    for (auto* p : { pre.get(), post.get() })
    {
        p->setPlayConfigDetails (2, 2, fs, bs);
        p->prepareToPlay (fs, bs);
    }
    int failures = 0;

    // Configure a vocal-ish EQ on the Pre via host parameters.
    auto band = [&] (int i, int type, float f, float g, float q, int place = 0) {
        const String n = "Band " + String (i) + " ";
        findParam (*pre, n + "Used")->setValueNotifyingHost (1.0f);
        findParam (*pre, n + "Shape")->setValueNotifyingHost ((float) type / 7.0f);
        findParam (*pre, n + "Placement")->setValueNotifyingHost ((float) place / 4.0f);
        setPlain (*pre, n + "Frequency", f, 10, 30000, true, 1000);
        setPlain (*pre, n + "Gain", g, -30, 30);
        setPlain (*pre, n + "Q", q, 0.025f, 40, true, 1);
    };
    band (1, 1, 110, -8, 0.8f);         // low shelf
    band (2, 0, 1200, -6, 0.9f);        // bell
    band (3, 0, 3500, 5, 2.5f, 3);      // bell, mid
    band (4, 3, 9000, 4, 0.7f, 4);      // high shelf, side
    band (5, 2, 35, 0, 0.71f);          // low cut (pre only)

    // Pre-only cut means a perfect null is impossible with band 5 on; test without it first.
    findParam (*pre, "Band 5 Used")->setValueNotifyingHost (0.0f);
    run (*pre, *post, false, 1, fs, bs); // warm up link
    double nullDb = run (*pre, *post, false, 3, fs, bs);
    std::printf ("[host] zero latency, nothing between Pre and Post: residual %.1f dB\n", nullDb);
    if (nullDb > -100) { std::printf ("  FAIL\n"); ++failures; }

    double withComp = run (*pre, *post, true, 3, fs, bs);
    std::printf ("[host] with a compressor in between: difference vs dry %.1f dB (should be clearly audible, comp is working)\n", withComp);

    // mirror 0 -> post does nothing -> residual should be large
    setPlain (*pre, "Mirror Amount", 0, 0, 100);
    double noMirror = run (*pre, *post, false, 2, fs, bs);
    std::printf ("[host] global mirror 0%%: residual %.1f dB (expected: EQ fully audible)\n", noMirror);
    if (noMirror < -30) { std::printf ("  FAIL\n"); ++failures; }
    setPlain (*pre, "Mirror Amount", 100, 0, 100);

    // linear phase
    findParam (*pre, "Phase Mode")->setValueNotifyingHost (1.0f);
    run (*pre, *post, false, 1, fs, bs);
    for (int i = 0; i < 50; ++i) MessageManager::getInstance()->runDispatchLoopUntil (20); // FIR worker + latency update
    run (*pre, *post, false, 1, fs, bs);
    std::printf ("[host] linear phase latency: pre %d, post %d samples\n", pre->getLatencySamples(), post->getLatencySamples());
    double linNull = run (*pre, *post, false, 3, fs, bs);
    std::printf ("[host] linear phase, nothing between: residual %.1f dB\n", linNull);
    if (linNull > -50) { std::printf ("  FAIL\n"); ++failures; }
    findParam (*pre, "Phase Mode")->setValueNotifyingHost (0.0f);
    for (int i = 0; i < 20; ++i) MessageManager::getInstance()->runDispatchLoopUntil (20);
    run (*pre, *post, false, 1, fs, bs);

    // Make the screenshot interesting: dynamic band + low cut on, analyzer running.
    findParam (*pre, "Band 5 Used")->setValueNotifyingHost (1.0f);
    findParam (*pre, "Band 2 Dynamic")->setValueNotifyingHost (1.0f);
    band (6, 0, 6800, -4, 3.0f);
    findParam (*pre, "Band 6 Dynamic")->setValueNotifyingHost (1.0f);
    setPlain (*pre, "Band 6 Threshold", -45, -80, 0);
    setPlain (*pre, "Band 6 Dyn Range", -8, -30, 30);
    setPlain (*pre, "Drive", 3, -24, 24);

    // keep audio flowing on a background thread while editors render
    std::atomic<bool> running { true };
    std::thread audio ([&] {
        while (running) { run (*pre, *post, true, 1, fs, bs); }
    });
    const File out (argv[3]);
    out.createDirectory();
    snapshot (*pre, out.getChildFile ("pre.png"), [] (AudioProcessorEditor& ed) {
        // select band 2 by clicking its node area is not trivial; simulate via component search
        if (auto* d = ed.getChildComponent (1))
        {
            juce::MouseEvent* none = nullptr; (void) none;
            (void) d;
        }
    });
    snapshot (*post, out.getChildFile ("post.png"));
    running = false;
    audio.join();

    pre->releaseResources();
    post->releaseResources();
    std::printf (failures == 0 ? "HOST TEST PASSED\n" : "HOST TEST FAILED (%d)\n", failures);
    return failures == 0 ? 0 : 1;
}
