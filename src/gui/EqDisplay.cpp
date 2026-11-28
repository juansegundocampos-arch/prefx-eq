#include "EqDisplay.h"
#include "LookAndFeel.h"
#include <cstring>

namespace rq::ui
{
using namespace juce;
namespace
{
constexpr double kMinF = 10.0, kMaxF = 30000.0;
constexpr float kSpecTop = 6.0f, kSpecBottom = -96.0f;

String freqText (double f)
{
    return f >= 1000.0 ? String (f / 1000.0, f >= 10000.0 ? 1 : 2) + " kHz" : String (f, f < 100.0 ? 1 : 0) + " Hz";
}
String dbText (double d) { return (d > 0 ? "+" : "") + String (d, 1) + " dB"; }

inline uint32_t mixf (uint32_t h, double v)
{
    const float f = (float) v;
    uint32_t u;
    std::memcpy (&u, &f, 4);
    h ^= u + 0x9e3779b9u + (h << 6) + (h >> 2);
    return h;
}
} // namespace

EqDisplay::EqDisplay (ReciprocalProcessor& p) : proc (p), post (ReciprocalProcessor::isPost)
{
    if (! post) cache.attach (proc.apvts);
    frame = std::make_unique<LinkFrame>();
    setOpaque (true);
}

// ------------------------------------------------------------------ mapping
float EqDisplay::xFor (double f) const noexcept
{
    return plot.getX() + plot.getWidth() * (float) (std::log (f / kMinF) / std::log (kMaxF / kMinF));
}
double EqDisplay::fFor (float x) const noexcept
{
    return kMinF * std::pow (kMaxF / kMinF, (double) ((x - plot.getX()) / plot.getWidth()));
}
float EqDisplay::yFor (double db) const noexcept
{
    const double r = proc.displayRange;
    return plot.getCentreY() - (float) (db / r) * plot.getHeight() * 0.46f;
}
double EqDisplay::dbFor (float y) const noexcept
{
    const double r = proc.displayRange;
    return (plot.getCentreY() - y) / (plot.getHeight() * 0.46f) * r;
}
float EqDisplay::ySpec (float db) const noexcept
{
    return jmap (db, kSpecBottom, kSpecTop, plot.getBottom(), plot.getY());
}

juce::Point<float> EqDisplay::nodePos (int b) const noexcept
{
    const auto& v = bands[(size_t) b];
    double g = 0.0;
    if (hasGain (v.type)) g = v.g;
    if (post) g = v.invertible ? -g * v.mirror * globalMirror : 0.0;
    const float x = xFor (jlimit (kMinF, kMaxF, v.f));
    const float y = jlimit (plot.getY() + 6.0f, plot.getBottom() - 6.0f, yFor (g));
    return { x, y };
}

int EqDisplay::hitNode (juce::Point<float> p) const noexcept
{
    int best = -1;
    float bestD = 12.0f;
    for (int b = 0; b < kMaxBands; ++b)
    {
        if (! bands[(size_t) b].used) continue;
        const float d = nodePos (b).getDistanceFrom (p);
        if (d < bestD) { bestD = d; best = b; }
    }
    return best;
}

// ------------------------------------------------------------------ data
void EqDisplay::gather()
{
    fs = proc.getCurrentSampleRate();
    if (! post)
    {
        cache.read (eq);
        linked = true;
        drive = eq.global.driveDb;
        globalMirror = eq.global.mirror;
        linear = eq.global.phase == PhaseMode::Linear;
        pairBypass = eq.global.bypass;
        for (int b = 0; b < kMaxBands; ++b)
        {
            const auto& s = eq.bands[(size_t) b];
            auto& v = bands[(size_t) b];
            v.used = s.used; v.bypass = s.bypass; v.active = s.used && ! s.bypass;
            v.type = s.type; v.slope = s.slopeIndex; v.place = s.place; v.invertible = isInvertible (s.type);
            v.f = s.freq; v.g = s.gainDb; v.q = s.q; v.mirror = s.mirror; v.dyn = s.dyn && ! linear;
            v.dynRange = s.rangeDb;
            v.dynOffset = v.dyn ? proc.dynOffsetUi[(size_t) b].load() : 0.0;
        }
    }
    else
    {
        linked = proc.getUiFrame (*frame);
        drive = frame->tDrive;
        globalMirror = frame->globalMirror;
        linear = frame->phase == (int) PhaseMode::Linear;
        pairBypass = frame->bypass != 0;
        for (int b = 0; b < kMaxBands; ++b)
        {
            const auto& s = frame->bands[(size_t) b];
            auto& v = bands[(size_t) b];
            v.used = linked && s.used; v.bypass = s.bypass != 0; v.active = v.used && ! v.bypass;
            v.type = (FilterType) s.type; v.slope = s.slopeIndex; v.place = (Placement) s.place;
            v.invertible = isInvertible (v.type);
            v.f = s.tFreq; v.g = s.tGain; v.q = s.tQ; v.mirror = s.mirror; v.dyn = s.dyn != 0 && ! linear;
            v.dynRange = s.dynRange;
            v.dynOffset = v.dyn ? frame->dynOffset[b] : 0.0;
        }
    }
}

void EqDisplay::computeCurves()
{
    const int n = (int) xsFreq.size();
    totalDb.assign ((size_t) n, (float) (post ? 0.0 : drive));
    mirrorDb.assign ((size_t) n, (float) (-drive * globalMirror));
    if (post) for (auto& t : totalDb) t = (float) drive;

    for (int b = 0; b < kMaxBands; ++b)
    {
        auto& out = bandDb[(size_t) b];
        const auto& v = bands[(size_t) b];
        if (! v.used) { out.clear(); continue; }
        out.assign ((size_t) n, 0.0f);
        const double g = v.g + v.dynOffset;
        const BandDesign d = designBand (v.type, v.f, g, v.q, v.slope, fs);
        const double k = v.mirror * globalMirror;
        const BandDesign dm = designBand (v.type, v.f, g * k, v.q, v.slope, fs);
        for (int i = 0; i < n; ++i)
        {
            const double f = xsFreq[(size_t) i];
            double m, mm;
            if (linear || f >= 0.5 * fs)
            {
                m  = 20.0 * std::log10 (jmax (1e-9, analogMagnitude (v.type, v.f, g, v.q, v.slope, f)));
                mm = 20.0 * std::log10 (jmax (1e-9, analogMagnitude (v.type, v.f, g * k, v.q, v.slope, f)));
            }
            else
            {
                m  = d.magnitudeDb (f, fs);
                mm = dm.magnitudeDb (f, fs);
            }
            out[(size_t) i] = (float) m;
            if (v.active)
            {
                totalDb[(size_t) i] += (float) m;
                if (v.invertible) mirrorDb[(size_t) i] -= (float) mm;
            }
        }
    }
}

void EqDisplay::refresh()
{
    gather();
    uint32_t h = 17;
    h = mixf (h, drive); h = mixf (h, globalMirror); h = mixf (h, linear); h = mixf (h, linked); h = mixf (h, pairBypass);
    h = mixf (h, proc.displayRange); h = mixf (h, getWidth()); h = mixf (h, getHeight()); h = mixf (h, fs);
    for (const auto& v : bands)
    {
        h = mixf (h, v.used);
        if (! v.used) continue;
        h = mixf (h, (int) v.type); h = mixf (h, v.slope); h = mixf (h, v.f); h = mixf (h, v.g); h = mixf (h, v.q);
        h = mixf (h, v.mirror); h = mixf (h, v.bypass); h = mixf (h, v.dyn); h = mixf (h, std::round (v.dynOffset * 20.0));
        h = mixf (h, (int) v.place);
    }
    if (h != signature)
    {
        signature = h;
        computeCurves();
    }
    repaint();
}

void EqDisplay::resized()
{
    plot = getLocalBounds().toFloat().reduced (0.0f, 0.0f).withTrimmedBottom (18.0f).withTrimmedRight (34.0f);
    xsFreq.clear();
    for (float x = plot.getX(); x <= plot.getRight() + 1.0f; x += 2.0f) xsFreq.push_back (fFor (x));
    signature = 0;
}

// ------------------------------------------------------------------ painting
void EqDisplay::drawGrid (Graphics& g)
{
    const auto accent = col::accent (post);
    g.fillAll (Colour (0xff090b0f));
    {
        ColourGradient bgGrad (Colour (0xff171b25), plot.getCentreX(), plot.getY() + plot.getHeight() * 0.35f,
                               Colour (0xff090b0f), plot.getX(), plot.getBottom() + 60.0f, true);
        g.setGradientFill (bgGrad);
        g.fillRect (plot.expanded (0, 20));
        // faint accent haze around the mirror axis
        ColourGradient haze (accent.withAlpha (0.055f), plot.getCentreX(), yFor (0.0), accent.withAlpha (0.0f),
                             plot.getCentreX(), yFor (0.0) - plot.getHeight() * 0.45f, true);
        g.setGradientFill (haze);
        g.fillRect (plot);
    }
    g.setFont (fontW (12.0f, W::Medium));
    for (double f : { 20.0, 30.0, 40.0, 50.0, 60.0, 80.0, 100.0, 200.0, 300.0, 400.0, 500.0, 600.0, 800.0, 1000.0,
                      2000.0, 3000.0, 4000.0, 5000.0, 6000.0, 8000.0, 10000.0, 20000.0 })
    {
        const float x = xFor (f);
        const bool major = f == 100.0 || f == 1000.0 || f == 10000.0;
        g.setColour (Colours::white.withAlpha (major ? 0.07f : 0.03f));
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        const bool label = f == 20 || f == 50 || f == 100 || f == 200 || f == 500 || f == 1000 || f == 2000 || f == 5000
                        || f == 10000 || f == 20000;
        if (label)
        {
            g.setColour (col::dim.withAlpha (0.8f));
            g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), (int) x - 20, (int) plot.getBottom() + 2,
                        40, 14, Justification::centred);
        }
    }
    const int r = proc.displayRange;
    const int step = r <= 6 ? 1 : (r <= 12 ? 3 : (r <= 24 ? 6 : 12));
    for (int d = -r; d <= r; d += step)
    {
        const float y = yFor (d);
        g.setColour (Colours::white.withAlpha (d == 0 ? 0.0f : 0.035f));
        g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        g.setColour (col::dim.withAlpha (0.75f));
        g.drawText ((d > 0 ? "+" : "") + String (d), (int) plot.getRight() + 2, (int) y - 7, 30, 14, Justification::centredLeft);
    }
    // zero line: the mirror axis
    const float y0 = yFor (0.0);
    g.setGradientFill (ColourGradient (accent.withAlpha (0.0f), plot.getX(), y0, accent.withAlpha (0.0f), plot.getRight(), y0, false));
    ColourGradient cg (accent.withAlpha (0.05f), plot.getX(), y0, accent.withAlpha (0.05f), plot.getRight(), y0, false);
    cg.addColour (0.5, accent.withAlpha (post ? 0.45f : 0.22f));
    g.setGradientFill (cg);
    g.fillRect (plot.getX(), y0 - 0.5f, plot.getWidth(), 1.2f);
}

void EqDisplay::drawSpectrum (Graphics& g, const std::vector<float>& db, bool fill, Colour c)
{
    if (db.empty()) return;
    const double binHz = fs / SpectrumTap::fftSize;
    Path p;
    bool started = false;
    const float step = 2.0f;
    for (float x = plot.getX(); x <= plot.getRight(); x += step)
    {
        const double f0 = fFor (x), f1 = fFor (x + step);
        if (f0 >= fs * 0.5) break;
        const double b0 = f0 / binHz, b1 = f1 / binHz;
        float v;
        if (b1 - b0 < 1.0)
        {
            const int i = (int) b0;
            const float t = (float) (b0 - i);
            v = jmap (t, db[(size_t) jlimit (0, (int) db.size() - 1, i)], db[(size_t) jlimit (0, (int) db.size() - 1, i + 1)]);
        }
        else
        {
            v = -200.0f;
            for (int i = (int) b0; i <= (int) b1 && i < (int) db.size(); ++i) v = jmax (v, db[(size_t) i]);
        }
        const float y = jlimit (plot.getY(), plot.getBottom(), ySpec (v));
        if (! started) { p.startNewSubPath (x, fill ? plot.getBottom() : y); if (fill) p.lineTo (x, y); started = true; }
        else p.lineTo (x, y);
    }
    if (! started) return;
    if (fill)
    {
        p.lineTo (p.getCurrentPosition().x, plot.getBottom());
        p.closeSubPath();
        p = p.createPathWithRoundedCorners (6.0f);
        g.setGradientFill (ColourGradient (c.withAlpha (0.30f), 0, plot.getY() + plot.getHeight() * 0.25f, c.withAlpha (0.02f), 0,
                                           plot.getBottom(), false));
        g.fillPath (p);
        g.setColour (c.withAlpha (0.35f));
        g.strokePath (p, PathStrokeType (0.8f));
    }
    else
    {
        p = p.createPathWithRoundedCorners (6.0f);
        g.setColour (c);
        g.strokePath (p, PathStrokeType (1.1f));
    }
}

void EqDisplay::drawCurve (Graphics& g, const std::vector<float>& db, Colour c, float width, bool glow, bool dashed)
{
    if (db.empty()) return;
    Path p;
    for (size_t i = 0; i < db.size(); ++i)
    {
        const float x = plot.getX() + 2.0f * (float) i;
        const float y = jlimit (plot.getY() - 4.0f, plot.getBottom() + 4.0f, yFor (db[i]));
        if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    if (glow)
    {
        // area between the curve and the mirror axis, brightest at the curve
        Path area (p);
        area.lineTo (p.getCurrentPosition().x, yFor (0.0));
        area.lineTo (plot.getX(), yFor (0.0));
        area.closeSubPath();
        const float y0 = yFor (0.0);
        {
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (plot.withBottom (y0).toNearestInt());
            g.setGradientFill (ColourGradient (c.withAlpha (0.0f), 0, y0, c.withAlpha (0.30f), 0, plot.getY() + plot.getHeight() * 0.1f, false));
            g.fillPath (area);
        }
        {
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (plot.withTop (y0).toNearestInt());
            g.setGradientFill (ColourGradient (c.withAlpha (0.0f), 0, y0, c.withAlpha (0.30f), 0, plot.getBottom() - plot.getHeight() * 0.1f, false));
            g.fillPath (area);
        }
        for (auto [w, a] : { std::pair { 9.0f, 0.05f }, std::pair { 5.0f, 0.09f }, std::pair { 2.6f, 0.20f } })
        {
            g.setColour (c.withAlpha (a));
            g.strokePath (p, PathStrokeType (width * w * 0.5f + 1.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
    }
    g.setColour (c);
    if (dashed)
    {
        Path d;
        const float dash[] = { 6.0f, 4.0f };
        PathStrokeType (width).createDashedStroke (d, p, dash, 2);
        g.fillPath (d);
    }
    else
        g.strokePath (p, PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded));
}

void EqDisplay::drawNodes (Graphics& g)
{
    for (int b = 0; b < kMaxBands; ++b)
    {
        const auto& v = bands[(size_t) b];
        if (! v.used) continue;
        const auto p = nodePos (b);
        const auto c = col::band (b);
        const bool sel = b == selected, hov = b == hover;
        const float r = sel ? 9.0f : (hov ? 8.5f : 7.5f);

        // dynamic range indicator
        if (v.dyn && hasGain (v.type))
        {
            const double sign = post ? -v.mirror * globalMirror : 1.0;
            const float y1 = yFor ((v.g + v.dynRange) * sign);
            const float yl = yFor ((v.g + v.dynOffset) * sign);
            g.setColour (c.withAlpha (0.35f));
            g.drawLine (p.x, p.y, p.x, y1, 2.0f);
            g.drawLine (p.x - 5, y1, p.x + 5, y1, 1.5f);
            g.setColour (c);
            g.fillEllipse (p.x - 3.5f, yl - 3.5f, 7.0f, 7.0f);
        }

        {
            const float hr = r + (sel ? 12.0f : (hov ? 9.0f : 6.0f));
            ColourGradient halo (c.withAlpha (sel ? 0.45f : (hov ? 0.35f : 0.18f)), p.x, p.y, c.withAlpha (0.0f), p.x + hr, p.y, true);
            g.setGradientFill (halo);
            g.fillEllipse (p.x - hr, p.y - hr, hr * 2, hr * 2);
        }
        const bool hollow = v.bypass || (post && ! v.invertible);
        if (hollow)
        {
            g.setColour (col::bg.withAlpha (0.8f));
            g.fillEllipse (p.x - r, p.y - r, r * 2, r * 2);
            g.setColour (v.bypass ? col::faint : c.withAlpha (0.6f));
            g.drawEllipse (p.x - r, p.y - r, r * 2, r * 2, 1.5f);
        }
        else
        {
            g.setGradientFill (ColourGradient (c.brighter (0.35f), p.x, p.y - r, c.darker (0.15f), p.x, p.y + r, false));
            g.fillEllipse (p.x - r, p.y - r, r * 2, r * 2);
            if (post)
            {
                g.setColour (col::bg.withAlpha (0.5f));
                g.drawEllipse (p.x - r + 2, p.y - r + 2, r * 2 - 4, r * 2 - 4, 1.0f);
            }
        }
        if (sel)
        {
            g.setColour (Colours::white);
            g.drawEllipse (p.x - r - 1.5f, p.y - r - 1.5f, (r + 1.5f) * 2, (r + 1.5f) * 2, 1.5f);
        }
        g.setColour (hollow ? (v.bypass ? col::faint : c) : col::bg);
        g.setFont (fontW (12.0f, W::Bold));
        g.drawText (String (b + 1), Rectangle<float> (p.x - r, p.y - r, r * 2, r * 2), Justification::centred);

        if (v.place != Placement::Stereo)
        {
            const char* tag = v.place == Placement::Left ? "L" : v.place == Placement::Right ? "R" : v.place == Placement::Mid ? "M" : "S";
            g.setFont (fontW (11.0f, W::Bold));
            g.setColour (c);
            g.drawText (tag, Rectangle<float> (p.x + r - 1, p.y - r - 9, 12, 10), Justification::centredLeft);
        }
        if (! v.invertible && ! post)
        {
            g.setColour (col::dim);
            g.setFont (ui::label (9.5f));
            g.drawText ("PRE", Rectangle<float> (p.x - 14, p.y + r + 1, 28, 10), Justification::centred);
        }
    }
}

void EqDisplay::drawInfo (Graphics& g, int b)
{
    const auto& v = bands[(size_t) b];
    StringArray lines;
    lines.add ("Band " + String (b + 1) + "  " + typeName (v.type) + (v.place != Placement::Stereo ? String (juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  "))) + placementName (v.place) : String()));
    String l2 = freqText (v.f);
    if (hasGain (v.type)) l2 << "   " << dbText (post ? -v.g * v.mirror * globalMirror : v.g);
    if (usesSlope (v.type)) l2 << "   " << kCutSlopes[(size_t) v.slope] << " dB/oct";
    l2 << "   Q " << String (v.q, 2);
    lines.add (l2);
    if (! v.invertible) lines.add (post ? "Pre only: not undone here" : "Pre only: the Post does not undo cuts");
    else lines.add ("Mirror " + String (roundToInt (v.mirror * 100.0)) + "%" + (v.dyn ? "   Dynamic " + dbText (v.dynRange) : String()));
    if (v.bypass) lines.add ("Bypassed");

    const auto p = nodePos (b);
    const float w = 210.0f, h = 14.0f * (float) lines.size() + 10.0f;
    Rectangle<float> box (p.x + 14, p.y - h - 10, w, h);
    if (box.getRight() > plot.getRight()) box.setX (p.x - w - 14);
    if (box.getY() < plot.getY()) box.setY (p.y + 14);
    g.setColour (col::panel2.withAlpha (0.95f));
    g.fillRoundedRectangle (box, 3.0f);
    g.setColour (col::band (b).withAlpha (0.7f));
    g.drawRoundedRectangle (box, 3.0f, 1.0f);
    g.setFont (fontW (13.5f, W::Medium));
    for (int i = 0; i < lines.size(); ++i)
    {
        g.setColour (i == 0 ? col::band (b) : col::text.withAlpha (0.85f));
        g.drawText (lines[i], box.reduced (8, 5).withHeight (14).translated (0, 14.0f * (float) i), Justification::centredLeft);
    }
}

void EqDisplay::paint (Graphics& g)
{
    drawGrid (g);
    const auto accent = col::accent (post);
    drawSpectrum (g, proc.tapIn.spectrumDb(), true, post ? col::pre : col::dim);
    drawSpectrum (g, proc.tapOut.spectrumDb(), false, accent.withAlpha (0.55f));

    if (post && ! linked)
    {
        g.setColour (col::text.withAlpha (0.8f));
        g.setFont (font (18.0f, true));
        g.drawText ("Waiting for Reciprocal Pre", plot.withTrimmedTop (plot.getHeight() * 0.35f).withHeight (24), Justification::centred);
        g.setColour (col::dim);
        g.setFont (font (13.0f));
        g.drawText ("Insert Reciprocal Pre before your compressor (or any FX). This Post links to it automatically.",
                    plot.withTrimmedTop (plot.getHeight() * 0.35f + 28).withHeight (20), Justification::centred);
        return;
    }

    // band fills
    const float y0 = yFor (0.0);
    for (int b = 0; b < kMaxBands; ++b)
    {
        const auto& v = bands[(size_t) b];
        const auto& d = bandDb[(size_t) b];
        if (! v.used || d.empty() || ! v.active) continue;
        const bool sel = b == selected || b == hover;
        Path p;
        p.startNewSubPath (plot.getX(), y0);
        const double sgn = post ? (v.invertible ? -v.mirror * globalMirror : 0.0) : 1.0;
        if (sgn == 0.0) continue;
        for (size_t i = 0; i < d.size(); ++i)
            p.lineTo (plot.getX() + 2.0f * (float) i, jlimit (plot.getY(), plot.getBottom(), yFor (d[i] * sgn)));
        p.lineTo (plot.getRight(), y0);
        p.closeSubPath();
        g.setColour (col::band (b).withAlpha (sel ? 0.20f : 0.07f));
        g.fillPath (p);
        if (sel)
        {
            g.setColour (col::band (b).withAlpha (0.6f));
            g.strokePath (p, PathStrokeType (1.0f));
        }
    }

    if (! post)
    {
        drawCurve (g, mirrorDb, col::post.withAlpha (pairBypass ? 0.2f : 0.7f), 1.4f, false, true);
        drawCurve (g, totalDb, col::pre.withAlpha (pairBypass ? 0.35f : 1.0f), 2.2f, ! pairBypass);
    }
    else
    {
        drawCurve (g, totalDb, col::pre.withAlpha (0.35f), 1.3f, false, true);
        drawCurve (g, mirrorDb, col::post.withAlpha (pairBypass ? 0.35f : 1.0f), 2.2f, ! pairBypass);
    }
    drawNodes (g);

    if (pairBypass)
    {
        g.setColour (col::danger.withAlpha (0.9f));
        g.setFont (ui::label (13.0f));
        g.drawText ("PAIR BYPASSED", plot.reduced (10).removeFromTop (16), Justification::centredLeft);
    }

    bool any = false;
    for (const auto& v : bands) any |= v.used;
    if (! any && ! post)
    {
        g.setColour (col::dim);
        g.setFont (font (14.0f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("Double-click to add a band   \xc2\xb7   drag to move   \xc2\xb7   wheel for Q   \xc2\xb7   right-click for options")),
                    plot.withTrimmedTop (plot.getHeight() * 0.62f).withHeight (20), Justification::centred);
    }

    const int info = dragging >= 0 ? dragging : hover;
    if (info >= 0 && bands[(size_t) info].used) drawInfo (g, info);
    else if (mouseInside && plot.contains (mouse))
    {
        g.setColour (col::dim);
        g.setFont (font (11.5f));
        g.drawText (freqText (fFor (mouse.x)) + "   " + dbText (dbFor (mouse.y)),
                    Rectangle<float> (plot.getX() + 8, plot.getBottom() - 18, 200, 14), Justification::centredLeft);
    }
}

// ------------------------------------------------------------------ params
RangedAudioParameter* EqDisplay::param (int b, const char* name) const
{
    return proc.apvts.getParameter (params::bandId (b, name));
}
void EqDisplay::setP (int b, const char* name, float v)
{
    if (auto* p = param (b, name)) p->setValueNotifyingHost (p->convertTo0to1 (v));
}
void EqDisplay::beginP (int b, const char* name) { if (auto* p = param (b, name)) p->beginChangeGesture(); }
void EqDisplay::endP (int b, const char* name) { if (auto* p = param (b, name)) p->endChangeGesture(); }

void EqDisplay::setSelected (int b)
{
    if (b == selected) return;
    selected = b;
    if (onSelectionChanged) onSelectionChanged (b);
    repaint();
}

void EqDisplay::addBandAt (double f, double gDb)
{
    if (post) return;
    for (int b = 0; b < kMaxBands; ++b)
    {
        if (bands[(size_t) b].used) continue;
        proc.undo.beginNewTransaction ("Add band");
        FilterType t = FilterType::Bell;
        if (f < 30.0) t = FilterType::LowCut;
        else if (f > 15000.0) t = FilterType::HighCut;
        for (const char* n : { "byp", "dyn" }) setP (b, n, 0.0f);
        setP (b, "type", (float) (int) t);
        setP (b, "freq", (float) f);
        setP (b, "gain", hasGain (t) ? (float) jlimit (-30.0, 30.0, gDb) : 0.0f);
        setP (b, "q", t == FilterType::Bell ? 1.0f : 0.7071f);
        setP (b, "slope", 3.0f);
        setP (b, "place", 0.0f);
        setP (b, "mirror", 100.0f);
        setP (b, "used", 1.0f);
        gather();
        computeCurves();
        setSelected (b);
        return;
    }
}

void EqDisplay::deleteBand (int b)
{
    if (post || b < 0) return;
    proc.undo.beginNewTransaction ("Delete band");
    setP (b, "used", 0.0f);
    if (selected == b) setSelected (-1);
    hover = -1;
}

void EqDisplay::showBandMenu (int b)
{
    PopupMenu m, types, slopes, places, mir;
    const auto& v = bands[(size_t) b];
    for (int t = 0; t < (int) FilterType::NumTypes; ++t)
        types.addItem (100 + t, String (typeName ((FilterType) t)) + (isInvertible ((FilterType) t) ? "" : "   (pre only)"), true, (int) v.type == t);
    for (int s = 0; s < (int) kCutSlopes.size(); ++s)
        slopes.addItem (200 + s, String (kCutSlopes[(size_t) s]) + " dB/oct", true, v.slope == s);
    for (int p = 0; p < (int) Placement::NumPlacements; ++p)
        places.addItem (300 + p, placementName ((Placement) p), true, (int) v.place == p);
    for (int a : { 0, 25, 50, 75, 100 })
        mir.addItem (400 + a, String (a) + "%", true, roundToInt (v.mirror * 100) == a);
    m.addSectionHeader ("Band " + String (b + 1));
    m.addSubMenu ("Shape", types);
    m.addSubMenu ("Slope", slopes, usesSlope (v.type));
    m.addSubMenu ("Placement", places);
    m.addSubMenu ("Mirror amount", mir, v.invertible);
    m.addItem (2, "Dynamic", hasGain (v.type), v.dyn);
    m.addItem (3, "Bypass", true, v.bypass);
    m.addSeparator();
    m.addItem (4, "Delete band");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, b] (int r) {
        if (r == 0) return;
        proc.undo.beginNewTransaction ("Band menu");
        if (r >= 100 && r < 200) setP (b, "type", (float) (r - 100));
        else if (r >= 200 && r < 300) setP (b, "slope", (float) (r - 200));
        else if (r >= 300 && r < 400) setP (b, "place", (float) (r - 300));
        else if (r >= 400 && r < 600) setP (b, "mirror", (float) (r - 400));
        else if (r == 2) setP (b, "dyn", bands[(size_t) b].dyn ? 0.0f : 1.0f);
        else if (r == 3) setP (b, "byp", bands[(size_t) b].bypass ? 0.0f : 1.0f);
        else if (r == 4) deleteBand (b);
    });
}

// ------------------------------------------------------------------ mouse
void EqDisplay::mouseMove (const MouseEvent& e)
{
    mouse = e.position;
    mouseInside = true;
    const int h = hitNode (e.position);
    if (h != hover) hover = h;
    setMouseCursor (h >= 0 && ! post ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor);
    repaint();
}

void EqDisplay::mouseExit (const MouseEvent&)
{
    mouseInside = false;
    hover = -1;
    repaint();
}

void EqDisplay::mouseDown (const MouseEvent& e)
{
    if (post) return;
    const int h = hitNode (e.position);
    if (h < 0) { if (! e.mods.isPopupMenu()) setSelected (-1); return; }
    setSelected (h);
    if (e.mods.isPopupMenu()) { showBandMenu (h); return; }
    if (e.mods.isAltDown() || e.mods.isMiddleButtonDown()) { deleteBand (h); return; }

    dragging   = h;
    grabOffset = nodePos (h) - e.position;
    dragStartF = bands[(size_t) h].f;
    dragStartG = bands[(size_t) h].g;
    dragStartQ = bands[(size_t) h].q;
    proc.undo.beginNewTransaction ("Move band");
    beginP (h, "freq");
    beginP (h, hasGain (bands[(size_t) h].type) ? "gain" : "q");
}

void EqDisplay::mouseDrag (const MouseEvent& e)
{
    if (dragging < 0) return;
    const auto& v = bands[(size_t) dragging];
    auto target = e.position + grabOffset;
    if (e.mods.isShiftDown())
    {
        // fine adjust: 20% of the mouse movement
        const auto start = e.mouseDownPosition + grabOffset;
        target = start + (target - start) * 0.2f;
    }
    const double f = jlimit (kMinF, kMaxF, fFor (target.x));
    setP (dragging, "freq", (float) f);
    if (hasGain (v.type))
        setP (dragging, "gain", (float) jlimit (-30.0, 30.0, dbFor (target.y)));
    else
    {
        const float dy = target.y - (e.mouseDownPosition.y + grabOffset.y);
        setP (dragging, "q", (float) jlimit (0.1, 18.0, dragStartQ * std::pow (2.0, -dy / 60.0)));
    }
    mouse = e.position;
    refresh();
}

void EqDisplay::mouseUp (const MouseEvent&)
{
    if (dragging < 0) return;
    endP (dragging, "freq");
    endP (dragging, hasGain (bands[(size_t) dragging].type) ? "gain" : "q");
    dragging = -1;
}

void EqDisplay::mouseDoubleClick (const MouseEvent& e)
{
    if (post) return;
    const int h = hitNode (e.position);
    if (h >= 0)
    {
        proc.undo.beginNewTransaction ("Bypass band");
        setP (h, "byp", bands[(size_t) h].bypass ? 0.0f : 1.0f);
        return;
    }
    if (plot.contains (e.position)) addBandAt (fFor (e.position.x), dbFor (e.position.y));
}

void EqDisplay::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (post) return;
    int h = hitNode (e.position);
    if (h < 0) h = selected;
    if (h < 0) return;
    const double q = bands[(size_t) h].q * std::pow (1.15, (w.isReversed ? -w.deltaY : w.deltaY) * 4.0);
    beginP (h, "q");
    setP (h, "q", (float) jlimit (0.025, 40.0, q));
    endP (h, "q");
    refresh();
}

} // namespace rq::ui
