// Dev tool: renders the real editor (Pre or Post, depending on the linked shared code) to PNG
// while audio runs. The other side of the link is simulated with the core engine.
#include "plugin/PluginProcessor.h"
#include "gui/PluginEditor.h"
#include <random>
#include <thread>

using namespace juce;
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

static void setP (rq::ReciprocalProcessor& p, const String& id, float v) { rq::params::setParam (p.apvts, id, v); }

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    const File out (argc > 1 ? argv[1] : "/tmp/shots");
    out.createDirectory();
    const int scenario = argc > 2 ? String (argv[2]).getIntValue() : 0;
    const double fs = 48000;
    const int bs = 512;
    std::unique_ptr<rq::ReciprocalProcessor> proc (dynamic_cast<rq::ReciprocalProcessor*> (createPluginFilter()));
    proc->setPlayConfigDetails (2, 2, fs, bs);
    proc->prepareToPlay (fs, bs);

    // A shared EQ "scene"
    rq::EqParams eq;
    auto band = [&] (int i, rq::FilterType t, float f, float g, float q, rq::Placement pl = rq::Placement::Stereo) {
        auto& b = eq.bands[(size_t) i];
        b.used = true; b.type = t; b.freq = f; b.gainDb = g; b.q = q; b.place = pl;
    };
    band (0, rq::FilterType::LowCut, 32, 0, 0.71f);
    band (1, rq::FilterType::LowShelf, 110, -7, 0.8f);
    band (2, rq::FilterType::Bell, 1200, -6, 0.9f);
    band (3, rq::FilterType::Bell, 3400, 4.5f, 2.2f, rq::Placement::Mid);
    band (4, rq::FilterType::Bell, 7000, -3, 3.5f);
    band (5, rq::FilterType::HighShelf, 11000, 3.5f, 0.7f, rq::Placement::Side);
    eq.bands[4].dyn = true; eq.bands[4].thrDb = -50; eq.bands[4].rangeDb = -9; eq.bands[4].gainDb = -2;
    eq.bands[2].mirror = 0.8;
    eq.global.driveDb = 2.0;
    if (scenario == 1) eq.global.mirror = 0.6;

    std::atomic<bool> running { true };
    auto& link = rq::SharedLink::instance();
    const uint32_t fakeId = 0xC0FFEE;
    int fakeGroup = -1;

    if constexpr (! rq::ReciprocalProcessor::isPost)
    {
        for (int b = 0; b < rq::kMaxBands; ++b)
        {
            const auto& s = eq.bands[(size_t) b];
            if (! s.used) continue;
            setP (*proc, rq::params::bandId (b, "used"), 1);
            setP (*proc, rq::params::bandId (b, "type"), (float) (int) s.type);
            setP (*proc, rq::params::bandId (b, "freq"), (float) s.freq);
            setP (*proc, rq::params::bandId (b, "gain"), (float) s.gainDb);
            setP (*proc, rq::params::bandId (b, "q"), (float) s.q);
            setP (*proc, rq::params::bandId (b, "place"), (float) (int) s.place);
            setP (*proc, rq::params::bandId (b, "mirror"), (float) s.mirror * 100.0f);
            setP (*proc, rq::params::bandId (b, "dyn"), s.dyn ? 1.0f : 0.0f);
            setP (*proc, rq::params::bandId (b, "thr"), (float) s.thrDb);
            setP (*proc, rq::params::bandId (b, "range"), (float) s.rangeDb);
        }
        setP (*proc, rq::params::id::drive, (float) eq.global.driveDb);
        setP (*proc, rq::params::id::mirror, (float) eq.global.mirror * 100.0f);
        proc->presets.currentName = "Vocal - Comp Ignores Mids";
    }
    else
    {
        fakeGroup = link.claimFreeGroup (fakeId);
        link.setGroupName (fakeGroup, "Lead Vocal");
    }

    std::thread audio ([&] {
        std::mt19937 rng (3);
        std::normal_distribution<float> d (0, 0.12f);
        AudioBuffer<float> b (2, bs);
        MidiBuffer m;
        rq::PreEngine fakePre;
        fakePre.prepare (fs, 2);
        auto frame = std::make_unique<rq::LinkFrame>();
        std::vector<double> l (bs), r (bs);
        double phase = 0;
        int k = 0;
        while (running)
        {
            for (int i = 0; i < bs; ++i)
            {
                // pinkish noise + a little tone, with level swings so dynamics move
                phase += 2 * 3.14159 * 220 / fs;
                const float env = 0.6f + 0.4f * std::sin ((float) (k * bs + i) * 0.00008f);
                const float v = (d (rng) + 0.15f * (float) std::sin (phase)) * env;
                b.setSample (0, i, v);
                b.setSample (1, i, v * 0.8f + d (rng) * 0.2f);
            }
            if constexpr (rq::ReciprocalProcessor::isPost)
            {
                for (int i = 0; i < bs; ++i) { l[(size_t) i] = b.getSample (0, i); r[(size_t) i] = b.getSample (1, i); }
                double* ch[2] = { l.data(), r.data() };
                frame->blockSeq = (uint64_t) ++k;
                fakePre.process (ch, 2, bs, eq, *frame);
                link.publish (fakeGroup, fakeId, *frame);
                for (int i = 0; i < bs; ++i) { b.setSample (0, i, (float) l[(size_t) i] * 0.7f); b.setSample (1, i, (float) r[(size_t) i] * 0.7f); }
            }
            else
            {
                ++k;
                const int g = proc->linkStatus().group;
                if (g >= 0) link.touchPost (g, fakeId);
            }
            proc->processBlock (b, m);
            std::this_thread::sleep_for (std::chrono::milliseconds (5));
        }
    });

    std::unique_ptr<AudioProcessorEditor> ed (proc->createEditor());
    for (int i = 0; i < 60; ++i) MessageManager::getInstance()->runDispatchLoopUntil (25);
    if constexpr (! rq::ReciprocalProcessor::isPost)
    {
        for (auto* c : ed->getChildren())
            if (auto* disp = dynamic_cast<rq::ui::EqDisplay*> (c))
                disp->setSelected (4);
    }
    for (int i = 0; i < 30; ++i) MessageManager::getInstance()->runDispatchLoopUntil (25);
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.5f);
    const auto file = out.getChildFile (String (rq::ReciprocalProcessor::isPost ? "post" : "pre") + (scenario ? String (scenario) : String()) + ".png");
    file.deleteFile();
    FileOutputStream os (file);
    PNGImageFormat().writeImageToStream (img, os);
    std::printf ("wrote %s\n", file.getFullPathName().toRawUTF8());
    running = false;
    audio.join();
    ed.reset();
    if (fakeGroup >= 0) link.release (fakeGroup, fakeId);
    return 0;
}
