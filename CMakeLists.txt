cmake_minimum_required(VERSION 3.22)
project(ClipGrid VERSION 0.1.0)
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(ClipGrid
    COMPANY_NAME "Homebrew" PLUGIN_MANUFACTURER_CODE Home PLUGIN_CODE Clgd
    FORMATS VST3 PRODUCT_NAME "ClipGrid"
    IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE)
target_sources(ClipGrid PRIVATE Source/Plugin.cpp)
target_compile_definitions(ClipGrid PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(ClipGrid PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
