cmake_minimum_required(VERSION 3.24)

set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Oldest macOS that can load the plugin")
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Apple Silicon only")

project(Basslayer VERSION 0.6.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Sound engine tests. These need no JUCE: cmake -B build -DBASSLAYER_PLUGIN=OFF
enable_testing()
add_executable(EngineTests tests/EngineTests.cpp)
target_include_directories(EngineTests PRIVATE source)
add_test(NAME EngineTests COMMAND EngineTests)

option(BASSLAYER_PLUGIN "Build the plugin as well as the engine tests" ON)
if(NOT BASSLAYER_PLUGIN)
    return()
endif()

option(BASSLAYER_CROSS "Building on a machine that cannot run the finished plugin" OFF)
if(BASSLAYER_CROSS)
    set(manifest FALSE) # writing the VST3 manifest means loading the plugin
else()
    set(manifest TRUE)
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a # 9.0.7
)
FetchContent_MakeAvailable(JUCE)

# Live finds a plugin by these codes. Do not change them once sets are saved with it.
juce_add_plugin(Basslayer
    PRODUCT_NAME "Basslayer"
    COMPANY_NAME "modularentity"
    BUNDLE_ID com.modularentity.basslayer
    PLUGIN_MANUFACTURER_CODE Mdlr
    PLUGIN_CODE Bslr
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Synth
    VST3_AUTO_MANIFEST ${manifest}
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Basslayer PRIVATE source/PluginProcessor.cpp source/PluginEditor.cpp source/Presets.cpp)

target_compile_definitions(Basslayer PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Basslayer
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Tests of the finished plugin class, using a pretend host
juce_add_console_app(PluginTests PRODUCT_NAME "PluginTests")
target_sources(PluginTests PRIVATE tests/PluginTests.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/Presets.cpp)
target_compile_definitions(PluginTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JucePlugin_Name="Basslayer"
    JucePlugin_VersionString="${PROJECT_VERSION}")
target_link_libraries(PluginTests PRIVATE
    juce::juce_audio_utils
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
add_test(NAME PluginTests COMMAND PluginTests)
