#include "TopBar.h"
#include "LookAndFeel.h"

namespace rq::ui
{
using namespace juce;

TopBar::TopBar (ReciprocalProcessor& p) : proc (p), post (ReciprocalProcessor::isPost)
{
    addAndMakeVisible (linkBtn);
    linkBtn.onClick = [this] { showLinkMenu(); };
    linkBtn.setTooltip (post ? "Which Reciprocal Pre this Post mirrors" : "Link slot shared with the matching Reciprocal Post");

    range.addItemList ({ "6 dB", "12 dB", "24 dB", "36 dB" }, 1);
    range.onChange = [this] {
        static const int v[] = { 6, 12, 24, 36 };
        proc.displayRange = v[jlimit (0, 3, range.getSelectedItemIndex())];
        if (onRangeChanged) onRangeChanged();
    };
    range.setTooltip ("Display range");
    addAndMakeVisible (range);

    if (! post)
    {
        for (auto* b : { &presetBtn, &aBtn, &bBtn, &copyBtn, &undoBtn, &redoBtn, &bypassBtn }) addAndMakeVisible (*b);
        presetBtn.onClick = [this] { showPresetMenu(); };
        presetBtn.getProperties().set ("plain", true);
        presetBtn.setTooltip ("Presets");
        aBtn.setClickingTogglesState (false);
        aBtn.onClick = [this] { proc.switchAB (0); refresh(); };
        bBtn.onClick = [this] { proc.switchAB (1); refresh(); };
        copyBtn.onClick = [this] { proc.copyAToB(); };
        copyBtn.setTooltip ("Copy the current settings to the other slot");
        undoBtn.setButtonText (String (CharPointer_UTF8 ("\xe2\x86\xb6")));
        redoBtn.setButtonText (String (CharPointer_UTF8 ("\xe2\x86\xb7")));
        undoBtn.setTooltip ("Undo (Ctrl+Z)");
        redoBtn.setTooltip ("Redo (Ctrl+Shift+Z)");
        undoBtn.onClick = [this] { proc.undo.undo(); };
        redoBtn.onClick = [this] { proc.undo.redo(); };
        bypassBtn.setClickingTogglesState (true);
        bypassBtn.setColour (TextButton::buttonOnColourId, col::danger);
        bypassBtn.setTooltip ("Bypass both the Pre and its Post, to hear the FX alone");
        phase.addItemList ({ "Zero Latency", "Linear Phase" }, 1);
        quality.addItemList ({ "Low", "Medium", "High" }, 1);
        phase.setTooltip ("Zero latency: bit-exact mirror, works with dynamic bands. Linear: no phase shift, adds latency.");
        quality.setTooltip ("Linear phase resolution (higher = better lows, more latency)");
        addAndMakeVisible (phase);
        addAndMakeVisible (quality);
        phaseA   = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, params::id::phase, phase);
        qualityA = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, params::id::linq, quality);
        bypassA  = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, params::id::bypass, bypassBtn);
    }
    refresh();
}

void TopBar::refresh()
{
    status = proc.linkStatus();
    linkBtn.setButtonText (status.group >= 0 ? "LINK " + String (status.group + 1) : (post ? "LINK: AUTO" : "NO LINK"));
    const int ri = proc.displayRange <= 6 ? 0 : proc.displayRange <= 12 ? 1 : proc.displayRange <= 24 ? 2 : 3;
    if (range.getSelectedItemIndex() != ri) range.setSelectedItemIndex (ri, dontSendNotification);
    if (! post)
    {
        presetBtn.setButtonText (proc.presets.currentName);
        aBtn.setToggleState (proc.getAB() == 0, dontSendNotification);
        bBtn.setToggleState (proc.getAB() == 1, dontSendNotification);
        const bool lin = phase.getSelectedItemIndex() == 1;
        if (quality.isVisible() != lin) { quality.setVisible (lin); resized(); }
        undoBtn.setEnabled (proc.undo.canUndo());
        redoBtn.setEnabled (proc.undo.canRedo());
    }
    repaint (statusArea);
}

void TopBar::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    logoArea = r.removeFromLeft (228);
    linkBtn.setBounds (r.removeFromLeft (82));
    r.removeFromLeft (8);
    if (post)
    {
        range.setBounds (r.removeFromRight (78));
        statusArea = r;
        return;
    }
    bypassBtn.setBounds (r.removeFromRight (104));
    r.removeFromRight (8);
    range.setBounds (r.removeFromRight (70));
    r.removeFromRight (6);
    if (phase.getSelectedItemIndex() == 1)
    {
        quality.setBounds (r.removeFromRight (80));
        r.removeFromRight (4);
    }
    phase.setBounds (r.removeFromRight (112));
    r.removeFromRight (10);
    redoBtn.setBounds (r.removeFromRight (30));
    r.removeFromRight (3);
    undoBtn.setBounds (r.removeFromRight (30));
    r.removeFromRight (10);
    copyBtn.setBounds (r.removeFromRight (40));
    r.removeFromRight (3);
    bBtn.setBounds (r.removeFromRight (26));
    r.removeFromRight (3);
    aBtn.setBounds (r.removeFromRight (26));
    r.removeFromRight (10);
    presetBtn.setBounds (r.removeFromRight (jlimit (110, 190, r.getWidth() - 200)));
    r.removeFromRight (8);
    statusArea = r;
}

void TopBar::paint (Graphics& g)
{
    g.setGradientFill (ColourGradient (Colour (0xff1a1e27), 0, 0, Colour (0xff10131a), 0, (float) getHeight(), false));
    g.fillAll();
    {
        // accent hairline at the bottom, fading out to the sides
        ColourGradient line (col::accent (post).withAlpha (0.0f), 0, 0, col::accent (post).withAlpha (0.0f), (float) getWidth(), 0, false);
        line.addColour (0.18, col::accent (post).withAlpha (0.55f));
        line.addColour (0.5, col::accent (! post).withAlpha (0.25f));
        g.setGradientFill (line);
        g.fillRect (0.0f, (float) getHeight() - 1.0f, (float) getWidth(), 1.0f);
    }

    // logo: two mirrored arcs + wordmark
    auto l = logoArea.toFloat();
    auto icon = l.removeFromLeft (28).withSizeKeepingCentre (24, 24);
    Path up, down;
    up.addCentredArc (icon.getCentreX(), icon.getCentreY() + 3, 9, 9, 0, -MathConstants<float>::halfPi * 0.95f, MathConstants<float>::halfPi * 0.95f, true);
    down.addCentredArc (icon.getCentreX(), icon.getCentreY() - 3, 9, 9, 0, MathConstants<float>::halfPi * 1.05f, MathConstants<float>::pi * 1.5f - 0.08f, true);
    for (auto [w, a] : { std::pair { 7.0f, 0.15f }, std::pair { 2.4f, 1.0f } })
    {
        g.setColour (col::pre.withAlpha (a));
        g.strokePath (up, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (col::post.withAlpha (a));
        g.strokePath (down, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded));
    }

    l.removeFromLeft (6);
    g.setColour (col::text);
    g.setFont (fontW (19.0f, W::Bold).withExtraKerningFactor (0.20f));
    g.drawText ("RECIPROCAL", l.removeFromLeft (142), Justification::centredLeft);
    auto pill = l.removeFromLeft (46).withSizeKeepingCentre (42, 18);
    g.setColour (col::accent (post));
    g.fillRoundedRectangle (pill, 2.0f);
    g.setColour (col::bg);
    g.setFont (ui::label (12.0f));
    g.drawText (post ? "POST" : "PRE", pill, Justification::centred);

    // link status
    auto s = statusArea.toFloat();
    Colour dot = col::faint;
    String text;
    if (! post)
    {
        if (status.group < 0) { dot = col::danger; text = "No free link slot"; }
        else if (status.partnerAlive) { dot = col::ok; text = "Post linked"; }
        else { dot = col::pre; text = "Waiting for a Reciprocal Post after your FX"; }
        if (status.movedOnLoad) { dot = col::pre; text = "Link " + String (status.movedFrom + 1) + " was taken (duplicated track?), moved here"; }
    }
    else
    {
        if (status.rateMismatch) { dot = col::danger; text = "Sample rate differs from the Pre"; }
        else if (status.group < 0) { dot = col::pre; text = "Looking for a Reciprocal Pre..."; }
        else if (status.partnerAlive)
        {
            dot = col::ok;
            text = "Mirroring " + (status.partnerName.isNotEmpty() ? "\"" + status.partnerName + "\"" : "Link " + String (status.group + 1));
            if (status.sharedWithOther) { dot = col::pre; text << juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  another Post also follows this Pre")); }
        }
        else { dot = col::danger; text = "Pre on Link " + String (status.group + 1) + " not found"; }
    }
    g.setColour (dot);
    g.fillEllipse (s.getX() + 2, s.getCentreY() - 4, 8, 8);
    g.setColour (dot.withAlpha (0.25f));
    g.fillEllipse (s.getX() - 1, s.getCentreY() - 7, 14, 14);
    g.setColour (col::text.withAlpha (0.85f));
    g.setFont (fontW (14.0f, W::Medium));
    g.drawFittedText (text, s.withTrimmedLeft (18).toNearestInt(), Justification::centredLeft, 1);
}

void TopBar::showLinkMenu()
{
    auto& link = SharedLink::instance();
    PopupMenu m;
    if (post)
    {
        m.addItem (1000, "Auto: follow the newest unpaired Pre", true, proc.postIsAuto());
        m.addSeparator();
        bool any = false;
        for (int g = 0; g < kNumGroups; ++g)
        {
            const auto info = link.info (g);
            if (! info.alive) continue;
            any = true;
            String t = "Link " + String (g + 1);
            if (! info.name.empty()) t << juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")) << String::fromUTF8 (info.name.c_str());
            if (info.hasPost && g != status.group) t << "   (has a Post)";
            m.addItem (g + 1, t, true, g == status.group);
        }
        if (! any) m.addItem (-1, "No Reciprocal Pre running", false, false);
    }
    else
    {
        m.addSectionHeader ("Link slot for this pair");
        for (int g = 0; g < kNumGroups; ++g)
        {
            const auto info = link.info (g);
            const bool mine = g == status.group;
            String t = "Link " + String (g + 1);
            if (info.alive && ! mine) t << "  (in use" << (info.name.empty() ? String() : ": " + String::fromUTF8 (info.name.c_str())) << ")";
            m.addItem (g + 1, t, mine || ! info.alive, mine);
        }
    }
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&linkBtn), [this] (int r) {
        if (r == 1000) proc.setPostAuto();
        else if (r > 0) proc.selectLinkGroup (r - 1);
        refresh();
    });
}

void TopBar::showPresetMenu()
{
    PopupMenu m, user;
    const auto& f = PresetManager::factory();
    m.addSectionHeader ("Factory");
    for (int i = 0; i < (int) f.size(); ++i) m.addItem (1 + i, f[(size_t) i].name, true, proc.presets.currentName == f[(size_t) i].name);
    const auto files = proc.presets.userPresets();
    for (int i = 0; i < files.size(); ++i) user.addItem (1000 + i, files[i].getFileNameWithoutExtension());
    m.addSeparator();
    m.addSubMenu ("User", user, files.size() > 0);
    m.addItem (2000, "Save preset...");
    m.addItem (2001, "Open presets folder");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&presetBtn), [this, files] (int r) {
        if (r <= 0) return;
        if (r < 1000) proc.presets.loadFactory (r - 1);
        else if (r < 2000) proc.presets.loadUser (files[r - 1000]);
        else if (r == 2000) { savePresetDialog(); return; }
        else if (r == 2001) PresetManager::userFolder().revealToUser();
        refresh();
    });
}

void TopBar::savePresetDialog()
{
    saveWindow = std::make_unique<AlertWindow> ("Save preset", "Name for this preset:", MessageBoxIconType::NoIcon);
    saveWindow->addTextEditor ("name", proc.presets.currentName);
    saveWindow->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    saveWindow->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    saveWindow->enterModalState (true, ModalCallbackFunction::create ([this] (int r) {
        if (r == 1 && saveWindow)
        {
            const auto name = saveWindow->getTextEditorContents ("name").trim();
            if (name.isNotEmpty()) proc.presets.saveUser (name);
        }
        saveWindow.reset();
        refresh();
    }), false);
}

} // namespace rq::ui
