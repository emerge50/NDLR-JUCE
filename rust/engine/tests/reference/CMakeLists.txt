cmake_minimum_required(VERSION 3.22)
project(reference VERSION 1.0 LANGUAGES CXX C)
set(CMAKE_CXX_STANDARD 20)
set(JUCE_DIR "/Applications/JUCE" CACHE PATH "Path to the JUCE source tree")
add_subdirectory("${JUCE_DIR}" juce EXCLUDE_FROM_ALL)
juce_add_console_app(reference)
juce_generate_juce_header(reference)
set(ENGINE ../../../../Source/Engine)
target_sources(reference PRIVATE main.cpp ${ENGINE}/NdlrEngine.cpp ${ENGINE}/MidiClockTransport.cpp)
target_compile_definitions(reference PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(reference PRIVATE juce::juce_audio_basics juce::juce_audio_devices juce::juce_audio_processors)

# Processeur complet : paramètres, modulation et projets enregistrés.
set(SOURCE ../../../../Source)
juce_add_console_app(processor)
juce_generate_juce_header(processor)
juce_add_binary_data(layout NAMESPACE ndlr_resources HEADER_NAME NdlrDefaultLayoutData.h
    SOURCES ../../../../ndlr-state ../../../../Resources/SpaceAge.ttf)
target_sources(processor PRIVATE processor.cpp
    ${SOURCE}/PluginProcessor.cpp ${SOURCE}/PluginEditor.cpp
    ${SOURCE}/UI/HarmonyWheel.cpp ${SOURCE}/UI/RhythmWheel.cpp ${SOURCE}/UI/LayoutDebugOverlay.cpp
    ${ENGINE}/NdlrEngine.cpp ${ENGINE}/MidiClockTransport.cpp)
target_compile_definitions(processor PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="NDLR")
target_link_libraries(processor PRIVATE layout juce::juce_audio_utils)
