# Cuantic EQ — JUCE plugin wrapper (VST3 + AU + Standalone).
#
# Enabled from the top-level build with -DCUANTIC_BUILD_PLUGIN=ON. JUCE is
# fetched automatically (JUCE 8). Cross-platform: VST3 + Standalone on macOS,
# Windows and Linux, plus AU on macOS.
#
# Linux note: building the JUCE GUI needs system dev packages, e.g.
#   sudo apt install libasound2-dev libx11-dev libxext-dev libxrandr-dev \
#     libxinerama-dev libxcursor-dev libfreetype6-dev libgl1-mesa-dev \
#     libwebkit2gtk-4.1-dev libcurl4-openssl-dev

include(FetchContent)

set(CUANTIC_JUCE_TAG "8.0.4" CACHE STRING "JUCE git tag to fetch")

FetchContent_Declare(juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ${CUANTIC_JUCE_TAG}
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(juce)

juce_add_plugin(CuanticEQ
    PLUGIN_MANUFACTURER_CODE  Lrai
    PLUGIN_CODE               Cqeq
    COMPANY_NAME              "LR Audio"
    PRODUCT_NAME              "Cuantic EQ"
    BUNDLE_ID                 com.lraudio.cuanticeq
    FORMATS                   AU VST3 Standalone
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          FALSE
    NEEDS_MIDI_OUTPUT         FALSE
    COPY_PLUGIN_AFTER_BUILD   FALSE)

target_sources(CuanticEQ PRIVATE
    PluginProcessor.cpp
    PluginEditor.cpp
    ResponseCurveComponent.cpp)

target_compile_features(CuanticEQ PRIVATE cxx_std_17)

target_compile_definitions(CuanticEQ PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

# Link the JUCE-free DSP core plus the JUCE modules we use.
target_link_libraries(CuanticEQ PRIVATE
    cuantic_dsp
    juce::juce_audio_utils
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)
