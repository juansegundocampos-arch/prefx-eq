#include "LookAndFeel.h"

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

juce::Font font (float height, bool bold)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

LookAndFeel::LookAndFeel (bool isPost) : post (isPost)
{
    using namespace juce;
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

    // track
    Path track;
    track.addCentredArc (c.x, c.y, r - 2.0f, r - 2.0f, 0.0f, start, end, true);
    g.setColour (col::edge);
    g.strokePath (track, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));

    // value arc
    const float from = bipolar ? (start + end) * 0.5f : start;
    Path arc;
    arc.addCentredArc (c.x, c.y, r - 2.0f, r - 2.0f, 0.0f, jmin (from, angle), jmax (from, angle), true);
    g.setColour (colour.withAlpha (s.isEnabled() ? 1.0f : 0.3f));
    g.strokePath (arc, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));

    // body
    const float br = r - 7.0f;
    g.setGradientFill (ColourGradient (col::panel2.brighter (0.15f), c.x, c.y - br, col::panel.darker (0.2f), c.x, c.y + br, false));
    g.fillEllipse (c.x - br, c.y - br, br * 2, br * 2);
    g.setColour (col::edge.brighter (0.2f));
    g.drawEllipse (c.x - br, c.y - br, br * 2, br * 2, 1.0f);

    // pointer
    const Point<float> p1 = c.getPointOnCircumference (br * 0.35f, angle);
    const Point<float> p2 = c.getPointOnCircumference (br * 0.85f, angle);
    g.setColour (col::text.withAlpha (s.isEnabled() ? 0.9f : 0.3f));
    g.drawLine ({ p1, p2 }, 2.0f);
}

void LookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    using namespace juce;
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.findColour (ComboBox::backgroundColourId));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (box.isMouseOver() ? col::faint : col::edge);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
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
        g.fillRoundedRectangle (r, 5.0f);
    }
    else
    {
        g.setColour (col::panel2.brighter (over ? 0.08f : 0.0f));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (over ? col::faint : col::edge);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
    }
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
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
