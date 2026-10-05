cmake_minimum_required(VERSION 3.22)

project(GuitarSlayer VERSION 0.2.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(JUCE)

set(GS_CORE_SOURCES
    Source/Engine.cpp
    Source/Presets.cpp
    Source/analysis/Analysis.cpp)

juce_add_plugin(GuitarSlayer
    COMPANY_NAME "GuitarSlayer"
    PRODUCT_NAME "GuitarSlayer"
    VERSION 0.2.0
    PLUGIN_MANUFACTURER_CODE Gsly
    PLUGIN_CODE Gsl1
    FORMATS VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx EQ Dynamics Reverb)

target_sources(GuitarSlayer PRIVATE
    ${GS_CORE_SOURCES}
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(GuitarSlayer PRIVATE Source)

target_compile_definitions(GuitarSlayer PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(GuitarSlayer
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offline DSP check: renders a synthetic guitar through the engine and
# exercises Learn and the IR builder. No host needed.
juce_add_console_app(GuitarSlayerTest PRODUCT_NAME "GuitarSlayerTest")
target_sources(GuitarSlayerTest PRIVATE
    tests/OfflineTest.cpp
    ${GS_CORE_SOURCES})
target_include_directories(GuitarSlayerTest PRIVATE Source)
target_compile_definitions(GuitarSlayerTest PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
target_link_libraries(GuitarSlayerTest PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags)

# ---------------------------------------------------------------------------
# VocalSlayer AI: vocal chain plugin. Shares the DSP building blocks in Source/.

set(VS_CORE_SOURCES
    VocalSlayer/Source/Params.cpp
    VocalSlayer/Source/VocalEngine.cpp
    VocalSlayer/Source/VoiceAnalysis.cpp
    VocalSlayer/Source/VocalPresets.cpp
    VocalSlayer/Source/dsp/PitchCorrector.cpp
    VocalSlayer/Source/dsp/Spectral.cpp
    VocalSlayer/Source/dsp/ChainProcessor.cpp
    VocalSlayer/Source/ai/VoiceFeatures.cpp
    VocalSlayer/Source/ai/StyleTargets.cpp
    VocalSlayer/Source/ai/Optimizer.cpp)

juce_add_plugin(VocalSlayer
    COMPANY_NAME "GuitarSlayer"
    PRODUCT_NAME "VocalSlayer AI"
    VERSION 4.0.2
    PLUGIN_MANUFACTURER_CODE Gsly
    PLUGIN_CODE Vsl1
    FORMATS VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Dynamics EQ Reverb Distortion)

target_sources(VocalSlayer PRIVATE
    ${VS_CORE_SOURCES}
    VocalSlayer/Source/VocalProcessor.cpp
    VocalSlayer/Source/VocalEditor.cpp)
target_include_directories(VocalSlayer PRIVATE Source VocalSlayer/Source)
target_compile_definitions(VocalSlayer PUBLIC
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(VocalSlayer
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

juce_add_console_app(VocalSlayerTest PRODUCT_NAME "VocalSlayerTest")
target_sources(VocalSlayerTest PRIVATE tests/VocalTest.cpp ${VS_CORE_SOURCES})
target_include_directories(VocalSlayerTest PRIVATE Source VocalSlayer/Source)
target_compile_definitions(VocalSlayerTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(VocalSlayerTest PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
# The test keeps many engines as locals in main(): give it a big stack.
if(MSVC)
    target_link_options(VocalSlayerTest PRIVATE /STACK:268435456)
endif()

juce_add_console_app(VocalSlayerAiTest PRODUCT_NAME "VocalSlayerAiTest")
target_sources(VocalSlayerAiTest PRIVATE tests/AiTest.cpp ${VS_CORE_SOURCES})
target_include_directories(VocalSlayerAiTest PRIVATE Source VocalSlayer/Source)
target_compile_definitions(VocalSlayerAiTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(VocalSlayerAiTest PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
if(MSVC)
    target_link_options(VocalSlayerAiTest PRIVATE /STACK:268435456)
endif()

# Renders a wav file through a preset (and the AI) for listening tests on real recordings.
juce_add_console_app(VocalSlayerRender PRODUCT_NAME "VocalSlayerRender")
target_sources(VocalSlayerRender PRIVATE tests/VocalRender.cpp ${VS_CORE_SOURCES})
target_include_directories(VocalSlayerRender PRIVATE Source VocalSlayer/Source)
target_compile_definitions(VocalSlayerRender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(VocalSlayerRender PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
if(MSVC)
    target_link_options(VocalSlayerRender PRIVATE /STACK:268435456)
endif()

juce_add_console_app(VocalSlayerSnapshot PRODUCT_NAME "VocalSlayerSnapshot")
target_sources(VocalSlayerSnapshot PRIVATE
    tests/VocalSnapshot.cpp
    ${VS_CORE_SOURCES}
    VocalSlayer/Source/VocalProcessor.cpp
    VocalSlayer/Source/VocalEditor.cpp)
target_include_directories(VocalSlayerSnapshot PRIVATE Source VocalSlayer/Source)
target_compile_definitions(VocalSlayerSnapshot PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="VocalSlayer AI" JUCE_USE_MP3AUDIOFORMAT=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(VocalSlayerSnapshot PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

# ---------------------------------------------------------------------------
# Renders the GuitarSlayer editor to PNG for layout checks.
juce_add_console_app(GuitarSlayerSnapshot PRODUCT_NAME "GuitarSlayerSnapshot")
target_sources(GuitarSlayerSnapshot PRIVATE
    tests/Snapshot.cpp
    ${GS_CORE_SOURCES}
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)
target_include_directories(GuitarSlayerSnapshot PRIVATE Source)
target_compile_definitions(GuitarSlayerSnapshot PRIVATE
    JucePlugin_Name="GuitarSlayer"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
target_link_libraries(GuitarSlayerSnapshot PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags)


