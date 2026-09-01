cmake_minimum_required(VERSION 3.15)

# C is enabled alongside C++ because JUCE's modules include C sources (only
# needed when CUANTIC_BUILD_PLUGIN=ON; harmless otherwise).
project(tapir_sync VERSION 1.0.0 LANGUAGES C CXX)

# ---------------------------------------------------------------------------
# The library target. Small STATIC lib (platform-specific shared-memory code
# lives in a .cpp). Dependency-free: standard library + OS APIs only.
# Consumers pull this in via FetchContent and link `tapir_sync`.
# ---------------------------------------------------------------------------
add_library(tapir_sync STATIC
    TapirSync/TapirSyncBus.cpp)

target_include_directories(tapir_sync PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>)

target_compile_features(tapir_sync PUBLIC cxx_std_17)

set_target_properties(tapir_sync PROPERTIES POSITION_INDEPENDENT_CODE ON)

# POSIX shared memory + threads.
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(tapir_sync PUBLIC Threads::Threads)
    if(NOT APPLE)
        # librt provides shm_open on Linux.
        target_link_libraries(tapir_sync PUBLIC rt)
    endif()
endif()

# Namespaced alias so consumers can also link tapirsync::tapir_sync.
add_library(tapirsync::tapir_sync ALIAS tapir_sync)

# ---------------------------------------------------------------------------
# Self-test / demo — built ONLY when this repo is the top-level project, so it
# does not build when pulled in via FetchContent / add_subdirectory.
# ---------------------------------------------------------------------------
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    enable_testing()

    add_executable(tapir_sync_selftest test/main.cpp)
    target_link_libraries(tapir_sync_selftest PRIVATE tapir_sync)

    add_test(NAME tapir_sync_selftest COMMAND tapir_sync_selftest)
endif()

# ---------------------------------------------------------------------------
# Cuantic EQ — JUCE-free DSP core (portable, unit-tested here) + its tests.
# The core has no external dependencies; it is the audio engine that the JUCE
# plugin wrapper (built separately on macOS) drives.
# ---------------------------------------------------------------------------
add_library(cuantic_dsp STATIC
    dsp/CuanticEngine.cpp)

target_include_directories(cuantic_dsp PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/dsp>)

target_compile_features(cuantic_dsp PUBLIC cxx_std_17)
set_target_properties(cuantic_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Disable floating-point contraction (FMA). The flat/near-flat biquad relies on
# exact pole/zero cancellation; FMA breaks that symmetry and, with poles near the
# unit circle (low freq / high sample rate), the residual integrates into audible-
# floor drift and non-deterministic, per-arch results (e.g. Apple Silicon).
# Turning contraction off keeps the DSP bit-reproducible across compilers/arches.
# PUBLIC so consumers (tests, plugin) inherit it. MSVC does not contract under its
# default /fp:precise, so no flag is needed there.
target_compile_options(cuantic_dsp PUBLIC
    $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:-ffp-contract=off>)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_executable(cuantic_dsp_tests dsp/test/dsp_tests.cpp)
    target_link_libraries(cuantic_dsp_tests PRIVATE cuantic_dsp)
    add_test(NAME cuantic_dsp_tests COMMAND cuantic_dsp_tests)
endif()

# ---------------------------------------------------------------------------
# Cuantic EQ — JUCE plugin wrapper (AU/VST3). OFF by default: it requires JUCE
# and platform GUI libraries not present in this headless CI, and is built by
# the user on macOS. Enable with -DCUANTIC_BUILD_PLUGIN=ON.
# ---------------------------------------------------------------------------
option(CUANTIC_BUILD_PLUGIN "Build the JUCE plugin wrapper (requires JUCE)" OFF)
if(CUANTIC_BUILD_PLUGIN)
    add_subdirectory(plugin)
endif()
