# The Omega System as VST3 plugins (and AU on macOS): each instrument and effect from the app as its own plugin.
# Build: cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release
cmake_minimum_required(VERSION 3.22)
project(OmegaPlugins VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "" FORCE)
endif()

# JUCE: a local checkout (-DJUCE_DIR=...) or fetched
if(JUCE_DIR)
  add_subdirectory(${JUCE_DIR} JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

set(OMEGA_FORMATS VST3)
if(APPLE)
  list(APPEND OMEGA_FORMATS AU)
endif()

# Only build some: -DOMEGA_ONLY="Prophet5;Vox"
set(OMEGA_PLUGINS
  # target       display name             code  instrument  midi-in
  "Prophet5|Omega Prophet-5|Op5a|1|1"
  "Vox|Omega Vox|Ovox|1|1"
  "Speech|Omega Speech|Ospk|1|1"
  "Vocoder|Omega Vocoder 350|Ovoc|0|1"
  "Lexicon224|Omega Lexicon 224|Olx2|0|0"
  "PrimeTime|Omega PrimeTime|Opt9|0|0"
  "Effectron|Omega Effectron|Oefx|0|0"
  "DP4|Omega DP4|Odp4|0|0"
  "Microverb|Omega Microverb|Omvb|0|0"
  "ADAFlanger|Omega ADA Flanger|Oada|0|0"
  "UREI1176|Omega 1176|O176|0|0"
  "PhilCollins|Omega Phil Collins Sim|Opcs|0|0"
  "H910|Omega H910|Oh91|0|0"
  "MXR113|Omega MXR 113|Omx1|0|0"
  "BusComp|Omega Bus Compressor|Obus|0|0"
  "Soother|Omega Resonance Tamer|Osth|0|0"
  "GateStepper|Omega Gate Stepper|Ogat|0|0"
)

foreach(entry ${OMEGA_PLUGINS})
  string(REPLACE "|" ";" f "${entry}")
  list(GET f 0 tgt)
  list(GET f 1 pname)
  list(GET f 2 pcode)
  list(GET f 3 isSynth)
  list(GET f 4 midiIn)
  if(OMEGA_ONLY AND NOT tgt IN_LIST OMEGA_ONLY)
    continue()
  endif()
  if(isSynth)
    set(cats Instrument Synth)
    set(ausub kAudioUnitType_MusicDevice)
  else()
    set(cats Fx)
    set(ausub kAudioUnitType_Effect)
    if(midiIn)
      set(ausub kAudioUnitType_MusicEffect)
    endif()
  endif()
  juce_add_plugin(Omega${tgt}
    PRODUCT_NAME "${pname}"
    COMPANY_NAME "The Omega System"
    BUNDLE_ID "com.thesnakedevice.omega.${tgt}"
    PLUGIN_MANUFACTURER_CODE Omga
    PLUGIN_CODE ${pcode}
    FORMATS ${OMEGA_FORMATS}
    IS_SYNTH ${isSynth}
    NEEDS_MIDI_INPUT ${midiIn}
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    VST3_CATEGORIES ${cats}
    AU_MAIN_TYPE ${ausub}
    COPY_PLUGIN_AFTER_BUILD FALSE)
  target_sources(Omega${tgt} PRIVATE common/Plugin.cpp common/Editor.cpp src/${tgt}.cpp)
  target_compile_definitions(Omega${tgt} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(Omega${tgt} PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endforeach()

# a plain C++ test runner for the DSP engines (no JUCE), used by tools/check
add_executable(omega_dsp_test tools/dsp_test.cpp)

# Omega Twelve: the 12-bit sampler emulator (twelve/ in the app). Two builds from one source: an effect that also
# plays samples from MIDI (plus a standalone app), and an instrument for hosts that only send MIDI to instruments.
foreach(variant "Twelve|Omega Twelve|Otw1|0" "TwelveInst|Omega Twelve Instrument|Otw2|1")
  string(REPLACE "|" ";" f "${variant}")
  list(GET f 0 tgt)
  list(GET f 1 pname)
  list(GET f 2 pcode)
  list(GET f 3 inst)
  if(OMEGA_ONLY AND NOT tgt IN_LIST OMEGA_ONLY)
    continue()
  endif()
  set(fmts ${OMEGA_FORMATS})
  if(inst)
    set(cats Instrument Sampler)
    set(ausub kAudioUnitType_MusicDevice)
  else()
    list(APPEND fmts Standalone)
    set(cats Fx Sampler)
    set(ausub kAudioUnitType_MusicEffect)
  endif()
  juce_add_plugin(Omega${tgt}
    PRODUCT_NAME "${pname}"
    COMPANY_NAME "The Omega System"
    BUNDLE_ID "com.thesnakedevice.omega.${tgt}"
    PLUGIN_MANUFACTURER_CODE Omga
    PLUGIN_CODE ${pcode}
    FORMATS ${fmts}
    IS_SYNTH ${inst}
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    VST3_CATEGORIES ${cats}
    AU_MAIN_TYPE ${ausub}
    MICROPHONE_PERMISSION_ENABLED TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)
  target_sources(Omega${tgt} PRIVATE twelve/TwelvePlugin.cpp twelve/TwelveEditor.cpp)
  target_compile_definitions(Omega${tgt} PUBLIC TWELVE_INSTRUMENT=${inst} JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1 JUCE_USE_WINDOWS_MEDIA_FORMAT=1)
  target_link_libraries(Omega${tgt} PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endforeach()

# Twelve.h against engine.js: node twelve/tools/compare.mjs <build>/twelve_test <dir>
add_executable(twelve_test twelve/test.cpp)

# drives the Twelve processor directly (sampler, MIDI, exports, analysis): <build>/twelve_proc_test <dir>
if(TARGET OmegaTwelve)
  juce_add_console_app(twelve_proc_test PRODUCT_NAME "twelve_proc_test")
  target_sources(twelve_proc_test PRIVATE twelve/proctest.cpp twelve/TwelvePlugin.cpp twelve/TwelveEditor.cpp)
  target_compile_definitions(twelve_proc_test PRIVATE TWELVE_INSTRUMENT=0 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="Omega Twelve"
    JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1)
  target_link_libraries(twelve_proc_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
  set_target_properties(twelve_proc_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()

# Omega DSS-1: the Korg DSS-1 run from its own firmware (dss1/ in the app; dss1/core is shared with the Android app's
# WebAssembly). An instrument with MIDI in and out, an optional sampling input, and a standalone app. No ROMs inside:
# the owner loads theirs once.
if(NOT OMEGA_ONLY OR "DSS1" IN_LIST OMEGA_ONLY)
  juce_add_binary_data(OmegaDSS1Data SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/../dss1/faceplate.jpg ${CMAKE_CURRENT_SOURCE_DIR}/../dss1/presets/OMEGA.img)
  juce_add_plugin(OmegaDSS1
    PRODUCT_NAME "Omega DSS-1"
    COMPANY_NAME "The Omega System"
    BUNDLE_ID "com.thesnakedevice.omega.DSS1"
    PLUGIN_MANUFACTURER_CODE Omga
    PLUGIN_CODE Ods1
    FORMATS ${OMEGA_FORMATS} Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD FALSE)
  target_sources(OmegaDSS1 PRIVATE dss1/DSS1Plugin.cpp dss1/DSS1Editor.cpp)
  target_compile_definitions(OmegaDSS1 PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(OmegaDSS1 PRIVATE OmegaDSS1Data juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  # pictures of the window with the firmware running: <build>/dss1_shot <rom zip> <dir>
  juce_add_console_app(dss1_shot PRODUCT_NAME "dss1_shot")
  target_sources(dss1_shot PRIVATE dss1/shot.cpp dss1/DSS1Plugin.cpp dss1/DSS1Editor.cpp)
  target_compile_definitions(dss1_shot PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="Omega DSS-1")
  target_link_libraries(dss1_shot PRIVATE OmegaDSS1Data juce::juce_audio_utils juce::juce_recommended_config_flags)
  set_target_properties(dss1_shot PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()
# the DSS-1's file system and preset builder on their own (no ROMs needed): <build>/dss1_disktest <img> <hfe>
add_executable(dss1_disktest ../dss1/tools/disktest.cpp)
add_executable(dss1_make_presets ../dss1/tools/make-presets.cpp)

# Omega XR10: the drum machine (xr10/ in the app; its engine xr10/core is shared with the Android app's WebAssembly).
# An instrument with MIDI in, an optional "FX Send" stereo out, and a standalone app.
if(NOT OMEGA_ONLY OR "XR10" IN_LIST OMEGA_ONLY)
  juce_add_binary_data(OmegaXR10Data SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/../xr10/faceplate.jpg ${CMAKE_CURRENT_SOURCE_DIR}/../xr10/rom.bin)
  juce_add_plugin(OmegaXR10
    PRODUCT_NAME "Omega XR10"
    COMPANY_NAME "The Omega System"
    BUNDLE_ID "com.thesnakedevice.omega.XR10"
    PLUGIN_MANUFACTURER_CODE Omga
    PLUGIN_CODE Oxr1
    FORMATS ${OMEGA_FORMATS} Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    VST3_CATEGORIES Instrument Drum
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD FALSE)
  target_sources(OmegaXR10 PRIVATE xr10/XR10Plugin.cpp xr10/XR10Editor.cpp xr10/XR10Fold.cpp)
  target_compile_definitions(OmegaXR10 PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1)
  target_link_libraries(OmegaXR10 PRIVATE OmegaXR10Data juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endif()
# the XR10 engine on its own: <build>/xr10_test <dir> renders the sounds and presets and checks the sequencer
add_executable(xr10_test ../xr10/tools/test.cpp)
# builds xr10/rom.bin from xr10/samples: <build>/xr10_make_rom ../xr10/samples ../xr10/rom.bin
add_executable(xr10_make_rom ../xr10/tools/make-rom.cpp)
if(APPLE)   # std::filesystem needs macOS 10.15
  target_compile_options(xr10_make_rom PRIVATE -mmacosx-version-min=10.15)
  target_link_options(xr10_make_rom PRIVATE -mmacosx-version-min=10.15)
endif()
# pictures of the XR10 window: <build>/xr10_shot <dir>
if(TARGET OmegaXR10)
  juce_add_console_app(xr10_shot PRODUCT_NAME "xr10_shot")
  target_sources(xr10_shot PRIVATE xr10/shot.cpp xr10/XR10Plugin.cpp xr10/XR10Editor.cpp xr10/XR10Fold.cpp)
  target_compile_definitions(xr10_shot PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="Omega XR10"
    JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1)
  target_link_libraries(xr10_shot PRIVATE OmegaXR10Data juce::juce_audio_utils juce::juce_recommended_config_flags)
  set_target_properties(xr10_shot PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()
