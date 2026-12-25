cmake_minimum_required(VERSION 3.28)

project(KeySnap VERSION 1.0.0 LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJCXX)
endif()

if(WIN32 AND NOT (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"))
    message(FATAL_ERROR "KeySnap must be built with clang-cl")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

option(KEYSNAP_BUILD_PLUGIN "Build the VST3 and Standalone (OFF: test DSP DLL only)" ON)
option(KEYSNAP_BUILD_TESTS "Build the DLLs used by the Python tests" ON)

set(KEYSNAP_DSP_SOURCES
        Source/DSP/BinCompressor.cpp
        Source/DSP/BinSaturator.cpp
        Source/DSP/ContourMap.cpp
        Source/DSP/Fft.cpp
        Source/DSP/KeySnapEngine.cpp
        Source/DSP/NoteTarget.cpp
        Source/DSP/PitchSnapper.cpp
        Source/DSP/SpectralGate.cpp
        Source/DSP/StftFrame.cpp
)

set(KEYSNAP_PLUGIN_SOURCES
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/GUI/PeakTracker.cpp
        Source/GUI/Shapes.cpp
        Source/GUI/SnapPage.cpp
        Source/GUI/ToneLevels.cpp
        Source/GUI/TonePage.cpp
        Source/GUI/ToneView.cpp
        Source/GUI/Widgets.cpp
        Source/GUI/Gpu/GpuAtlas.cpp
        Source/GUI/Gpu/GpuCanvas.cpp
        Source/GUI/Gpu/GpuEditorSurface.cpp
        Source/GUI/Gpu/GpuRenderer.cpp
        Source/GUI/Gpu/GpuResources.cpp
        Source/GUI/Gpu/GpuTone.cpp
)

include(FetchContent)
# DSP-only builds need just the JUCE headers; a nonexistent subdir skips its configure step
if(NOT KEYSNAP_BUILD_PLUGIN)
    set(KEYSNAP_JUCE_SUBDIR SOURCE_SUBDIR headers-only)
endif()
# SYSTEM: no warnings from JUCE headers
FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.0
        GIT_SHALLOW TRUE
        SYSTEM
        ${KEYSNAP_JUCE_SUBDIR}
)
if(KEYSNAP_BUILD_PLUGIN)
    FetchContent_Declare(juce_webgpu
            GIT_REPOSITORY https://github.com/wheatBread1306/juce-webgpu.git
            GIT_TAG v0.1.2
            GIT_SHALLOW TRUE
            SYSTEM
    )
    FetchContent_MakeAvailable(JUCE juce_webgpu)
else()
    FetchContent_MakeAvailable(JUCE)
endif()

# RelWithDebInfo = Release + debug info, for inspecting assembly.
# Applies to every target created below, including the JUCE wrappers.
set(KEYSNAP_OPTIMISED $<CONFIG:Release,RelWithDebInfo>)
if(WIN32)
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "/O2 /Ob2 /DNDEBUG")
    set(CMAKE_C_FLAGS_RELWITHDEBINFO "/O2 /Ob2 /DNDEBUG")
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
    add_compile_options(
            /utf-8 /arch:AVX2
            "$<${KEYSNAP_OPTIMISED}:/clang:-O3;/fp:fast;/GS-;/Gy;/Gw;-flto>"
    )
    add_link_options(
            "$<${KEYSNAP_OPTIMISED}:/OPT:REF;/OPT:ICF;/opt:lldlto=3;/opt:lldltojobs=all;/INCREMENTAL:NO>"
    )
else()
    add_compile_options("$<${KEYSNAP_OPTIMISED}:-O3;-ffast-math;-flto>")
    add_link_options("$<${KEYSNAP_OPTIMISED}:-flto>")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64")
        add_compile_options(-mavx2 -mfma)
    endif()
endif()

# Per source, not per target: JUCE modules compile inside the same targets
if(WIN32)
    set(KEYSNAP_WARNING_OPTIONS /W4 /WX)
else()
    set(KEYSNAP_WARNING_OPTIONS -Wall -Wextra -Werror)
endif()
set_source_files_properties(${KEYSNAP_DSP_SOURCES} ${KEYSNAP_PLUGIN_SOURCES} Tests/DspApi.cpp
        Tests/PluginApi.cpp PROPERTIES COMPILE_OPTIONS "${KEYSNAP_WARNING_OPTIONS}")

if(KEYSNAP_BUILD_TESTS)
    add_library(KeySnapDsp SHARED Tests/DspApi.cpp Source/GUI/PeakTracker.cpp Source/GUI/ToneLevels.cpp ${KEYSNAP_DSP_SOURCES})
    target_include_directories(KeySnapDsp PRIVATE Source)
    target_include_directories(KeySnapDsp SYSTEM PRIVATE ${juce_SOURCE_DIR}/modules)
endif()

if(NOT KEYSNAP_BUILD_PLUGIN)
    return()
endif()

# Do not change the codes: hosts would treat it as another plugin and break saved sessions
juce_add_plugin(KeySnap
        VERSION "${PROJECT_VERSION}"
        PLUGIN_NAME "KeySnap"
        PRODUCT_NAME "KeySnap"
        COMPANY_NAME "WheatBreadPlugins"
        PLUGIN_MANUFACTURER_CODE Whbr
        PLUGIN_CODE Kysn
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        FORMATS VST3 Standalone
        VST3_CATEGORIES Fx "Pitch Shift"
)

target_sources(KeySnap PRIVATE ${KEYSNAP_DSP_SOURCES} ${KEYSNAP_PLUGIN_SOURCES})
target_include_directories(KeySnap PRIVATE Source)
target_compile_definitions(KeySnap PUBLIC
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        DONT_SET_USING_NAMESPACE_JUCE=1
)
juce_add_binary_data(KeySnapShaders
        HEADER_NAME Shaders.h
        NAMESPACE Shaders
        SOURCES
        Source/GUI/Shaders/blit.wgsl
        Source/GUI/Shaders/tone.wgsl
        Source/GUI/Shaders/ui.wgsl
)

juce_add_binary_data(KeySnapFonts
        HEADER_NAME Fonts.h
        NAMESPACE FontData
        SOURCES
        Source/GUI/Fonts/IBMPlexSans-Medium.ttf
        Source/GUI/Fonts/IBMPlexSans-Regular.ttf
        Source/GUI/Fonts/IBMPlexSans-SemiBold.ttf
)

target_link_libraries(KeySnap PRIVATE
        KeySnapFonts
        KeySnapShaders
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce_webgpu::juce_webgpu
)

if(KEYSNAP_BUILD_TESTS)
    add_library(KeySnapPluginApi SHARED Tests/PluginApi.cpp)
    target_link_libraries(KeySnapPluginApi PRIVATE KeySnap)
    target_include_directories(KeySnapPluginApi PRIVATE Source)
    target_include_directories(KeySnapPluginApi SYSTEM PRIVATE $<TARGET_PROPERTY:KeySnap,INCLUDE_DIRECTORIES>)
    target_compile_definitions(KeySnapPluginApi PRIVATE $<TARGET_PROPERTY:KeySnap,COMPILE_DEFINITIONS>)
endif()
