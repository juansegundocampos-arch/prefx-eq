#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "plugin/PluginProcessor.h"

namespace rq::ui
{
class EqDisplay : public juce::Component
{
public:
    explicit EqDisplay (ReciprocalProcessor&);

    void refresh();  // ~30 Hz from the editor
    int getSelected() const noexcept { return selected; }
    void setSelected (int b);
    std::function<void (int)> onSelectionChanged;
    void addBandAt (double freq, double gainDb);
    void deleteBand (int b);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    struct BandView
    {
        bool used = false, active = false, invertible = true, dyn = false, bypass = false;
        FilterType type = FilterType::Bell;
        int slope = 3;
        Placement place = Placement::Stereo;
        double f = 1000, g = 0, q = 1, mirror = 1, dynOffset = 0, dynRange = 0;
    };

    // mapping
    float xFor (double f) const noexcept;
    double fFor (float x) const noexcept;
    float yFor (double db) const noexcept;
    double dbFor (float y) const noexcept;
    float ySpec (float db) const noexcept;
    juce::Point<float> nodePos (int b) const noexcept;
    int hitNode (juce::Point<float>) const noexcept;

    void gather();
    void computeCurves();
    void showBandMenu (int b);
    void drawGrid (juce::Graphics&);
    void drawSpectrum (juce::Graphics&, const std::vector<float>& db, bool fill, juce::Colour);
    void drawCurve (juce::Graphics&, const std::vector<float>& db, juce::Colour, float width, bool glow, bool dashed = false);
    void drawNodes (juce::Graphics&);
    void drawInfo (juce::Graphics&, int b);

    juce::RangedAudioParameter* param (int b, const char* name) const;
    void setP (int b, const char* name, float v);
    void beginP (int b, const char* name);
    void endP (int b, const char* name);

    ReciprocalProcessor& proc;
    const bool post;
    params::ParamCache cache;
    EqParams eq;
    std::unique_ptr<LinkFrame> frame;
    bool linked = false;

    std::array<BandView, kMaxBands> bands {};
    double drive = 0.0, globalMirror = 1.0, fs = 48000.0;
    bool linear = false, pairBypass = false;

    juce::Rectangle<float> plot;
    std::vector<double> xsFreq;
    std::array<std::vector<float>, kMaxBands> bandDb;
    std::vector<float> totalDb, mirrorDb;
    uint32_t signature = 0;

    int selected = -1, hover = -1, dragging = -1;
    juce::Point<float> grabOffset, mouse { -1, -1 };
    double dragStartF = 0, dragStartG = 0, dragStartQ = 1;
    bool mouseInside = false;
};

} // namespace rq::ui
