# Reciprocal EQ

A linked pair of EQ plugins (VST3): **Reciprocal Pre** goes *before* an effect, **Reciprocal Post** goes *after* it and applies the exact opposite EQ.

Typical use: you want a compressor to stop reacting to the mids (or the sub, or the sibilance) **without losing them**. Cut them in the Pre, let the compressor work, and the Post puts them back. Same trick for saturation (pre/de-emphasis), drum bus compression, mono-ing lows into a bus comp, etc.

![Pre](docs/img/pre.png)
![Post](docs/img/post.png)

## How it works

* **Post has no controls.** Everything is set in the Pre. The Post reads it live and undoes it.
* **How much the Post undoes**: a global *Mirror* amount and a *Mirror* per band (0–100 %).
* **Exact inverse.** In zero-latency mode each band is a minimum-phase biquad; the Post runs the mirrored Direct Form I with numerator and denominator swapped, using the exact same coefficients, in reverse order. Pre → Post with nothing between nulls to about −150 dB, also while you automate and with dynamic bands moving.
* **Linear phase mode**: the whole EQ becomes a 2×2 zero-phase FIR (bands can be on L, R, Mid or Side). The Post renders the per-frequency inverse matrix. Both report latency so the DAW compensates.
* **Linking**: the two plugins are separate binaries. They talk through named shared memory with 32 link slots, so it works with many pairs per project and per track, in any load order, and in hosts that run plugins in separate processes. A new Post automatically links to the newest Pre that has no Post yet; you can pick a slot by hand. Duplicating a track keeps the copies paired.
* **Pre-only filters**: cuts (6–96 dB/oct), notch and band pass cannot be inverted (they remove information), so the Post ignores them. They are marked "PRE" in the UI.

## Features

* 24 bands: Bell, Low/High Shelf, Low/High Cut, Notch, Band Pass, Tilt Shelf. Stereo / Left / Right / Mid / Side per band.
* Analog-matched curves near Nyquist (no cramping on high bells and shelves).
* Dynamic EQ per band (threshold, range, attack, release). The Post mirrors the moving gain sample-accurately.
* Drive (gain into the FX, removed again by the Post).
* Spectrum analyzer (in / out) on both, A/B, undo/redo, factory and user presets, pair bypass (also follows the host's bypass of the Pre).

## Build

```
cmake -S . -B build -A x64          # Windows (Visual Studio)
cmake --build build --config Release --target ReciprocalPre_VST3 ReciprocalPost_VST3
```

GitHub Actions builds the Windows VST3s on every push (artifact `ReciprocalEQ-Windows-VST3`) and runs the DSP tests (`tests/test_core.cpp`).
