#include "BandPanel.h"
#include "LookAndFeel.h"

namespace rq::ui
{
using namespace juce;

// ===================================================================== Knob
Knob::Knob (const String& l, Colour c, bool bipolar) : label (l)
{
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
    slider.setMouseDragSensitivity (180);
    slider.getProperties().set ("bipolar", bipolar);
    slider.onValueChange = [this] { repaint(); };
    setColour (c);
    addAndMakeVisible (slider);
}

void Knob::setColour (Colour c)
{
    slider.setColour (Slider::rotarySliderFillColourId, c);
    repaint();
}

void Knob::attach (AudioProcessorValueTreeState& s, const String& id)
{
    att.reset();
    att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    if (auto* p = s.getParameter (id))
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    repaint();
}

void Knob::detach() { att.reset(); }

void Knob::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (14);
    r.removeFromBottom (19);
    slider.setBounds (r);
}

void Knob::paint (Graphics& g)
{
    g.setFont (ui::label (10.5f));
    g.setColour (isEnabled() ? col::dim : col::faint);
    g.drawText (label, getLocalBounds().removeFromTop (14), Justification::centred);
    // value readout: small recessed display
    auto box = getLocalBounds().removeFromBottom (17).toFloat().withSizeKeepingCentre (jmin (66.0f, (float) getWidth() - 4.0f), 16.0f);
    g.setColour (Colour (0xff07080b));
    g.fillRoundedRectangle (box, 2.5f);
    g.setColour (Colours::white.withAlpha (0.05f));
    g.drawRoundedRectangle (box.reduced (0.5f), 2.5f, 1.0f);
    g.setFont (fontW (12.0f, W::Medium));
    g.setColour (isEnabled() ? slider.findColour (Slider::rotarySliderFillColourId).interpolatedWith (col::text, 0.55f) : col::faint);
    g.drawText (slider.getTextFromValue (slider.getValue()), box, Justification::centred);
}

// ===================================================================== BandPanel
BandPanel::BandPanel (ReciprocalProcessor& p) : proc (p)
{
    type.addItemList (params::typeChoices(), 1);
    slope.addItemList (params::slopeChoices(), 1);
    place.addItemList (params::placeChoices(), 1);
    for (auto* c : { &type, &slope, &place }) addAndMakeVisible (*c);
    for (auto* k : { &freq, &gain, &q, &mirror, &thr, &range, &att, &rel, &gMirror, &drive }) addAndMakeVisible (*k);
    for (auto* b : { &dyn, &byp, &del }) addAndMakeVisible (*b);
    dyn.setClickingTogglesState (true);
    byp.setClickingTogglesState (true);
    del.onClick = [this] { if (onDelete && band >= 0) onDelete (band); };
    type.setTooltip ("Filter shape. Cuts, notch and band pass are Pre-only: the Post cannot undo them.");
    place.setTooltip ("Where the band acts: both channels, left, right, mid or side.");
    mirror.slider.setTooltip ("How much of this band the Post undoes after your FX.");
    gMirror.slider.setTooltip ("Global amount the Post undoes (multiplies every band's mirror).");
    drive.slider.setTooltip ("Gain into your FX. The Post removes it again (scaled by the global mirror).");

    gMirror.attach (proc.apvts, params::id::mirror);
    drive.attach (proc.apvts, params::id::drive);
    gMirror.setColour (col::post);
    drive.setColour (col::pre);
    setBand (-1);
}

void BandPanel::setBand (int b)
{
    band = b;
    typeA.reset(); slopeA.reset(); placeA.reset(); dynA.reset(); bypA.reset();
    const bool has = b >= 0;
    for (auto* c : std::initializer_list<Component*> { &type, &slope, &place, &freq, &gain, &q, &mirror, &thr, &range, &att, &rel, &dyn, &byp, &del })
        c->setVisible (has);
    if (! has) { repaint(); return; }

    auto& s = proc.apvts;
    using A = AudioProcessorValueTreeState;
    typeA  = std::make_unique<A::ComboBoxAttachment> (s, params::bandId (b, "type"), type);
    slopeA = std::make_unique<A::ComboBoxAttachment> (s, params::bandId (b, "slope"), slope);
    placeA = std::make_unique<A::ComboBoxAttachment> (s, params::bandId (b, "place"), place);
    dynA   = std::make_unique<A::ButtonAttachment> (s, params::bandId (b, "dyn"), dyn);
    bypA   = std::make_unique<A::ButtonAttachment> (s, params::bandId (b, "byp"), byp);
    freq.attach (s, params::bandId (b, "freq"));
    gain.attach (s, params::bandId (b, "gain"));
    q.attach (s, params::bandId (b, "q"));
    mirror.attach (s, params::bandId (b, "mirror"));
    thr.attach (s, params::bandId (b, "thr"));
    range.attach (s, params::bandId (b, "range"));
    att.attach (s, params::bandId (b, "att"));
    rel.attach (s, params::bandId (b, "rel"));
    const auto c = col::band (b);
    for (auto* k : { &freq, &gain, &q, &thr, &range, &att, &rel }) k->setColour (c);
    mirror.setColour (col::post);
    dyn.setColour (TextButton::buttonOnColourId, c);
    byp.setColour (TextButton::buttonOnColourId, col::danger);
    refresh();
    resized();
    repaint();
}

void BandPanel::refresh()
{
    if (band < 0) return;
    const auto t = (FilterType) (int) params::getParam (proc.apvts, params::bandId (band, "type"));
    const bool linear = params::getParam (proc.apvts, params::id::phase) > 0.5f;
    const bool dynOn = params::getParam (proc.apvts, params::bandId (band, "dyn")) > 0.5f;
    preOnly = ! isInvertible (t);
    gain.setEnabled (hasGain (t));
    slope.setEnabled (usesSlope (t));
    mirror.setEnabled (! preOnly);
    dyn.setEnabled (hasGain (t) && ! linear);
    for (auto* k : { &thr, &range, &att, &rel }) k->setEnabled (dynOn && hasGain (t) && ! linear);
    dyn.setTooltip (linear ? "Dynamic bands are static in linear phase mode" : "Make this band react to the level in its own region");
    repaint();
}

void BandPanel::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    globalArea = r.removeFromRight (190);
    r.removeFromRight (12);
    gMirror.setBounds (globalArea.withTrimmedTop (16).removeFromLeft (95));
    drive.setBounds (globalArea.withTrimmedTop (16).removeFromRight (95));

    bandArea = r;
    auto left = r.removeFromLeft (150);
    left.removeFromTop (22);
    type.setBounds (left.removeFromTop (24));
    left.removeFromTop (5);
    auto row = left.removeFromTop (24);
    slope.setBounds (row.removeFromLeft (74));
    row.removeFromLeft (4);
    place.setBounds (row);
    left.removeFromTop (5);
    auto row2 = left.removeFromTop (24);
    byp.setBounds (row2.removeFromLeft (72));
    row2.removeFromLeft (4);
    del.setBounds (row2);

    r.removeFromLeft (10);
    const int kw = jmin (78, r.getWidth() / 9);
    for (auto* k : { &freq, &gain, &q, &mirror }) k->setBounds (r.removeFromLeft (kw));
    r.removeFromLeft (14);
    dynArea = r;
    dyn.setBounds (r.removeFromLeft (80).withSizeKeepingCentre (80, 26));
    r.removeFromLeft (6);
    for (auto* k : { &thr, &range, &att, &rel }) k->setBounds (r.removeFromLeft (kw));
}

void BandPanel::paint (Graphics& g)
{
    g.setGradientFill (ColourGradient (Colour (0xff151922), 0, 0, Colour (0xff0d0f14), 0, (float) getHeight(), false));
    g.fillAll();
    g.setColour (Colours::white.withAlpha (0.06f));
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());
    auto card = [&] (Rectangle<float> r, Colour tint) {
        g.setColour (Colours::black.withAlpha (0.25f));
        g.fillRoundedRectangle (r.translated (0, 1.5f), 4.0f);
        g.setGradientFill (ColourGradient (Colour (0xff1c212b), 0, r.getY(), Colour (0xff14171e), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (tint.withAlpha (0.22f));
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    };
    if (band >= 0)
    {
        const auto bc = col::band (band);
        card (bandArea.toFloat().withRight ((float) dynArea.getX() - 8.0f).expanded (6, 4), bc);
        card (dynArea.toFloat().expanded (6, 4), bc);
    }
    card (globalArea.toFloat().expanded (4, 2), col::post);

    // global section
    auto ga = globalArea.toFloat();
    g.setFont (ui::label (10.5f));
    g.setColour (col::post);
    g.drawText (juce::String (juce::CharPointer_UTF8 ("GLOBAL  \xc2\xb7  POST UNDOES")), ga.removeFromTop (14), Justification::centred);

    if (band < 0)
    {
        g.setColour (col::dim);
        g.setFont (font (14.0f));
        g.drawText ("Select a band, or double-click the display to create one.", bandArea, Justification::centred);
        return;
    }
    const auto c = col::band (band);
    auto head = bandArea.withWidth (150).removeFromTop (20).toFloat();
    g.setColour (c);
    g.fillEllipse (head.removeFromLeft (18).reduced (1));
    g.setFont (ui::label (14.0f));
    g.drawText ("  BAND " + String (band + 1), head, Justification::centredLeft);
    if (preOnly)
    {
        auto badge = Rectangle<float> (head.getRight() - 62, head.getY() + 2, 62, 16);
        g.setColour (col::dim.withAlpha (0.25f));
        g.fillRoundedRectangle (badge, 8.0f);
        g.setColour (col::text);
        g.setFont (ui::label (10.0f));
        g.drawText ("PRE ONLY", badge, Justification::centred);
    }
}

// ===================================================================== PostInfoPanel
PostInfoPanel::PostInfoPanel (ReciprocalProcessor& p) : proc (p) { frame = std::make_unique<LinkFrame>(); }

void PostInfoPanel::refresh()
{
    linked = proc.getUiFrame (*frame);
    repaint();
}

void PostInfoPanel::paint (Graphics& g)
{
    g.setGradientFill (ColourGradient (Colour (0xff151922), 0, 0, Colour (0xff0d0f14), 0, (float) getHeight(), false));
    g.fillAll();
    g.setColour (Colours::white.withAlpha (0.06f));
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());
    for (int i = 1; i < 4; ++i)
    {
        const float x = 20.0f + (float) (getWidth() - 40) * (float) i / 4.0f - 14.0f;
        g.setColour (Colours::white.withAlpha (0.05f));
        g.drawVerticalLine ((int) x, 16.0f, (float) getHeight() - 16.0f);
    }
    auto r = getLocalBounds().reduced (20, 12);

    auto cell = [&] (Rectangle<int> a, const String& title, const String& value, Colour vc) {
        g.setFont (ui::label (10.5f));
        g.setColour (col::dim);
        g.drawText (title, a.removeFromTop (16), Justification::centredLeft);
        g.setFont (fontW (21.0f, W::SemiBold));
        g.setColour (vc);
        g.drawFittedText (value, a.removeFromTop (28), Justification::centredLeft, 1);
    };

    const auto st = proc.linkStatus();
    if (! linked)
    {
        cell (r.removeFromLeft (r.getWidth() / 2), "STATUS",
              st.rateMismatch ? "Sample rate differs from the Pre" : (st.group >= 0 ? "Pre on Link " + String (st.group + 1) + " not running" : "Searching for a Pre..."),
              col::dim);
        g.setFont (font (13.0f));
        g.setColour (col::dim);
        g.drawFittedText ("The Post has no controls by design. It reads everything from its Reciprocal Pre and applies the exact opposite EQ.",
                          r, Justification::centredLeft, 3);
        return;
    }

    int mirrored = 0, preOnly = 0, dyn = 0;
    for (const auto& b : frame->bands)
    {
        if (! b.used || b.bypass) continue;
        if (isInvertible ((FilterType) b.type)) { ++mirrored; dyn += b.dyn; }
        else ++preOnly;
    }
    const double fs = proc.getCurrentSampleRate();
    const String phase = frame->phase == 1 ? juce::String (juce::CharPointer_UTF8 ("Linear  \xc2\xb7  ")) + String (proc.getCurrentLatency() * 1000.0 / fs, 1) + " ms" : "Zero latency";
    const int w = r.getWidth() / 4;
    const String who = st.partnerName.isNotEmpty() ? st.partnerName : "Link " + String (st.group + 1);
    cell (r.removeFromLeft (w), "MIRRORING", who, col::text);
    cell (r.removeFromLeft (w), "UNDOING", frame->bypass ? "Bypassed" : String (roundToInt (frame->globalMirror * 100.0f)) + " %",
          frame->bypass ? col::danger : col::post);
    String bands = String (mirrored) + " band" + (mirrored == 1 ? "" : "s");
    if (dyn > 0) bands << " (" << dyn << " dyn)";
    if (preOnly > 0) bands << "  +" << preOnly << " pre-only";
    cell (r.removeFromLeft (w), "BANDS", bands, col::text);
    cell (r, "PHASE", phase, col::text);
}

} // namespace rq::ui
