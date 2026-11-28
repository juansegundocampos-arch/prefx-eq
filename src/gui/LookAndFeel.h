#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace rq::ui
{
namespace col
{
const juce::Colour bg       { 0xff0c0e12 };
const juce::Colour panel    { 0xff13161c };
const juce::Colour panel2   { 0xff191d25 };
const juce::Colour edge     { 0xff262b36 };
const juce::Colour text     { 0xffe9ecf2 };
const juce::Colour dim      { 0xff8b94a5 };
const juce::Colour faint    { 0xff4a5262 };
const juce::Colour pre      { 0xffffb547 };  // warm: the Pre
const juce::Colour post     { 0xff3fe0cf };  // cool: the mirror
const juce::Colour danger   { 0xffff5d6c };
const juce::Colour ok       { 0xff63e38d };
juce::Colour band (int index);
juce::Colour accent (bool post);
}

enum class W { Regular, Medium, SemiBold, Bold };
juce::Font font (float height, bool bold = false);   // UI text (Barlow Condensed)
juce::Font fontW (float height, W weight);
juce::Font label (float height);                     // small caps-style labels with tracking

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    explicit LookAndFeel (bool isPost);

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end,
                           juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (13.5f); }
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return label (12.0f); }
    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    juce::Font getPopupMenuFont() override { return font (14.0f); }
    void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;

    bool post;
};

} // namespace rq::ui
