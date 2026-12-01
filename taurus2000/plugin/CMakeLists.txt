cmake_minimum_required(VERSION 3.22)
project(Taurus2000 VERSION 1.0.0)

# Point JUCE_DIR at a JUCE 8 source tree (the CI workflow downloads one)
set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../.juce" CACHE PATH "JUCE source tree")
add_subdirectory(${JUCE_DIR} juce EXCLUDE_FROM_ALL)

juce_add_plugin(Taurus2000
  COMPANY_NAME "The System"
  BUNDLE_ID com.thesystem.taurus2000
  PLUGIN_MANUFACTURER_CODE Tsys
  PLUGIN_CODE T2k0
  FORMATS VST3 Standalone
  PRODUCT_NAME "Taurus 2000"
  DESCRIPTION "Moog Taurus bass pedal circuit model"
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  VST3_CATEGORIES Instrument Synth
  COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(T2KData SOURCES
  ../art/faceplate.png
  ../art/layout.json
  ../art/Michroma-Regular.ttf)

target_sources(Taurus2000 PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(Taurus2000 PRIVATE ../dsp)
target_compile_features(Taurus2000 PRIVATE cxx_std_17)
target_compile_definitions(Taurus2000 PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Taurus2000
  PRIVATE T2KData juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
