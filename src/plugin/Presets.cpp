#include "Presets.h"
#include "Parameters.h"

namespace rq
{
using namespace params;

void PresetManager::resetAll (juce::AudioProcessorValueTreeState& s)
{
    for (auto* p : s.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto pid = rp->getParameterID();
            if (pid == id::phase || pid == id::linq) continue; // keep the user's phase choice
            rp->setValueNotifyingHost (rp->getDefaultValue());
        }
}

namespace
{
struct B
{
    FilterType t; float f, g, q; Placement pl = Placement::Stereo; bool dyn = false; float thr = -30, range = -6; int slope = 3; float mirror = 100;
};

void band (juce::AudioProcessorValueTreeState& s, int i, const B& b)
{
    setParam (s, bandId (i, "used"), 1.0f);
    setParam (s, bandId (i, "type"), (float) (int) b.t);
    setParam (s, bandId (i, "freq"), b.f);
    setParam (s, bandId (i, "gain"), b.g);
    setParam (s, bandId (i, "q"), b.q);
    setParam (s, bandId (i, "place"), (float) (int) b.pl);
    setParam (s, bandId (i, "dyn"), b.dyn ? 1.0f : 0.0f);
    setParam (s, bandId (i, "thr"), b.thr);
    setParam (s, bandId (i, "range"), b.range);
    setParam (s, bandId (i, "slope"), (float) b.slope);
    setParam (s, bandId (i, "mirror"), b.mirror);
}

std::function<void (juce::AudioProcessorValueTreeState&)> make (std::vector<B> bands, float drive = 0.0f)
{
    return [bands, drive] (juce::AudioProcessorValueTreeState& s) {
        PresetManager::resetAll (s);
        for (size_t i = 0; i < bands.size(); ++i) band (s, (int) i, bands[i]);
        setParam (s, id::drive, drive);
    };
}
} // namespace

const std::vector<PresetManager::Factory>& PresetManager::factory()
{
    static const std::vector<Factory> f {
        { "Init", "Flat. Double-click the display to add a band.", make ({}) },
        { "Vocal - Comp Ignores Mids", "The compressor hears less 1-3 kHz, so it stops clamping the presence. The Post puts it back.",
          make ({ { FilterType::Bell, 1300, -6, 0.7f }, { FilterType::Bell, 3200, -3, 1.2f } }) },
        { "Bass - Comp Ignores Sub", "No more pumping from the sub: the comp works on the body, the sub returns untouched.",
          make ({ { FilterType::LowShelf, 90, -10, 0.7f } }) },
        { "Drum Bus - Kick Proof", "Kick energy no longer drives the bus compressor.",
          make ({ { FilterType::LowShelf, 110, -7, 0.8f }, { FilterType::Bell, 60, -3, 1.4f } }) },
        { "Saturation - Air Emphasis", "Boost the top into a saturator, undo it after: cleaner highs, warmer mids.",
          make ({ { FilterType::HighShelf, 5500, 9, 0.7f } }) },
        { "Tape - Tilt Emphasis", "Classic pre/de-emphasis around 800 Hz for tape or clippers.",
          make ({ { FilterType::TiltShelf, 800, 6, 0.7f } }, -2.0f) },
        { "De-Ess Into Comp", "Dynamic cut at 7 kHz before the comp, so sibilance doesn't trigger it. Restored after.",
          make ({ { FilterType::Bell, 7200, 0, 2.0f, Placement::Stereo, true, -32, -9 } }) },
        { "Mix Bus - Mono Lows Into Comp", "Side lows pulled down before the bus comp, returned after.",
          make ({ { FilterType::LowShelf, 180, -12, 0.7f, Placement::Side } }) },
        { "Distortion - Mid Scoop Drive", "Scoop + drive into a distortion; the Post restores tone and level.",
          make ({ { FilterType::Bell, 700, -8, 0.9f }, { FilterType::LowCut, 40, 0, 0.71f, Placement::Stereo, false, -30, -6, 3 } }, 6.0f) },
    };
    return f;
}

juce::File PresetManager::userFolder()
{
    auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                 .getChildFile ("Reciprocal EQ").getChildFile ("Presets");
    d.createDirectory();
    return d;
}

juce::Array<juce::File> PresetManager::userPresets() const
{
    auto a = userFolder().findChildFiles (juce::File::findFiles, false, "*.rqpreset");
    a.sort();
    return a;
}

bool PresetManager::saveUser (const juce::String& name)
{
    auto st = state.copyState();
    st.removeProperty ("linkGroup", nullptr);
    std::unique_ptr<juce::XmlElement> xml (st.createXml());
    if (! xml) return false;
    auto file = userFolder().getChildFile (juce::File::createLegalFileName (name) + ".rqpreset");
    if (xml->writeTo (file)) { currentName = name; return true; }
    return false;
}

bool PresetManager::loadUser (const juce::File& f)
{
    auto xml = juce::parseXML (f);
    if (! xml || ! xml->hasTagName (state.state.getType())) return false;
    auto tree = juce::ValueTree::fromXml (*xml);
    for (auto* p : state.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto pid = rp->getParameterID();
            for (auto child : tree)
                if (child.getProperty ("id").toString() == pid)
                    rp->setValueNotifyingHost (rp->convertTo0to1 ((float) child.getProperty ("value")));
        }
    currentName = f.getFileNameWithoutExtension();
    return true;
}

void PresetManager::loadFactory (int index)
{
    const auto& f = factory();
    if (index < 0 || index >= (int) f.size()) return;
    f[(size_t) index].apply (state);
    currentName = f[(size_t) index].name;
}

} // namespace rq
