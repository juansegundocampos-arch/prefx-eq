#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "plugin/PluginProcessor.h"
#include "LookAndFeel.h"
#include "EqDisplay.h"
#include "BandPanel.h"
#include "TopBar.h"

namespace rq
{
class ReciprocalEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ReciprocalEditor (ReciprocalProcessor&);
    ~ReciprocalEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;

    ReciprocalProcessor& proc;
    ui::LookAndFeel lnf;
    ui::TopBar top;
    ui::EqDisplay display;
    std::unique_ptr<ui::BandPanel> bandPanel;
    std::unique_ptr<ui::PostInfoPanel> postPanel;
    juce::TooltipWindow tips { this, 600 };
    int tick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReciprocalEditor)
};

} // namespace rq
