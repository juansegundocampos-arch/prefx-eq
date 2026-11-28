#include "LookAndFeel.h"
#include "BinaryData.h"

namespace rq::ui
{
juce::Colour col::band (int i)
{
    // 24 distinct hues, rotated so neighbouring bands contrast.
    static const float hues[] = { 0.58f, 0.08f, 0.33f, 0.83f, 0.15f, 0.50f, 0.95f, 0.70f, 0.25f, 0.03f, 0.43f, 0.76f };
    const float h = hues[i % 12];
    const float s = i < 12 ? 0.62f : 0.42f;
    return juce::Colour::fromHSV (h, s, 0.98f, 1.0f);
}

juce::Colour col::accent (bool post) { return post ? col::post : col::pre; }

static juce::Typeface::Ptr face (W w)
{
    using namespace juce;
    static Typeface::Ptr faces[4] = {
        Typeface::createSystemTypefaceFor (BinaryData::BarlowCondensedRegular_ttf, BinaryData::BarlowCondensedRegular_ttfSize),
        Typeface::createSystemTypefaceFor (BinaryData::BarlowCondensedMedium_ttf, BinaryData::BarlowCondensedMedium_ttfSize),
        Typeface::createSystemTypefaceFor (BinaryData::BarlowCondensedSemiBold_ttf, BinaryData::BarlowCondensedSemiBold_ttfSize),
        Typeface::createSystemTypefaceFor (BinaryData::BarlowCondensedBold_ttf, BinaryData::BarlowCondensedBold_ttfSize),
    };
    return faces[(int) w];
}

juce::Font fontW (float height, W w)
{
    return juce::Font (juce::FontOptions (face (w)).withHeight (height * 1.18f));
}

juce::Font font (float height, bool bold) { return fontW (height, bold ? W::SemiBold : W::Medium); }

juce::Font label (float height) { return fontW (height, W::SemiBold).withExtraKerningFactor (0.12f); }

LookAndFeel::LookAndFeel (bool isPost) : post (isPost)
{
    using namespace juce;
    setDefaultSansSerifTypeface (face (W::Medium));
    setColour (ResizableWindow::backgroundColourId, col::bg);
    setColour (ComboBox::backgroundColourId, col::panel2);
    setColour (ComboBox::textColourId, col::text);
    setColour (ComboBox::outlineColourId, col::edge);
    setColour (ComboBox::arrowColourId, col::dim);
    setColour (PopupMenu::backgroundColourId, col::panel2);
    setColour (PopupMenu::textColourId, col::text);
    setColour (PopupMenu::headerTextColourId, col::dim);
    setColour (PopupMenu::highlightedBackgroundColourId, col::accent (post).withAlpha (0.22f));
    setColour (PopupMenu::highlightedTextColourId, col::text);
    setColour (TextButton::buttonColourId, col::panel2);
    setColour (TextButton::buttonOnColourId, col::accent (post));
    setColour (TextButton::textColourOffId, col::dim);
    setColour (TextButton::textColourOnId, col::bg);
    setColour (Label::textColourId, col::text);
    setColour (Slider::textBoxTextColourId, col::text);
    setColour (TooltipWindow::textColourId, col::text);
    setColour (AlertWindow::backgroundColourId, col::panel);
    setColour (AlertWindow::textColourId, col::text);
    setColour (TextEditor::backgroundColourId, col::panel2);
    setColour (TextEditor::textColourId, col::text);
    setColour (TextEditor::outlineColourId, col::edge);
    setColour (TextEditor::focusedOutlineColourId, col::accent (post));
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                                    juce::Slider& s)
{
    using namespace juce;
    const auto colour = s.findColour (Slider::rotarySliderFillColourId);
    auto area         = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
    const float size  = jmin (area.getWidth(), area.getHeight());
    area              = area.withSizeKeepingCentre (size, size);
    const auto c      = area.getCentre();
    const float r     = size * 0.5f;
    const float angle = start + pos * (end - start);
    const bool bipolar = s.getProperties().getWithDefault ("bipolar", false);

    const float alpha = s.isEnabled() ? 1.0f : 0.3f;
    const float ar = r - 2.5f;

    // scale ticks
    for (int i = 0; i <= 20; ++i)
    {
        const float a = start + (end - start) * (float) i / 20.0f;
        const bool big = i % 5 == 0;
        const auto t1 = c.getPointOnCircumference (ar + 3.0f, a);
        const auto t0 = c.getPointOnCircumference (ar + (big ? -1.0f : 1.0f), a);
        g.setColour (Colour (0xff59606e).withAlpha ((big ? 0.9f : 0.45f) * alpha));
        g.drawLine ({ t0, t1 }, big ? 1.2f : 0.8f);
    }

    // value arc (thin, hardware LED-ring style)
    Path track;
    track.addCentredArc (c.x, c.y, ar - 3.0f, ar - 3.0f, 0.0f, start, end, true);
    g.setColour (Colour (0xff07080b));
    g.strokePath (track, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::butt));
    const float from = bipolar ? (start + end) * 0.5f : start;
    Path arc;
    arc.addCentredArc (c.x, c.y, ar - 3.0f, ar - 3.0f, 0.0f, jmin (from, angle), jmax (from, angle), true);
    g.setColour (colour.withAlpha (0.22f * alpha));
    g.strokePath (arc, PathStrokeType (6.0f, PathStrokeType::curved, PathStrokeType::butt));
    g.setColour (colour.withAlpha (alpha));
    g.strokePath (arc, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::butt));

    // knob: shadow, knurled skirt, machined cap
    const float br = r - 9.5f;
    if (br < 6.0f) return;
    g.setColour (Colours::black.withAlpha (0.35f));
    g.fillEllipse (c.x - br - 1.5f, c.y - br + 1.5f, br * 2 + 3, br * 2 + 3);
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillEllipse (c.x - br, c.y - br + 2.0f, br * 2, br * 2);

    g.setGradientFill (ColourGradient (Colour (0xff2e333d), c.x, c.y - br, Colour (0xff0e1014), c.x, c.y + br, false));
    g.fillEllipse (c.x - br, c.y - br, br * 2, br * 2);
    const int knurls = 40;
    for (int i = 0; i < knurls; ++i)
    {
        const float a = angle + MathConstants<float>::twoPi * (float) i / (float) knurls;
        const auto k0 = c.getPointOnCircumference (br * 0.80f, a);
        const auto k1 = c.getPointOnCircumference (br * 0.98f, a);
        const float lit = 0.5f + 0.5f * std::cos (a + MathConstants<float>::halfPi * 0.5f); // light from top-left
        g.setColour (Colours::white.withAlpha ((0.03f + 0.10f * lit) * alpha));
        g.drawLine ({ k0, k1 }, 1.0f);
    }

    const float cr = br * 0.74f;
    g.setGradientFill (ColourGradient (Colour (0xff474d59), c.x - cr * 0.7f, c.y - cr * 0.7f, Colour (0xff15181e), c.x + cr * 0.7f, c.y + cr * 0.8f, false));
    g.fillEllipse (c.x - cr, c.y - cr, cr * 2, cr * 2);
    for (float rr = cr * 0.25f; rr < cr; rr += 1.6f)   // brushed concentric texture
    {
        g.setColour (Colours::white.withAlpha (0.018f));
        g.drawEllipse (c.x - rr, c.y - rr, rr * 2, rr * 2, 0.6f);
    }
    g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.22f), c.x, c.y - cr, Colours::white.withAlpha (0.0f), c.x, c.y, false));
    g.drawEllipse (c.x - cr + 0.5f, c.y - cr + 0.5f, cr * 2 - 1, cr * 2 - 1, 1.0f);

    // indicator: engraved line + coloured dot on the skirt
    const auto p1 = c.getPointOnCircumference (cr * 0.25f, angle);
    const auto p2 = c.getPointOnCircumference (cr * 0.92f, angle);
    g.setColour (Colours::black.withAlpha (0.6f));
    g.drawLine ({ p1.translated (0, 1), p2.translated (0, 1) }, 2.4f);
    g.setColour (Colour (0xfff2f4f8).withAlpha (alpha));
    g.drawLine ({ p1, p2 }, 1.8f);
    const auto d = c.getPointOnCircumference (br * 0.89f, angle);
    g.setColour (colour.withAlpha (alpha));
    g.fillEllipse (d.x - 2.0f, d.y - 2.0f, 4.0f, 4.0f);
}

void LookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    using namespace juce;
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.findColour (ComboBox::backgroundColourId));
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (box.isMouseOver() ? col::faint : col::edge);
    g.drawRoundedRectangle (r, 3.0f, 1.0f);
    Path arrow;
    const float ax = (float) w - 13.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
    g.setColour (col::dim);
    g.fillPath (arrow);
}

void LookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (6, 1, box.getWidth() - 24, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    using namespace juce;
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    auto on_c = b.findColour (TextButton::buttonOnColourId);
    if (on)
    {
        g.setColour (on_c.withAlpha (down ? 0.8f : 1.0f));
        g.fillRoundedRectangle (r, 3.0f);
    }
    else
    {
        g.setColour (col::panel2.brighter (over ? 0.08f : 0.0f));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (over ? col::faint : col::edge);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
    }
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont ((bool) b.getProperties().getWithDefault ("plain", false) ? fontW (14.0f, W::Medium) : getTextButtonFont (b, b.getHeight()));
    g.setColour (b.getToggleState() ? col::bg : (b.isEnabled() ? col::text.withAlpha (0.85f) : col::faint));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), juce::Justification::centred, 1);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (col::panel2);
    g.setColour (col::edge);
    g.drawRect (0, 0, w, h);
}

void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    g.setColour (col::panel2);
    g.fillRoundedRectangle (0, 0, (float) w, (float) h, 4.0f);
    g.setColour (col::edge);
    g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 4.0f, 1.0f);
    g.setColour (col::text);
    g.setFont (font (13.0f));
    g.drawFittedText (text, 6, 2, w - 12, h - 4, juce::Justification::centredLeft, 3);
}

} // namespace rq::ui
