#pragma once
// The data a Pre instance publishes every block for its linked Post instance(s).
// Plain-old-data so it can live in cross-process shared memory.
#include "Types.h"

namespace rq
{
struct BandStatic
{
    int32_t type       = 0;
    int32_t slopeIndex = 3;
    int32_t place      = 0;
    int32_t active     = 0;  // band was processed during this block
    int32_t used       = 0;  // band exists (for drawing)
    int32_t bypass     = 0;
    int32_t dyn        = 0;
    float mirror       = 1.0f;
    // Static target values (no dynamics, no smoothing): used for linear phase + UI.
    float tFreq        = 1000.0f;
    float tGain        = 0.0f;
    float tQ           = 0.7071f;
    float dynRange     = 0.0f;
    float dynThr       = 0.0f;
};

struct LinkFrame
{
    double sampleRate    = 0.0;
    uint64_t blockSeq    = 0;
    int32_t numSamples   = 0;
    int32_t numSub       = 0;
    int32_t phase        = 0;
    int32_t linQuality   = 1;
    int32_t bypass       = 0;
    float globalMirror   = 1.0f;
    float tDrive         = 0.0f;
    uint32_t paramHash   = 0;  // changes whenever the static (linear phase) response changes

    std::array<BandStatic, kMaxBands> bands {};

    // Per sub-block effective values actually used by the Pre (bit exact inputs for the Post).
    float freq[kMaxBands][kMaxSub];
    float gain[kMaxBands][kMaxSub];
    float q[kMaxBands][kMaxSub];
    float drive[kMaxSub];
    // Live dynamic gain offset per band (end of block), for metering.
    float dynOffset[kMaxBands];
};

} // namespace rq
