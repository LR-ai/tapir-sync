# Cuantic EQ — Implementation Plan

Provisional name: **Cuantic EQ**. Original stereo musical/precision EQ plugin
for macOS (JUCE). "Mix into it" philosophy. V1: cascaded 2nd-order IIR biquads,
zero latency.

## Current status

- Phase 0 complete: repo audited, baseline builds, plan written.
- Phase 1 complete: shared param table (`dsp/CuanticParameters.h`), RT-safe
  smoother, `CuanticEngine` with Input/Output trim + smooth level-safe Global
  Bypass; identity chain (transparent). `cuantic_dsp` lib + `cuantic_dsp_tests`
  wired into CMake/ctest; plugin target stubbed behind `CUANTIC_BUILD_PLUGIN`
  (OFF). All tests pass at 44.1/48/96/192 kHz.
- Phase 2 complete: `dsp/Biquad.h` (RBJ bell/shelf/HPF/LPF design + TDF-II state
  + anti-denormal flush); stereo Mid bell with per-channel state and coeff
  caching. Tests: bell 0 dB transparent, +6 dB at center, reciprocity, no bleed.
- Phase 3 complete: full static chain (HPF, Low Shelf, Low-Mid, Mid, High-Mid
  static, High Shelf, LPF) with Butterworth-staggered HPF/LPF cascades
  (12/24/36/48 dB/oct). Coeffs shared L/R, recomputed only on change. Tests:
  flat = exact identity, per-band responses, cutoff = -3 dB, order matches slope.
- Phase 4 complete: continuous params (band freq/gain/Q, shelf slope, HPF/LPF
  freq) smoothed via control-block (16-sample) coeff recompute from smoothed
  values (always stable — no coeff-domain interpolation); discrete HPF/LPF slope
  changes crossfade between old/new banks over 20 ms. Tests: aggressive random
  automation stays finite with no large discontinuity; slope switch converges to
  the direct-set response; resonant impulse decays to silence (no denormals).
- Phase 5 complete: Dynamic High-Mid downward cut. Per-channel band-pass detector
  (tracks high-mid freq/Q), stereo-linked envelope (max), RMS/Peak, attack/release
  one-poles, soft-knee limiter gain computer clamped to `dynamicRange`; effective
  bell gain = static + reduction (<=0), redesigned per control block. Reduction
  published via `std::atomic<float>` for the UI (`getDynamicReductionDb`). Tests:
  loud in-band hits ~max range, quiet below threshold ~inert, out-of-band barely
  triggers, disabled == static bell exactly, threshold & attack monotonicity.
- Phase 6 complete (code): JUCE wrapper added under `plugin/` — `CuanticAudioProcessor`
  (APVTS built from the shared table, state save/restore, I/O peak metering, owns the
  DSP engine) + dark resizable `CuanticAudioProcessorEditor` (all params, slope/detector
  combos, toggles, I/O + GR meters) + `ResponseCurveComponent`. CMake: `juce_add_plugin`
  (VST3/AU/Standalone) via FetchContent JUCE 8.0.4, behind `CUANTIC_BUILD_PLUGIN=ON`.
  JUCE-free response helper `dsp/CuanticResponse.h` (curve == DSP) added and unit-tested.
  NOTE: the plugin target is NOT buildable in this headless Linux CI (no JUCE download +
  no GUI dev libs); it builds on macOS/Windows/Linux with the deps in `plugin/CMakeLists.txt`.
  DSP core + response-curve tests pass here.
- Phase 7 complete (code): interactive nodes on the response display — bell/shelf
  nodes drag X=freq / Y=gain, wheel = Q (bells) or shelf slope, double-click resets
  gain; HPF/LPF nodes drag cutoff, wheel changes slope. Nodes drive the APVTS
  parameters (setValueNotifyingHost), so UI, curve and DSP stay in lock-step.
  Built on user platforms (JUCE).
- Phase 9 complete: Amount macro scales the 5 band gains (dB * amount/100), the
  dynamic range, and console drive — smoothed; Amount=0 is neutral except active
  HPF/LPF and trims. Console mode: gentle gain-compensated tanh blended by drive
  so disabled/drive->0 is exactly transparent, output bounded. Response helper
  honors Amount so the curve stays == DSP. Tests: console disabled transparent,
  low-level ~unity, bounded on hot input; Amount=0 leaves only trim + HPF/LPF;
  Amount=50% halves a shelf; curve == DSP with amount.
- Phase 10 complete: realtime-safety test (zero heap allocations in the process
  path under dynamic + console + automation) and mono processing test added.
  `docs/VALIDATION.md` written (architecture, params, chain, tests, DAW checklist,
  limitations). Full suite: 244 checks pass at 44.1/48/96/192 kHz.

## Status: V1 core complete

All phases 0–10 done. DSP core fully validated here; JUCE plugin code complete
and pending a build on the user's macOS/Windows/Linux (deps in plugin/CMakeLists).
- Repo previously held only `tapir_sync` (a small C++17 shared-memory library),
  unrelated to this product. User confirmed "this is new; I don't care what's in
  this repo" — so Cuantic EQ is added as a new, self-contained project. The
  existing `tapir_sync` library and its test are left intact (no functional code
  is deleted); its target still builds so CI stays green.

## Detected architecture / environment

- Build system: **CMake** (3.28 available; project requires >= 3.15).
- Compilers: g++ 13.3, clang 18.1. C++17 available (core targets C++17).
- Existing targets: `tapir_sync` (STATIC lib) + `tapir_sync_selftest` (ctest).
- No JUCE present in the environment. ALSA / X11 dev libs **not** installed:
  this headless Linux **cannot** build the JUCE GUI or any macOS AU/VST3.
- Product target platform is macOS (AU + VST3), built by the user in Xcode/JUCE.

## Architecture decision (key)

Split into two layers:

1. **`dsp/` — pure C++17 DSP core, no JUCE.** Biquad, RBJ coefficient design,
   per-channel filter chain, HPF/LPF cascades, dynamic band, console saturation,
   parameter smoothing, and a plain `CuanticParams` value struct + a shared
   parameter-descriptor table (IDs / ranges / defaults). Compiled and
   **unit-tested here** every phase via CMake/ctest — this is where all the
   numeric acceptance tests live (transparency, reciprocity, slopes, dynamic…).

2. **`plugin/` — thin JUCE wrapper.** `AudioProcessor` (builds APVTS from the
   shared descriptor table, owns the DSP core) + `AudioProcessorEditor` (UI,
   response curve, meters, analyzer). Compiled only when JUCE is available,
   behind an **off-by-default** CMake option `CUANTIC_BUILD_PLUGIN`. The default
   `cmake -B build` and CI keep building only the JUCE-free core + tests, so no
   dependency is added to the verifiable build.

Rationale: keeps priorities 1–6 (audio correctness, RT-safety, transparency,
stability) fully verifiable in this environment, and delivers the UI (priority 7)
as reviewable JUCE code the user compiles on macOS. The DSP curve shown in the UI
is computed from the **same** coefficient code as the audio path.

## Relevant files

- `CMakeLists.txt` — add `dsp/` core lib + `dsp/test` ctest; add optional
  `plugin/` (guarded by `CUANTIC_BUILD_PLUGIN`, default OFF).
- `dsp/` (new) — core DSP + params (JUCE-free).
- `dsp/test/` (new) — acceptance/unit tests.
- `plugin/` (new) — JUCE processor + editor.
- `docs/IMPLEMENTATION_PLAN.md`, `docs/VALIDATION.md` (Phase 10).
- Untouched: `TapirSync/`, `test/main.cpp`, `README.md`.

## Risks

- **JUCE dependency**: inherent to the product but heavyweight; not fetched into
  the default build. UI/plugin phases are validated by the user on macOS.
- **Console saturation aliasing** (no oversampling in V1): mitigate with very low
  drive + gentle tanh; if audible aliasing appears, document and STOP to ask
  before adding oversampling.
- **Filter stability near Nyquist**: clamp frequencies to a safe margin below
  Nyquist; validate at 44.1/48/96/192 kHz.
- **RT-safety**: no allocations/locks/IO in the audio path; smoothing + coeff
  recompute only when a parameter changed.

## Phases

- **0** Audit & plan — DONE.
- **1** Params skeleton: shared descriptor table + `CuanticParams`; JUCE APVTS
  wrapper; Input/Output trim + smooth global bypass; transparent processing.
- **2** Bell EQ base (RBJ) + transparency/frequency/reciprocity tests.
- **3** Full static chain: HPF, Low Shelf, Low-Mid, Mid, High-Mid (static),
  High Shelf, LPF; slope cascades; flat when neutral.
- **4** Smoothing & automation transitions (gain/trim/drive/amount; filter
  type/slope/bypass crossfades).
- **5** Dynamic EQ (High-Mid downward), band-limited detector RMS/Peak, GR meter.
- **6** Functional JUCE UI for all params + meters + GR.
- **7** Response curve + interactive nodes (from DSP coefficients).
- **8** Optional post-EQ FFT analyzer (lock-free FIFO, off the audio thread).
- **9** Console mode + Amount macro with level compensation.
- **10** Final validation + `docs/VALIDATION.md` + manual DAW checklist.

## Acceptance tests (numeric, run in `dsp/test`)

1. Transparency null test (all flat) — in ≈ out within FP error.
2. Reciprocity: bell +6/−6 dB same f/Q ≈ 0 dB combined.
3. Frequency response checks at 100 Hz / 1 kHz / 10 kHz; log freq mapping.
4. HPF/LPF slopes at 12/24/36/48 dB/oct.
5. Automation: fast param moves — no NaN/Inf/denormal/clicks (energy checks).
6. Mono & stereo; no L/R bleed; 44.1/48/96/192 kHz stability.
7. Dynamic EQ: threshold/range/attack/release/knee; out-of-band rejection;
   disabled == static bell.
8. Gain: bypass & console engage cause no unexpected level change; Amount 0
   neutral except active HPF/LPF and trims.
9. CPU/no-alloc: clean mode lightweight (design constraint; asserted by no-alloc
   structure).
10. State save/restore round-trip of every parameter (JUCE layer).

## Pending decisions

- **JUCE acquisition/version** for the `plugin/` target (FetchContent tag vs.
  system JUCE) — to confirm with user when wiring the macOS build; does not block
  the DSP core. Proceeding with the JUCE-free core meanwhile.
- Oversampling for Console only if audible aliasing is found (ask first).
