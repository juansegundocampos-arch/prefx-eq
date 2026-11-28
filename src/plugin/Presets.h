#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace rq
{
class PresetManager
{
public:
    explicit PresetManager (juce::AudioProcessorValueTreeState& s) : state (s) {}

    struct Factory
    {
        juce::String name, description;
        std::function<void (juce::AudioProcessorValueTreeState&)> apply;
    };
    static const std::vector<Factory>& factory();

    static juce::File userFolder();
    juce::Array<juce::File> userPresets() const;
    bool saveUser (const juce::String& name);
    bool loadUser (const juce::File& f);
    void loadFactory (int index);
    static void resetAll (juce::AudioProcessorValueTreeState& s);

    juce::String currentName { "Init" };

private:
    juce::AudioProcessorValueTreeState& state;
};

} // namespace rq
