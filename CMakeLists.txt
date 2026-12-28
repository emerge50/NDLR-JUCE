cmake_minimum_required(VERSION 3.22)

project(NDLR_JUCE VERSION 0.8.0 LANGUAGES C CXX)

include(CTest)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(JUCE_DIR "/Applications/JUCE" CACHE PATH "Path to the JUCE source tree")
if(NOT EXISTS "${JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "JUCE not found. Set JUCE_DIR to the JUCE source directory.")
endif()

add_subdirectory("${JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")

juce_add_plugin(NDLR
    COMPANY_NAME "Patrick Pirat"
    BUNDLE_ID "com.patrickpirat.ndlr"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/1024.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/32.png"
    PLUGIN_MANUFACTURER_CODE Ppir
    PLUGIN_CODE Ndlr
    # NDLR n'est utilisé qu'en application autonome : pas d'AU ni de VST3.
    FORMATS Standalone
    PRODUCT_NAME "NDLR"
    IS_SYNTH FALSE
    IS_MIDI_EFFECT TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
)

juce_generate_juce_header(NDLR)

# The exported editor state is compiled into the application and provides the
# default UI layout for new instances. Saved projects can still override it.
juce_add_binary_data(NDLRDefaultLayout
    NAMESPACE ndlr_resources
    HEADER_NAME NdlrDefaultLayoutData.h
    SOURCES
        ndlr-state
        Resources/SpaceAge.ttf
)

# ndlr-state is the versioned, authoritative layout used by every regular
# build. Layout Mode still stores a local cache, but importing that cache into
# ndlr-state must be an explicit action so builds stay identical across Macs.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_custom_target(NDLRSyncLayout
        COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/Tools/sync_layout_state.py"
                --state "${CMAKE_CURRENT_SOURCE_DIR}/ndlr-state"
        COMMENT "Importing the local NDLR layout into the versioned ndlr-state"
        VERBATIM
    )
endif()

target_sources(NDLR PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/StandaloneMidiInputs.cpp
    Source/StandaloneMidiInputs.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/UI/NdlrLookAndFeel.h
    Source/UI/HarmonyWheel.cpp
    Source/UI/HarmonyWheel.h
    Source/UI/RhythmWheel.cpp
    Source/UI/RhythmWheel.h
    Source/UI/PatternDisplay.h
    Source/UI/ChoiceComboBox.h
    Source/UI/DronePatternGrid.h
    Source/UI/PadVoicingPreview.h
    Source/UI/LayoutDebugOverlay.cpp
    Source/UI/LayoutDebugOverlay.h
    Source/UI/LfoScope.h
    Source/UI/PerlinDisplay.h
    Source/UI/HarmonySequencerView.h
    Source/UI/HarmonyStepGrid.h
    Source/Engine/ChordSelection.h
    Source/Engine/NdlrEngine.cpp
    Source/Engine/NdlrEngine.h
    Source/Engine/DronePattern.h
    Source/Engine/MidiClockTransport.cpp
    Source/Engine/MidiClockTransport.h
    Source/Engine/MidiInputSelection.h
    Source/Engine/HarmonyData.h
    Source/Engine/RhythmUtilities.h
    Source/Engine/TimingUtilities.h
    Source/Engine/PerlinNoise.h
    Source/Engine/HarmonySequencer.h
    Source/Engine/HarmonicEngine2.h
    Source/Engine/HarmonicProfile.h
)

target_compile_definitions(NDLR PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
)

target_link_libraries(NDLR PRIVATE
    NDLRDefaultLayout
    juce::juce_audio_utils
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

if(BUILD_TESTING)
    juce_add_console_app(NDLRTests PRODUCT_NAME "NDLR Tests")
    juce_generate_juce_header(NDLRTests)
    target_sources(NDLRTests PRIVATE
        Tests/NdlrTests.cpp
        Source/Engine/NdlrEngine.cpp
        Source/Engine/NdlrEngine.h
        Source/Engine/MidiClockTransport.cpp
        Source/Engine/MidiClockTransport.h
        Source/Engine/HarmonyData.h
        Source/Engine/HarmonySequencer.h
        Source/Engine/HarmonicEngine2.h
        Source/Engine/HarmonicProfile.h
        Source/Engine/RhythmUtilities.h
        Source/Engine/TimingUtilities.h
    )
    target_include_directories(NDLRTests PRIVATE Source)
    target_link_libraries(NDLRTests PRIVATE
        juce::juce_audio_utils
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
    )
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(NDLRTests PRIVATE
            $<$<CONFIG:Debug>:-fsanitize=address,undefined>
            $<$<CONFIG:Debug>:-fno-omit-frame-pointer>
        )
        target_link_options(NDLRTests PRIVATE
            $<$<CONFIG:Debug>:-fsanitize=address,undefined>
        )
    endif()
    add_test(NAME NDLR.EngineRegression COMMAND NDLRTests)
endif()

# JUCE only stores the 32 and 1024 px images in its generated icon. Replace it
# with one holding every macOS size. This must run before the bundle is signed.
if(APPLE)
    add_custom_command(TARGET NDLR_Standalone POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy
                "${CMAKE_CURRENT_SOURCE_DIR}/Resources/NDLR.icns"
                "$<TARGET_BUNDLE_DIR:NDLR_Standalone>/Contents/Resources/AppIcon.icns"
        COMMENT "Installing the complete NDLR app icon"
        VERBATIM
    )
endif()

option(NDLR_ADHOC_SIGN_BUNDLES "Ad-hoc sign the local macOS app bundle after generation" ON)
if(APPLE AND NDLR_ADHOC_SIGN_BUNDLES)
    add_custom_command(TARGET NDLR_Standalone POST_BUILD
        COMMAND /usr/bin/codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:NDLR_Standalone>"
        COMMENT "Ad-hoc signing the complete NDLR_Standalone bundle"
        VERBATIM
    )
endif()
