cmake_minimum_required(VERSION 4.0)

file(READ "${CMAKE_CURRENT_LIST_DIR}/VERSION" MXTUNE_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/VERSION")
string(STRIP "${MXTUNE_VERSION}" MXTUNE_VERSION)
project(MXTune VERSION ${MXTUNE_VERSION})

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(MXTUNE_COPY_PLUGIN_AFTER_BUILD "Copy built plugins to the system plugin directory" ON)
option(MXTUNE_BUILD_TESTS "Build DSP and plugin regression tests" OFF)
option(MXTUNE_ENABLE_ARA "Build experimental ARA integration" OFF)
set(MXTUNE_ARA_SDK_DIR "" CACHE PATH "ARA SDK root containing ARA_API and ARA_Library")


set(MXTUNE_JUCE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/JUCE" CACHE PATH "JUCE source directory")
add_subdirectory("${MXTUNE_JUCE_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/JUCE")

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
if(WIN32)
    # Imported targets select the correct Debug/Release libraries in multi-config builds.
    find_package(FFTW3f CONFIG REQUIRED)
    find_package(Aubio CONFIG REQUIRED)
    find_package(SoundTouch CONFIG REQUIRED)
    find_package(SampleRate CONFIG REQUIRED)
    find_path(RUBBERBAND_INCLUDE_DIR NAMES rubberband/RubberBandStretcher.h REQUIRED)
    if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
        set(_vcpkg_prefix "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
        find_library(RUBBERBAND_LIBRARY_RELEASE NAMES rubberband
            PATHS "${_vcpkg_prefix}/lib" NO_DEFAULT_PATH REQUIRED)
        find_library(RUBBERBAND_LIBRARY_DEBUG NAMES rubberband
            PATHS "${_vcpkg_prefix}/debug/lib" NO_DEFAULT_PATH)
    else()
        find_library(RUBBERBAND_LIBRARY_RELEASE NAMES rubberband REQUIRED)
    endif()
    include(SelectLibraryConfigurations)
    select_library_configurations(RUBBERBAND)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFTW3F     REQUIRED IMPORTED_TARGET fftw3f)
    pkg_check_modules(AUBIO      REQUIRED IMPORTED_TARGET aubio)
    pkg_check_modules(SOUNDTOUCH REQUIRED IMPORTED_TARGET soundtouch)
    pkg_check_modules(RUBBERBAND REQUIRED IMPORTED_TARGET rubberband)
    # soundtouch.pc reports the soundtouch/ subdir as its include path, but our
    # code uses #include <soundtouch/SoundTouch.h> — step up to the parent.
    get_filename_component(_soundtouch_inc_parent "${SOUNDTOUCH_INCLUDE_DIRS}" DIRECTORY)
    if(NOT APPLE)
        pkg_check_modules(SAMPLERATE REQUIRED IMPORTED_TARGET samplerate)
    endif()
endif()

# ---------------------------------------------------------------------------
# Plugin target
# ---------------------------------------------------------------------------
if(APPLE)
    set(_MXTUNE_FORMATS VST3 AU)
else()
    set(_MXTUNE_FORMATS VST3)
endif()

if(MXTUNE_ENABLE_ARA)
    if(NOT EXISTS "${MXTUNE_ARA_SDK_DIR}/ARA_API/ARAInterface.h"
       OR NOT EXISTS "${MXTUNE_ARA_SDK_DIR}/ARA_Library/PlugIn/ARAPlug.h"
       OR NOT EXISTS "${MXTUNE_ARA_SDK_DIR}/ARA_Library/Utilities/ARAChannelArrangement.cpp")
        message(FATAL_ERROR "MXTUNE_ENABLE_ARA requires the populated JUCE-compatible ARA SDK 2.2.0")
    endif()
    juce_set_ara_sdk_path("${MXTUNE_ARA_SDK_DIR}")
endif()

juce_add_plugin(MXTune
    COMPANY_NAME                "MXTune"
    PLUGIN_MANUFACTURER_CODE    MxTn
    PLUGIN_CODE                 MxTu
    FORMATS                     ${_MXTUNE_FORMATS}
    PRODUCT_NAME                "MXTune"
    DESCRIPTION                 "pitch correction"
    VERSION                     "${MXTUNE_VERSION}"
    IS_ARA_EFFECT               ${MXTUNE_ENABLE_ARA}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES             "Fx" "Pitch Shift" "Stereo"
    AU_MAIN_TYPE                kAudioUnitType_Effect
    AU_SANDBOX_SAFE             TRUE
    COPY_PLUGIN_AFTER_BUILD     ${MXTUNE_COPY_PLUGIN_AFTER_BUILD}
)

juce_generate_juce_header(MXTune)

if(MXTUNE_ENABLE_ARA)
    target_sources(MXTune PRIVATE src/plugin/ARAIntegration.cpp)
endif()


target_sources(MXTune PRIVATE
    src/plugin/OfflineAnalysis.cpp
    src/plugin/KeyDetectGui.cpp
    src/plugin/PluginGui.cpp
    src/plugin/PluginParameter.cpp
    src/plugin/PluginProcessor.cpp
    src/plugin/SettingGui.cpp
    src/auto_tune.cpp
    src/delay.cpp
    src/manual_tune.cpp
    src/midi_msg.cpp
    src/mx_tune.cpp
    src/pitch_detector_aubio.cpp
    src/pitch_detector_talent.cpp
    src/pitch_shifter_rb.cpp
    src/pitch_shifter_smb.cpp
    src/pitch_shifter_st.cpp
    src/pitch_shifter_talent.cpp
    src/ring_buffer.cpp
    src/smbPitchShift.cpp
    src/undo_redo.cpp
)

target_compile_definitions(MXTune
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_WASAPI=0
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_DISPLAY_SPLASH_SCREEN=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
    PRIVATE
        MXTUNE_VERSION="${MXTUNE_VERSION}"
)

target_include_directories(MXTune PRIVATE src src/plugin)

target_link_libraries(MXTune
    PRIVATE
        juce::juce_audio_formats
        juce::juce_audio_basics
        juce::juce_audio_processors
        juce::juce_core
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
)

if(WIN32)
    target_include_directories(MXTune PRIVATE "${RUBBERBAND_INCLUDE_DIR}")
    target_link_libraries(MXTune PRIVATE
        FFTW3::fftw3f
        Aubio::aubio
        SoundTouch::SoundTouch
        ${RUBBERBAND_LIBRARIES}
        SampleRate::samplerate
    )
    # Copy the selected vcpkg configuration beside the actual VST3 binary.
    # The target directory works with both Ninja and multi-config generators.
    if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
        add_custom_command(TARGET MXTune_VST3 POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DRUNTIME_DIR=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<IF:$<CONFIG:Debug>,debug/bin,bin>"
                "-DBUNDLE_DIR=$<TARGET_FILE_DIR:MXTune_VST3>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CopyWindowsRuntime.cmake"
            VERBATIM
        )
    endif()
else()
    target_include_directories(MXTune PRIVATE "${_soundtouch_inc_parent}")
    target_link_libraries(MXTune PRIVATE
        PkgConfig::FFTW3F
        PkgConfig::AUBIO
        PkgConfig::SOUNDTOUCH
        PkgConfig::RUBBERBAND
    )
    if(NOT APPLE)
        target_link_libraries(MXTune PRIVATE PkgConfig::SAMPLERATE)
    endif()
endif()

# ---------------------------------------------------------------------------
# Dev tooling — AudioPluginHost (macOS only, not built by default)
# ---------------------------------------------------------------------------
if(APPLE)
    add_subdirectory("${MXTUNE_JUCE_SOURCE_DIR}/extras/AudioPluginHost" "${CMAKE_CURRENT_BINARY_DIR}/AudioPluginHost" EXCLUDE_FROM_ALL)
endif()

if(MXTUNE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
