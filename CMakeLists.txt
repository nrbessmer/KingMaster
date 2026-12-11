cmake_minimum_required(VERSION 3.22)
project(KingMaster VERSION 1.7.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "" FORCE)

# JUCE 8.0.7 - defaults to the shared copy next to this project (Projects/JUCE)
if(NOT DEFINED JUCE_PATH)
  set(JUCE_PATH "${CMAKE_SOURCE_DIR}/../JUCE" CACHE PATH "Path to JUCE")
endif()
if(NOT EXISTS "${JUCE_PATH}/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found at ${JUCE_PATH} (git clone https://github.com/juce-framework/JUCE.git --branch 8.0.7)")
endif()
add_subdirectory("${JUCE_PATH}" juce_build)

juce_add_plugin(KingMaster
    COMPANY_NAME             "Tully EDM Vibe"
    COMPANY_COPYRIGHT        "(c)(p) 2026 Tully EDM Vibe"
    COMPANY_EMAIL            "info@tullyedmvibe.com"
    COMPANY_WEBSITE          "https://www.tullyedmvibe.com"
    BUNDLE_ID                com.TullyEDMVibe.KingMaster
    PLUGIN_MANUFACTURER_CODE Tull
    PLUGIN_CODE              Kmst
    FORMATS                  AU VST3 Standalone
    PRODUCT_NAME             "Mister Master"
    ICON_BIG                 "${CMAKE_CURRENT_SOURCE_DIR}/Resources/TullyIcon.png"
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    IS_MIDI_EFFECT           FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES          "Fx|Mastering|Dynamics"
    AU_MAIN_TYPE             kAudioUnitType_Effect
)

juce_add_binary_data(KingMasterData SOURCES Resources/TullyLogo.png Resources/MisterMasterLogo.png)

target_sources(KingMaster PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_compile_definitions(KingMaster PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(KingMaster
    PRIVATE
        KingMasterData
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Optional self-test (cmake -DKM_TESTS=ON)
option(KM_TESTS "Build the self-test console app" OFF)
if(KM_TESTS)
  # the tests keep many 250 KB processors in main's stack frame; Windows gives a program 1 MB of stack by default (the plug-in itself is heap-allocated by the host)
  if(MSVC)
    set(KM_TEST_LINK_OPTS /STACK:33554432)
  endif()
  juce_add_console_app(KMTest PRODUCT_NAME "KMTest")
  target_compile_definitions(KMTest PRIVATE JucePlugin_Name="Mister Master" JucePlugin_VersionString="${PROJECT_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(KMTest PRIVATE KingMasterData juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
  target_sources(KMTest PRIVATE Tests/KMTest.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
  if(MSVC)
    target_link_options(KMTest PRIVATE ${KM_TEST_LINK_OPTS})
  endif()
  # renders the demo video with the plug-in itself: KMDemo mix_unmastered.wav outDir
  juce_add_console_app(KMDemo PRODUCT_NAME "KMDemo")
  target_compile_definitions(KMDemo PRIVATE JucePlugin_Name="Mister Master" JucePlugin_VersionString="${PROJECT_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(KMDemo PRIVATE KingMasterData juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
  target_sources(KMDemo PRIVATE Tests/KMDemo.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
  # the 1.7 (DEEP engine) demo video with big text and the voice-over's scene lengths: KMDemo17 mix_unmastered.wav scenes.txt outDir
  juce_add_console_app(KMDemo17 PRODUCT_NAME "KMDemo17")
  target_compile_definitions(KMDemo17 PRIVATE JucePlugin_Name="Mister Master" JucePlugin_VersionString="${PROJECT_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(KMDemo17 PRIVATE KingMasterData juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
  target_sources(KMDemo17 PRIVATE Tests/KMDemo17.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
  juce_add_console_app(KMBench PRODUCT_NAME "KMBench")
  target_compile_definitions(KMBench PRIVATE JucePlugin_Name="Mister Master" JucePlugin_VersionString="${PROJECT_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(KMBench PRIVATE KingMasterData juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
  target_sources(KMBench PRIVATE Tests/KMBench.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
  juce_add_console_app(KMDeepTest PRODUCT_NAME "KMDeepTest")
  target_compile_definitions(KMDeepTest PRIVATE JucePlugin_Name="Mister Master" JucePlugin_VersionString="${PROJECT_VERSION}" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(KMDeepTest PRIVATE KingMasterData juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
  target_sources(KMDeepTest PRIVATE Tests/KMDeepTest.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
  if(MSVC)
    target_link_options(KMDeepTest PRIVATE ${KM_TEST_LINK_OPTS})
  endif()
endif()
