cmake_minimum_required(VERSION 3.22)
project(SliceSampler VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 7.0.12
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

option(COPY_AFTER_BUILD "Copy the plugin to the system plugin folder after building" ON)
if(COPY_AFTER_BUILD)
    set(COPY_FLAG TRUE)
else()
    set(COPY_FLAG FALSE)
endif()

set(PLUGIN_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND PLUGIN_FORMATS AU)
endif()

juce_add_plugin(SliceSampler
    COMPANY_NAME "SliceLab"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    PLUGIN_MANUFACTURER_CODE Slcl
    PLUGIN_CODE Slsm
    FORMATS ${PLUGIN_FORMATS}
    PRODUCT_NAME "SliceSampler"
    COPY_PLUGIN_AFTER_BUILD ${COPY_FLAG})

target_sources(SliceSampler PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/WaveformView.cpp
    Source/WaveformView.h
    Source/GridView.cpp
    Source/GridView.h
    Source/RhythmGenerator.cpp
    Source/RhythmGenerator.h
    Source/Look.h)

target_compile_definitions(SliceSampler PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SliceSampler
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
