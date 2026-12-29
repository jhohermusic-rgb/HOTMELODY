cmake_minimum_required(VERSION 3.22)
project(HotMelody VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.8 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(HotMelody
  PRODUCT_NAME "Hot Melody" COMPANY_NAME "HotMelody"
  PLUGIN_MANUFACTURER_CODE Hotb PLUGIN_CODE Hml1
  FORMATS VST3 IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT TRUE
  VST3_CATEGORIES Instrument Synth)
target_sources(HotMelody PRIVATE Source/Plugin.cpp)
target_compile_definitions(HotMelody PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(HotMelody PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
