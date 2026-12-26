cmake_minimum_required(VERSION 4.0)
project(mxtune_tests CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.7.1
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(Catch2)

set(SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src")

add_executable(mxtune_tests
    test_midi_msg.cpp
    test_delay.cpp
    test_ring_buffer.cpp
    test_undo_redo.cpp
    test_auto_tune.cpp
    test_manual_tune.cpp
    test_pitch_shifter_talent.cpp
    test_pitch_shifter_smb.cpp
    test_svf_filter.cpp
    test_smb_regression.cpp
    test_voiced_correction.cpp
    test_pitch_motion.cpp
    test_vocal_analysis.cpp
    test_parameter_updates.cpp
    ${SRC_DIR}/midi_msg.cpp
    ${SRC_DIR}/delay.cpp
    ${SRC_DIR}/ring_buffer.cpp
    ${SRC_DIR}/auto_tune.cpp
    ${SRC_DIR}/manual_tune.cpp
    ${SRC_DIR}/undo_redo.cpp
    ${SRC_DIR}/pitch_shifter_talent.cpp
    ${SRC_DIR}/pitch_shifter_smb.cpp
    ${SRC_DIR}/smbPitchShift.cpp
)

if(MSVC)
    target_compile_definitions(mxtune_tests PRIVATE _USE_MATH_DEFINES)
endif()

target_include_directories(mxtune_tests PRIVATE ${SRC_DIR})
target_link_libraries(mxtune_tests PRIVATE Catch2::Catch2WithMain)

enable_testing()
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)
catch_discover_tests(mxtune_tests)

# Exercise the real processor and state format when the plugin is available.
if(TARGET MXTune)
    add_executable(mxtune_plugin_tests test_plugin_regression.cpp)
    if(MXTUNE_ENABLE_ARA)
        # Plugin wrappers normally compile the ARA SDK implementation. The
        # processor test executable has no wrapper, so compile it here as well.
        target_sources(mxtune_plugin_tests PRIVATE
            "${MXTUNE_JUCE_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_ARA.cpp")
    endif()
    target_include_directories(mxtune_plugin_tests PRIVATE
        $<TARGET_PROPERTY:MXTune,INCLUDE_DIRECTORIES>
        ${CMAKE_BINARY_DIR}/MXTune_artefacts/JuceLibraryCode
        ${SRC_DIR} ${SRC_DIR}/plugin)
    target_compile_definitions(mxtune_plugin_tests PRIVATE
        $<TARGET_PROPERTY:MXTune,COMPILE_DEFINITIONS>
        MXTUNE_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    target_link_libraries(mxtune_plugin_tests PRIVATE MXTune Catch2::Catch2WithMain)
    catch_discover_tests(mxtune_plugin_tests)
endif()
