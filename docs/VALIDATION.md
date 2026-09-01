# Cuantic EQ — Validation

Original stereo musical/precision EQ. V1: cascaded 2nd-order RBJ IIR biquads,
zero latency, "mix into it". This document records the architecture, parameters,
automated test results and the manual DAW checklist.

## Architecture

Two layers:

- **`dsp/` — JUCE-free DSP core** (portable C++17, unit-tested here):
  `CuanticParameters.h` (shared param table), `Biquad.h` (RBJ design + TDF-II
  state + anti-denormal flush), `SmoothedValue.h`, `CuanticEngine.{h,cpp}` (the
  audio engine), `CuanticResponse.h` (analytic curve for the UI, same coeffs).
- **`plugin/` — JUCE wrapper** (built on macOS/Windows/Linux):
  `PluginProcessor` (APVTS from the shared table, state, metering, owns the
  engine), `PluginEditor` (dark resizable UI), `ResponseCurveComponent`
  (curve + draggable nodes + FFT analyzer), `SpectrumTap` (lock-free tap).

Build: the default top-level CMake builds and tests only the JUCE-free core
(`cuantic_dsp` + `cuantic_dsp_tests`). The plugin is built with
`-DCUANTIC_BUILD_PLUGIN=ON`, which fetches JUCE 8 and produces VST3 + AU
(macOS) + Standalone.

## Signal chain (per channel, independent L/R state)

```
Input Trim -> HPF -> Low Shelf -> Low-Mid -> Mid -> High-Mid(+Dynamic)
           -> High Shelf -> LPF -> Console -> Output Trim   [Global Bypass xfade]
```

- Coefficients are shared L/R (same EQ settings) but each channel keeps its own
  filter state, so stereo is never cross-mixed.
- HPF/LPF slopes are Butterworth-staggered cascades: 12/24/36/48 dB/oct = 1/2/3/4
  biquads. Frequencies are clamped to 0.49·fs for stability near Nyquist.
- The dynamic band modulates only the High-Mid bell gain (downward), driven by a
  band-limited detector (band-pass at the high-mid freq/Q), stereo-linked.
- Console is a gentle gain-compensated `tanh`, blended by drive so drive→0 /
  disabled is exactly transparent. No oversampling in V1.

## Realtime safety

- No allocation, locks, I/O or logging in `process()` (verified by the
  zero-allocation test). `juce::ScopedNoDenormals` in `processBlock`; the core
  also flushes biquad state subnormals.
- Coefficients recompute only when parameters change, at control-block rate
  (16 samples) from smoothed values — always a valid, stable filter.
- Continuous params are smoothed; discrete HPF/LPF slope changes crossfade
  between two banks; Global Bypass is a level-safe dry/wet crossfade.
- Reported latency: **0 samples**.
- Dynamic gain-reduction is published to the UI via `std::atomic<float>`.

## Parameters (IDs are persisted state keys — stable)

| ID | Range | Default |
|----|-------|---------|
| inputTrim | -24..+24 dB | 0 |
| hpfFreq / hpfSlope | 20..500 Hz (log) / {Off,12,24,36,48} | 20 / Off |
| lowShelfFreq / Gain / Slope | 20..500 Hz / -18..+18 dB / 0.1..1.0 | 100 / 0 / 0.7 |
| lowMidFreq / Gain / Q | 80..2000 Hz / -18..+18 dB / 0.25..16 | 250 / 0 / 0.8 |
| midFreq / Gain / Q | 200..5000 Hz / -18..+18 dB / 0.25..16 | 1000 / 0 / 1.0 |
| highMidFreq / Gain / Q | 1000..12000 Hz / -18..+18 dB / 0.25..16 | 3500 / 0 / 1.2 |
| dynamicEnabled | bool | false |
| dynamicRange / Threshold | -12..0 dB / -60..0 dBFS | -6 / -24 |
| dynamicAttack / Release | 0.5..100 ms / 10..500 ms | 10 / 120 |
| dynamicKnee / DetectorMode | 0..12 dB / {RMS,Peak} | 6 / RMS |
| highShelfFreq / Gain / Slope | 2000..20000 Hz / -18..+18 dB / 0.1..1.0 | 10000 / 0 / 0.7 |
| lpfFreq / lpfSlope | 1000..22000 Hz / {Off,12,24,36,48} | 20000 / Off |
| consoleEnabled / consoleDrive | bool / 0..1 | false / 0.15 |
| amount | 0..100 % | 100 |
| outputTrim | -24..+24 dB | 0 |
| globalBypass | bool | false |

Amount scales the 5 band gains (dB × amount/100), the dynamic range and console
drive. Amount=0 is neutral except active HPF/LPF and the trims.

## Automated tests

`ctest` runs `cuantic_dsp_tests` at 44.1 / 48 / 96 / 192 kHz — **244 checks, all
pass**. Coverage:

1. Transparency / null test (flat chain == input, exact identity).
2. Reciprocity (+6/-6 bell ≈ unity).
3. Frequency response at 100 Hz / 1 kHz / 10 kHz; log mapping.
4. HPF/LPF slopes 12/24/36/48 dB/oct (-3 dB cutoff + Butterworth order).
5. Aggressive automation: finite, no large discontinuity; slope switch converges;
   resonant impulse decays (no denormals).
6. Mono & stereo; no L/R bleed; all four sample rates.
7. Dynamic EQ: loud in-band ≈ max range, quiet below threshold inert, out-of-band
   rejection, disabled == static bell, threshold & attack monotonicity.
8. Gain: console disabled transparent / low-level unity / bounded; Amount=0
   neutral except HPF/LPF + trims; Amount=50% halves a shelf.
9. No heap allocation in the process path (dynamic + console + automation).
10. UI response curve == measured DSP (incl. Amount).

Run:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Building the plugin (macOS / Windows / Linux)

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCUANTIC_BUILD_PLUGIN=ON
cmake --build build --target CuanticEQ_VST3 CuanticEQ_Standalone --parallel   # + CuanticEQ_AU on macOS
```

Linux GUI build needs: `libasound2-dev libx11-dev libxext-dev libxrandr-dev
libxinerama-dev libxcursor-dev libfreetype6-dev libgl1-mesa-dev
libwebkit2gtk-4.1-dev libcurl4-openssl-dev`.

## Manual DAW checklist

- [ ] Loads as VST3/AU/Standalone; reported latency = 0.
- [ ] Bypass on/off: no click, no level jump, output == input when bypassed.
- [ ] Null test: flat + Console off + Amount 100% + trims 0 → cancels the dry
      signal (phase-invert one path).
- [ ] Sweep each band's freq/gain/Q fast → no zipper/clicks.
- [ ] Switch HPF/LPF slopes while playing → smooth, no click.
- [ ] Drag curve nodes; double-click resets gain; wheel changes Q / slope.
- [ ] Dynamic on: sine at High-Mid freq triggers GR meter; threshold/range/
      attack/release/knee behave; out-of-band material does not pump the band.
- [ ] Console on at low drive → subtle, no obvious level change; hot input stays
      controlled (listen for aliasing — report if audible).
- [ ] Amount 100→0 collapses EQ to flat but keeps HPF/LPF + trims.
- [ ] Analyzer toggle: spectrum draws, audio unaffected.
- [ ] Save/reload session and swap presets → every parameter (incl. toggles,
      slopes, detector mode) restores.
- [ ] Multiple instances / mono & stereo tracks at 44.1/48/96/192 kHz → stable,
      light CPU in Clean mode.

## Known limitations (V1)

- Console has no oversampling; at high drive on bright, hot material some
  aliasing is theoretically possible. Default drive is low and the curve is
  gentle. **If audible aliasing is found, do not add oversampling silently —
  it's flagged as a decision to confirm first.**
- Linear phase, FFT/spectral dynamic EQ, Match/Auto EQ, external sidechain,
  AAX, surround and cloud/telemetry are intentionally out of scope for V1.
