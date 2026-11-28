#include "Analyzer.h"

namespace rq
{
SpectrumTap::SpectrumTap()
    : ring ((size_t) fifo.getTotalSize()), window ((size_t) fftSize), history ((size_t) fftSize),
      fftData ((size_t) fftSize * 2), db ((size_t) numBins, -120.0f)
{
    for (int i = 0; i < fftSize; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1));
}

void SpectrumTap::push (const float* const* ch, int numCh, int n) noexcept
{
    int s1, n1, s2, n2;
    fifo.prepareToWrite (n, s1, n1, s2, n2);
    const float scale = numCh > 1 ? 0.5f : 1.0f;
    auto put = [&] (int dst, int src, int len) {
        for (int i = 0; i < len; ++i)
        {
            float v = ch[0][src + i];
            if (numCh > 1) v += ch[1][src + i];
            ring[(size_t) (dst + i)] = v * scale;
        }
    };
    if (n1 > 0) put (s1, 0, n1);
    if (n2 > 0) put (s2, n1, n2);
    fifo.finishedWrite (n1 + n2);
}

void SpectrumTap::clear()
{
    std::fill (db.begin(), db.end(), -120.0f);
    std::fill (history.begin(), history.end(), 0.0f);
}

bool SpectrumTap::update (double sampleRate)
{
    int s1, n1, s2, n2;
    const int ready = fifo.getNumReady();
    if (ready == 0) return false;
    fifo.prepareToRead (ready, s1, n1, s2, n2);
    auto take = [&] (int s, int n) {
        for (int i = 0; i < n; ++i)
        {
            history[(size_t) histPos] = ring[(size_t) (s + i)];
            histPos = (histPos + 1) % fftSize;
        }
    };
    take (s1, n1);
    take (s2, n2);
    fifo.finishedRead (n1 + n2);
    sinceLast += ready;
    if (sinceLast < fftSize / 4) return false;
    sinceLast = 0;

    for (int i = 0; i < fftSize; ++i)
        fftData[(size_t) i] = history[(size_t) ((histPos + i) % fftSize)] * window[(size_t) i];
    std::fill (fftData.begin() + fftSize, fftData.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform (fftData.data(), true);

    // Normalise (Hann coherent gain 0.5) + 3 dB/oct display tilt around 1 kHz.
    const float norm = 2.0f / (fftSize * 0.5f);
    for (int k = 0; k < numBins; ++k)
    {
        const float f    = (float) (k * sampleRate / fftSize);
        const float tilt = f > 1.0f ? 3.0f * std::log2 (f / 1000.0f) : -30.0f;
        const float v    = juce::Decibels::gainToDecibels (fftData[(size_t) k] * norm, -140.0f) + tilt;
        float& d         = db[(size_t) k];
        d = v > d ? 0.6f * d + 0.4f * v : 0.88f * d + 0.12f * v; // fast rise, slow fall
    }
    return true;
}

} // namespace rq
