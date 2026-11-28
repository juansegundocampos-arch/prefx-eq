cmake_minimum_required (VERSION 3.22)
project (ReciprocalEQ VERSION 1.0.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 17)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_POSITION_INDEPENDENT_CODE ON)
if (MSVC)
    set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option (RQ_BUILD_PLUGINS "Build the JUCE plugins" ON)
option (RQ_BUILD_TESTS "Build the core DSP tests" ON)

# ------------------------------------------------------------------ core DSP (no JUCE)
add_library (rq_core STATIC
    src/core/FilterDesign.cpp
    src/core/EqEngine.cpp
    src/core/LinearPhase.cpp
    src/core/SharedLink.cpp)
target_include_directories (rq_core PUBLIC src/core)
if (UNIX AND NOT APPLE)
    target_link_libraries (rq_core PUBLIC rt)
endif()

if (RQ_BUILD_TESTS)
    enable_testing()
    add_subdirectory (tests)
endif()

if (NOT RQ_BUILD_PLUGINS)
    return()
endif()

# ------------------------------------------------------------------ JUCE
include (FetchContent)
FetchContent_Declare (JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW ON)
FetchContent_MakeAvailable (JUCE)

set (RQ_SHARED_SOURCES
    src/plugin/Parameters.cpp
    src/plugin/PluginProcessor.cpp
    src/plugin/Presets.cpp
    src/plugin/Analyzer.cpp
    src/gui/LookAndFeel.cpp
    src/gui/EqDisplay.cpp
    src/gui/BandPanel.cpp
    src/gui/TopBar.cpp
    src/gui/PluginEditor.cpp)

juce_add_binary_data (rq_fonts SOURCES
    resources/fonts/BarlowCondensed-Regular.ttf
    resources/fonts/BarlowCondensed-Medium.ttf
    resources/fonts/BarlowCondensed-SemiBold.ttf
    resources/fonts/BarlowCondensed-Bold.ttf)

function (rq_add_plugin target productName code isPost)
    juce_add_plugin (${target}
        COMPANY_NAME "Reciprocal Audio"
        COMPANY_WEBSITE "https://github.com/juansegundocampos-arch/prefx-eq"
        BUNDLE_ID "com.reciprocalaudio.${target}"
        PLUGIN_MANUFACTURER_CODE Rcpa
        PLUGIN_CODE ${code}
        FORMATS VST3 Standalone
        PRODUCT_NAME "${productName}"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx EQ)

    target_sources (${target} PRIVATE ${RQ_SHARED_SOURCES})
    target_include_directories (${target} PRIVATE src)
    target_compile_definitions (${target} PUBLIC
        RQ_IS_POST=${isPost}
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries (${target}
        PRIVATE rq_core rq_fonts juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endfunction()

rq_add_plugin (ReciprocalPre  "Reciprocal Pre"  RqPr 0)
rq_add_plugin (ReciprocalPost "Reciprocal Post" RqPo 1)

# ------------------------------------------------------------------ host integration test (dev only)
option (RQ_BUILD_HOSTTEST "Build the VST3 host integration test" OFF)
if (RQ_BUILD_HOSTTEST)
    juce_add_console_app (HostTest PRODUCT_NAME "HostTest")
    target_sources (HostTest PRIVATE tools/HostTest.cpp)
    target_compile_definitions (HostTest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries (HostTest PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_audio_utils
                           PUBLIC juce::juce_recommended_config_flags)
    foreach (role Pre Post)
        juce_add_console_app (UiShot${role} PRODUCT_NAME "UiShot${role}")
        target_sources (UiShot${role} PRIVATE tools/UiShot.cpp)
        target_include_directories (UiShot${role} PRIVATE src)
        target_compile_definitions (UiShot${role} PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries (UiShot${role} PRIVATE Reciprocal${role} rq_core rq_fonts juce::juce_audio_utils juce::juce_dsp)
    endforeach()
endif()
