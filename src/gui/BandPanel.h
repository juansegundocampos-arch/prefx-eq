#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/PluginProcessor.h"

namespace rq::ui
{
class Knob : public juce::Component
{
public:
    Knob (const juce::String& label, juce::Colour colour, bool bipolar = false);
    void attach (juce::AudioProcessorValueTreeState& s, const juce::String& paramId);
    void detach();
    void setColour (juce::Colour c);
    void paint (juce::Graphics&) override;
    void resized() override;
    juce::Slider slider;

private:
    juce::String label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// Bottom strip of the Pre: selected band editor + global mirror / drive.
class BandPanel : public juce::Component
{
public:
    explicit BandPanel (ReciprocalProcessor&);
    void setBand (int b);
    void refresh();   // enablement, called at a few Hz
    std::function<void (int)> onDelete;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    ReciprocalProcessor& proc;
    int band = -1;
    juce::ComboBox type, slope, place;
    Knob freq { "FREQ", juce::Colours::white }, gain { "GAIN", juce::Colours::white, true }, q { "Q", juce::Colours::white },
        mirror { "MIRROR", juce::Colours::white };
    Knob thr { "THRESH", juce::Colours::white }, range { "RANGE", juce::Colours::white, true },
        att { "ATTACK", juce::Colours::white }, rel { "RELEASE", juce::Colours::white };
    Knob gMirror { "MIRROR", juce::Colours::white }, drive { "DRIVE", juce::Colours::white, true };
    juce::TextButton dyn { "DYNAMIC" }, byp { "BYPASS" }, del { "DELETE" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> typeA, slopeA, placeA;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> dynA, bypA;
    juce::Rectangle<int> bandArea, dynArea, globalArea;
    bool preOnly = false;
};

// Bottom strip of the Post: read-only summary of what is mirrored.
class PostInfoPanel : public juce::Component
{
public:
    explicit PostInfoPanel (ReciprocalProcessor& p);
    void refresh();
    void paint (juce::Graphics&) override;

private:
    ReciprocalProcessor& proc;
    std::unique_ptr<LinkFrame> frame;
    bool linked = false;
};

} // namespace rq::ui
