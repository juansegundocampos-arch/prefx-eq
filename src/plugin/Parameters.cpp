#include "Parameters.h"

namespace rq::params
{
juce::String bandId (int band, const char* name) { return "b" + juce::String (band + 1) + "_" + name; }

juce::StringArray typeChoices()
{
    juce::StringArray s;
    for (int i = 0; i < (int) FilterType::NumTypes; ++i) s.add (typeName ((FilterType) i));
    return s;
}

juce::StringArray slopeChoices()
{
    juce::StringArray s;
    for (int v : kCutSlopes) s.add (juce::String (v) + " dB/oct");
    return s;
}

juce::StringArray placeChoices()
{
    juce::StringArray s;
    for (int i = 0; i < (int) Placement::NumPlacements; ++i) s.add (placementName ((Placement) i));
    return s;
}

static juce::NormalisableRange<float> logRange (float lo, float hi, float centre)
{
    juce::NormalisableRange<float> r (lo, hi);
    r.setSkewForCentre (centre);
    return r;
}

juce::AudioProcessorValueTreeState::ParameterLayout createPreLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto pct  = AudioParameterFloatAttributes().withLabel ("%")
                  .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " %"; });
    auto db   = AudioParameterFloatAttributes().withLabel ("dB")
                  .withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; });
    auto hz   = AudioParameterFloatAttributes().withLabel ("Hz")
                  .withStringFromValueFunction ([] (float v, int) {
                      return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (v, 1) + " Hz"; });
    auto ms   = AudioParameterFloatAttributes().withLabel ("ms")
                  .withStringFromValueFunction ([] (float v, int) { return v < 10.0f ? String (v, 1) + " ms" : String (roundToInt (v)) + " ms"; });
    auto qf   = AudioParameterFloatAttributes()
                  .withStringFromValueFunction ([] (float v, int) { return String (v, v < 10.0f ? 2 : 1); });

    auto global = std::make_unique<AudioProcessorParameterGroup> ("global", "Global", "|");
    global->addChild (std::make_unique<AudioParameterFloat> (ParameterID { id::mirror, 1 }, "Mirror Amount",
                                                             NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f, pct));
    global->addChild (std::make_unique<AudioParameterFloat> (ParameterID { id::drive, 1 }, "Drive",
                                                             NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f, db));
    global->addChild (std::make_unique<AudioParameterBool> (ParameterID { id::bypass, 1 }, "Bypass Pair", false));
    global->addChild (std::make_unique<AudioParameterChoice> (ParameterID { id::phase, 1 }, "Phase Mode",
                                                              StringArray { "Zero Latency", "Linear Phase" }, 0));
    global->addChild (std::make_unique<AudioParameterChoice> (ParameterID { id::linq, 1 }, "Linear Quality",
                                                              StringArray { "Low", "Medium", "High" }, 1));
    layout.add (std::move (global));

    for (int b = 0; b < kMaxBands; ++b)
    {
        const String n = "Band " + String (b + 1) + " ";
        auto g = std::make_unique<AudioProcessorParameterGroup> ("band" + String (b + 1), "Band " + String (b + 1), "|");
        g->addChild (std::make_unique<AudioParameterBool> (ParameterID { bandId (b, "used"), 1 }, n + "Used", false));
        g->addChild (std::make_unique<AudioParameterBool> (ParameterID { bandId (b, "byp"), 1 }, n + "Bypass", false));
        g->addChild (std::make_unique<AudioParameterChoice> (ParameterID { bandId (b, "type"), 1 }, n + "Shape", typeChoices(), 0));
        g->addChild (std::make_unique<AudioParameterChoice> (ParameterID { bandId (b, "slope"), 1 }, n + "Slope", slopeChoices(), 3));
        g->addChild (std::make_unique<AudioParameterChoice> (ParameterID { bandId (b, "place"), 1 }, n + "Placement", placeChoices(), 0));
        g->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "freq"), 1 }, n + "Frequency",
                                                            logRange (10.0f, 30000.0f, 1000.0f), 1000.0f, hz));
        g->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "gain"), 1 }, n + "Gain",
                                                            NormalisableRange<float> (-30.0f, 30.0f, 0.01f), 0.0f, db));
        g->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "q"), 1 }, n + "Q",
                                                            logRange (0.025f, 40.0f, 1.0f), 1.0f, qf));
        g->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "mirror"), 1 }, n + "Mirror",
                                                            NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f, pct));
        g->addChild (std::make_unique<AudioParameterBool> (ParameterID { bandId (b, "dyn"), 1 }, n + "Dynamic", false));
        g->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "thr"), 1 }, n + "Threshold",
                                                            NormalisableRange<float> (-80.0f, 0.0f, 0.1f), -30.0f, db));
        g->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "range"), 1 }, n + "Dyn Range",
                                                            NormalisableRange<float> (-30.0f, 30.0f, 0.1f), -6.0f, db));
        g->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "att"), 1 }, n + "Attack",
                                                            logRange (0.1f, 500.0f, 10.0f), 10.0f, ms));
        g->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "rel"), 1 }, n + "Release",
                                                            logRange (5.0f, 5000.0f, 150.0f), 150.0f, ms));
        layout.add (std::move (g));
    }
    return layout;
}

void ParamCache::attach (juce::AudioProcessorValueTreeState& s)
{
    auto p = [&] (const juce::String& i) { return s.getRawParameterValue (i); };
    mirror = p (id::mirror); drive = p (id::drive); bypass = p (id::bypass); phase = p (id::phase); linq = p (id::linq);
    for (int b = 0; b < kMaxBands; ++b)
    {
        auto& x = bands[(size_t) b];
        x.used = p (bandId (b, "used")); x.byp = p (bandId (b, "byp")); x.type = p (bandId (b, "type"));
        x.slope = p (bandId (b, "slope")); x.place = p (bandId (b, "place")); x.freq = p (bandId (b, "freq"));
        x.gain = p (bandId (b, "gain")); x.q = p (bandId (b, "q")); x.mirror = p (bandId (b, "mirror"));
        x.dyn = p (bandId (b, "dyn")); x.thr = p (bandId (b, "thr")); x.range = p (bandId (b, "range"));
        x.att = p (bandId (b, "att")); x.rel = p (bandId (b, "rel"));
    }
}

void ParamCache::read (EqParams& o) const noexcept
{
    o.global.mirror     = mirror->load() * 0.01;
    o.global.driveDb    = drive->load();
    o.global.bypass     = bypass->load() > 0.5f;
    o.global.phase      = (PhaseMode) juce::jlimit (0, 1, (int) phase->load());
    o.global.linQuality = juce::jlimit (0, 2, (int) linq->load());
    for (int b = 0; b < kMaxBands; ++b)
    {
        const auto& x = bands[(size_t) b];
        auto& d       = o.bands[(size_t) b];
        d.used      = x.used->load() > 0.5f;
        d.bypass    = x.byp->load() > 0.5f;
        d.type      = (FilterType) juce::jlimit (0, (int) FilterType::NumTypes - 1, (int) x.type->load());
        d.slopeIndex = juce::jlimit (0, (int) kCutSlopes.size() - 1, (int) x.slope->load());
        d.place     = (Placement) juce::jlimit (0, (int) Placement::NumPlacements - 1, (int) x.place->load());
        d.freq      = x.freq->load();
        d.gainDb    = x.gain->load();
        d.q         = x.q->load();
        d.mirror    = x.mirror->load() * 0.01;
        d.dyn       = x.dyn->load() > 0.5f;
        d.thrDb     = x.thr->load();
        d.rangeDb   = x.range->load();
        d.attackMs  = x.att->load();
        d.releaseMs = x.rel->load();
    }
}

void setParam (juce::AudioProcessorValueTreeState& s, const juce::String& i, float v)
{
    if (auto* p = s.getParameter (i))
    {
        const float n = p->convertTo0to1 (v);
        if (std::abs (p->getValue() - n) > 1.0e-7f)
            p->setValueNotifyingHost (n);
    }
}

float getParam (juce::AudioProcessorValueTreeState& s, const juce::String& i)
{
    if (auto* p = s.getRawParameterValue (i)) return p->load();
    return 0.0f;
}

} // namespace rq::params
