#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "core/Types.h"

namespace rq::params
{
juce::String bandId (int band, const char* name); // e.g. "b3_freq"

namespace id
{
inline const char* mirror = "mirror";
inline const char* drive  = "drive";
inline const char* bypass = "bypass";
inline const char* phase  = "phase";
inline const char* linq   = "linq";
}

juce::AudioProcessorValueTreeState::ParameterLayout createPreLayout();

// Fast, allocation free access to all parameters from the audio thread.
class ParamCache
{
public:
    void attach (juce::AudioProcessorValueTreeState& state);
    void read (EqParams& out) const noexcept;
    bool attached() const noexcept { return mirror != nullptr; }

private:
    struct Band
    {
        std::atomic<float>* used{}, *byp{}, *type{}, *slope{}, *place{}, *freq{}, *gain{}, *q{}, *mirror{},
            *dyn{}, *thr{}, *range{}, *att{}, *rel{};
    };
    std::array<Band, kMaxBands> bands {};
    std::atomic<float>* mirror{}, *drive{}, *bypass{}, *phase{}, *linq{};
};

// Helper for the GUI: sets a parameter from a plain (denormalised) value with host notification.
void setParam (juce::AudioProcessorValueTreeState& s, const juce::String& id, float plainValue);
float getParam (juce::AudioProcessorValueTreeState& s, const juce::String& id);

juce::StringArray typeChoices();
juce::StringArray slopeChoices();
juce::StringArray placeChoices();

} // namespace rq::params
