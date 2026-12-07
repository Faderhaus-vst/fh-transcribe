cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: das Plugin braucht kein extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Versionsnummer kommt aus der Datei VERSION (wird beim Release hochgezählt)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(PbTranscribe VERSION ${APP_VERSION})

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)
include(kit/PbKit.cmake)

# Engine ohne Processor/Editor: Notenerkennung (Basic-Pitch-Netz, eigene Implementierung), Noten, MIDI
set(TRANSCRIBE_ENGINE
    Source/Engine/BasicPitchModel.cpp
    Source/Engine/Transcriber.cpp
    Source/Engine/Notes.cpp
    Source/Engine/MidiExport.cpp)

pb_add_plugin(PbTranscribe
    NAME        "FH Transcribe"
    CODE        Trnc
    PRO
    CATEGORIES  Fx Tools
    SOURCES     ${TRANSCRIBE_ENGINE} Source/Session.cpp Source/Plugin.cpp Source/Ui/PianoRoll.cpp
    DSP_SOURCES ${TRANSCRIBE_ENGINE}
    TEST        Tests/TranscribeTest.cpp
    STRINGS     Source/Strings.cpp)

# Gewichte des Netzes (aus Spotifys Basic Pitch, Apache-2.0; Tools/export_weights.py) als BinaryData
juce_add_binary_data(PbTranscribeModel
    HEADER_NAME TranscribeModelData.h
    NAMESPACE   TranscribeModelData
    SOURCES     Resources/model/basic-pitch-nmp.bin)

target_link_libraries(PbTranscribe PRIVATE PbTranscribeModel juce::juce_audio_formats)
target_compile_definitions(PbTranscribe PUBLIC JUCE_USE_MP3AUDIOFORMAT=1)

# Messtest: Modell gegen die Referenz des Originals, Noten aus synthetischem Material, Laufzeit
target_link_libraries(PbTranscribeTest PRIVATE PbTranscribeModel juce::juce_audio_formats)
target_compile_definitions(PbTranscribeTest PRIVATE
    PB_TRANSCRIBE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/Tests/data")

if(MSVC)
    # Faltungen und Skalarprodukte im Netz: Vektorisierung von Summen erlauben
    set_source_files_properties(Source/Engine/BasicPitchModel.cpp Source/Engine/Transcriber.cpp
        PROPERTIES COMPILE_OPTIONS "/fp:fast")
endif()

design_system_add_test()
