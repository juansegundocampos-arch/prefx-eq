#include "PluginEditor.h"

namespace rq
{
ReciprocalEditor::ReciprocalEditor (ReciprocalProcessor& p)
    : AudioProcessorEditor (p), proc (p), lnf (ReciprocalProcessor::isPost), top (p), display (p)
{
    setLookAndFeel (&lnf);
    ++proc.editorsOpen;
    proc.tapIn.clear();
    proc.tapOut.clear();

    addAndMakeVisible (top);
    addAndMakeVisible (display);
    top.onRangeChanged = [this] { display.refresh(); };

    if (! ReciprocalProcessor::isPost)
    {
        bandPanel = std::make_unique<ui::BandPanel> (p);
        addAndMakeVisible (*bandPanel);
        display.onSelectionChanged = [this] (int b) { bandPanel->setBand (b); };
        bandPanel->onDelete = [this] (int b) { display.deleteBand (b); };
    }
    else
    {
        postPanel = std::make_unique<ui::PostInfoPanel> (p);
        addAndMakeVisible (*postPanel);
    }

    setResizable (true, true);
    setResizeLimits (860, 500, 2000, 1250);
    setSize (1100, ReciprocalProcessor::isPost ? 600 : 660);
    setWantsKeyboardFocus (true);
    startTimerHz (30);
}

ReciprocalEditor::~ReciprocalEditor()
{
    --proc.editorsOpen;
    setLookAndFeel (nullptr);
}

void ReciprocalEditor::paint (juce::Graphics& g) { g.fillAll (ui::col::bg); }

void ReciprocalEditor::resized()
{
    auto r = getLocalBounds();
    top.setBounds (r.removeFromTop (46));
    if (bandPanel) bandPanel->setBounds (r.removeFromBottom (128));
    if (postPanel) postPanel->setBounds (r.removeFromBottom (86));
    display.setBounds (r);
}

bool ReciprocalEditor::keyPressed (const juce::KeyPress& k)
{
    if (ReciprocalProcessor::isPost) return false;
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        display.deleteBand (display.getSelected());
        return true;
    }
    if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Z')
    {
        if (k.getModifiers().isShiftDown()) proc.undo.redo(); else proc.undo.undo();
        return true;
    }
    return false;
}

void ReciprocalEditor::timerCallback()
{
    const double fs = proc.getCurrentSampleRate();
    proc.tapIn.update (fs);
    proc.tapOut.update (fs);
    display.refresh();
    if (++tick % 6 == 0)
    {
        top.refresh();
        if (bandPanel) bandPanel->refresh();
        if (postPanel) postPanel->refresh();
    }
}

} // namespace rq
