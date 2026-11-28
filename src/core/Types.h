#pragma once
// Reciprocal EQ - core shared types (no JUCE dependency).
#include <array>
#include <cstdint>

namespace rq
{
constexpr int kMaxBands      = 24;
constexpr int kSubBlock      = 16;    // coefficient update granularity (samples)
constexpr int kMaxBlock      = 8192;  // largest host block we track sample-accurately
constexpr int kMaxSub        = kMaxBlock / kSubBlock;
constexpr int kMaxSections   = 8;     // max biquad sections per band (96 dB/oct cut)
constexpr double kPi         = 3.14159265358979323846;

enum class FilterType : int
{
    Bell = 0,
    LowShelf,
    LowCut,
    HighShelf,
    HighCut,
    Notch,
    BandPass,
    TiltShelf,
    NumTypes
};

enum class Placement : int
{
    Stereo = 0,
    Left,
    Right,
    Mid,
    Side,
    NumPlacements
};

enum class PhaseMode : int
{
    ZeroLatency = 0,
    Linear,
    NumModes
};

// Cut slopes in dB/oct. Index stored in parameters.
constexpr std::array<int, 9> kCutSlopes { 6, 12, 18, 24, 30, 36, 48, 72, 96 };

inline bool isInvertible (FilterType t) noexcept
{
    return t == FilterType::Bell || t == FilterType::LowShelf || t == FilterType::HighShelf
        || t == FilterType::TiltShelf;
}

inline bool hasGain (FilterType t) noexcept { return isInvertible (t); }

inline bool usesSlope (FilterType t) noexcept
{
    return t == FilterType::LowCut || t == FilterType::HighCut;
}

inline const char* typeName (FilterType t) noexcept
{
    switch (t)
    {
        case FilterType::Bell:      return "Bell";
        case FilterType::LowShelf:  return "Low Shelf";
        case FilterType::LowCut:    return "Low Cut";
        case FilterType::HighShelf: return "High Shelf";
        case FilterType::HighCut:   return "High Cut";
        case FilterType::Notch:     return "Notch";
        case FilterType::BandPass:  return "Band Pass";
        case FilterType::TiltShelf: return "Tilt Shelf";
        default:                    return "?";
    }
}

inline const char* placementName (Placement p) noexcept
{
    switch (p)
    {
        case Placement::Stereo: return "Stereo";
        case Placement::Left:   return "Left";
        case Placement::Right:  return "Right";
        case Placement::Mid:    return "Mid";
        case Placement::Side:   return "Side";
        default:                return "?";
    }
}

// User-facing parameters of one band (targets; smoothing happens in the engine).
struct BandParams
{
    bool used        = false;
    bool bypass      = false;
    FilterType type  = FilterType::Bell;
    int slopeIndex   = 3;        // 24 dB/oct
    Placement place  = Placement::Stereo;
    double freq      = 1000.0;   // Hz
    double gainDb    = 0.0;
    double q         = 0.7071;
    double mirror    = 1.0;      // 0..1, how much the Post undoes this band
    bool dyn         = false;
    double thrDb     = -24.0;
    double rangeDb   = -6.0;
    double attackMs  = 10.0;
    double releaseMs = 120.0;
};

struct GlobalParams
{
    double mirror     = 1.0;    // 0..1 global mirror amount
    double driveDb    = 0.0;    // gain at Pre output, mirrored by Post
    bool bypass       = false;  // bypasses the whole pair
    PhaseMode phase   = PhaseMode::ZeroLatency;
    int linQuality    = 1;      // 0 low, 1 medium, 2 high
};

struct EqParams
{
    std::array<BandParams, kMaxBands> bands {};
    GlobalParams global {};
};

} // namespace rq
