#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/PluginProcessor.h"

namespace rq::ui
{
class TopBar : public juce::Component
{
public:
    explicit TopBar (ReciprocalProcessor&);
    void refresh();
    std::function<void()> onRangeChanged;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void showLinkMenu();
    void showPresetMenu();
    void savePresetDialog();

    ReciprocalProcessor& proc;
    const bool post;
    LinkStatus status;
    juce::TextButton linkBtn, presetBtn, aBtn { "A" }, bBtn { "B" }, copyBtn { "A>B" }, undoBtn { "UNDO" }, redoBtn { "REDO" },
        bypassBtn { "BYPASS PAIR" };
    juce::ComboBox phase, quality, range;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> phaseA, qualityA;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassA;
    juce::Rectangle<int> statusArea, logoArea;
    std::unique_ptr<juce::AlertWindow> saveWindow;
};

} // namespace rq::ui
