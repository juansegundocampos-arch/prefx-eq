#pragma once
#include <juce_dsp/juce_dsp.h>

namespace rq
{
// Audio thread pushes mono samples; GUI thread pulls and computes a smoothed spectrum.
class SpectrumTap
{
public:
    static constexpr int fftOrder = 12;
    static constexpr int fftSize  = 1 << fftOrder;
    static constexpr int numBins  = fftSize / 2 + 1;

    SpectrumTap();
    void push (const float* const* ch, int numCh, int n) noexcept;   // audio thread
    // GUI thread: consumes pending audio, updates `db`. Returns true if something changed.
    bool update (double sampleRate);
    const std::vector<float>& spectrumDb() const noexcept { return db; }
    void clear();

private:
    juce::AbstractFifo fifo { 1 << 15 };
    std::vector<float> ring;
    std::vector<float> window, history, fftData;
    std::vector<float> db;
    int histPos = 0, sinceLast = 0;
    juce::dsp::FFT fft { fftOrder };
};

} // namespace rq
