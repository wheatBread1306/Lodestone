cmake_minimum_required(VERSION 3.28)

project(Lodestone VERSION 1.0.1 LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

option(LODESTONE_BUILD_PLUGIN "Build the VST3 and Standalone (OFF: test DSP DLL only)" ON)
option(LODESTONE_BUILD_TESTS "Build the DLLs used by the Python tests" ON)

set(LODESTONE_DSP_SOURCES
        Source/DSP/BinCompressor.cpp
        Source/DSP/BinSaturator.cpp
        Source/DSP/ContourMap.cpp
        Source/DSP/Fft.cpp
        Source/DSP/LodestoneEngine.cpp
        Source/DSP/NoteTarget.cpp
        Source/DSP/PitchSnapper.cpp
        Source/DSP/SpectralGate.cpp
        Source/DSP/StftFrame.cpp
)

set(LODESTONE_PLUGIN_SOURCES
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/Presets/PresetBank.cpp
        Source/GUI/AboutPage.cpp
        Source/GUI/PeakTracker.cpp
        Source/GUI/PresetBar.cpp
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
if(NOT LODESTONE_BUILD_PLUGIN)
    set(LODESTONE_JUCE_SUBDIR SOURCE_SUBDIR headers-only)
endif()
# SYSTEM: no warnings from JUCE headers
FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.7
        GIT_SHALLOW TRUE
        SYSTEM
        ${LODESTONE_JUCE_SUBDIR}
)
if(LODESTONE_BUILD_PLUGIN)
    FetchContent_Declare(juce_webgpu
            GIT_REPOSITORY https://github.com/wheatBread1306/juce-webgpu.git
            GIT_TAG v0.1.3
            GIT_SHALLOW TRUE
            SYSTEM
    )
    FetchContent_MakeAvailable(JUCE juce_webgpu)
else()
    FetchContent_MakeAvailable(JUCE)
endif()

# RelWithDebInfo = Release + debug info, for inspecting assembly.
# Applies to every target created below, including the JUCE wrappers.
set(LODESTONE_OPTIMISED $<CONFIG:Release,RelWithDebInfo>)
if(WIN32)
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "/O2 /Ob2 /DNDEBUG")
    set(CMAKE_C_FLAGS_RELWITHDEBINFO "/O2 /Ob2 /DNDEBUG")
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
    add_compile_options(
            /utf-8 /arch:AVX2
            "$<${LODESTONE_OPTIMISED}:/clang:-O3;/GS-;/Gy;/Gw;-flto>"
    )
    add_link_options(
            "$<${LODESTONE_OPTIMISED}:/OPT:REF;/OPT:ICF;/opt:lldlto=3;/opt:lldltojobs=all;/INCREMENTAL:NO>"
    )
else()
    add_compile_options("$<${LODESTONE_OPTIMISED}:-O3;-flto>")
    add_link_options("$<${LODESTONE_OPTIMISED}:-flto>")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64")
        add_compile_options(-mavx2 -mfma)
    endif()
endif()

# Per source, not per target: JUCE modules compile inside the same targets
if(WIN32)
    set(LODESTONE_WARNING_OPTIONS /W4 /WX)
    set(LODESTONE_FAST_MATH /fp:fast)
else()
    set(LODESTONE_WARNING_OPTIONS -Wall -Wextra -Werror)
    set(LODESTONE_FAST_MATH -ffast-math)
endif()
set_source_files_properties(${LODESTONE_PLUGIN_SOURCES} Tests/DspApi.cpp Tests/PluginApi.cpp
        PROPERTIES COMPILE_OPTIONS "${LODESTONE_WARNING_OPTIONS}")
set_source_files_properties(${LODESTONE_DSP_SOURCES}
        PROPERTIES COMPILE_OPTIONS "${LODESTONE_WARNING_OPTIONS};$<${LODESTONE_OPTIMISED}:${LODESTONE_FAST_MATH}>")

if(LODESTONE_BUILD_TESTS)
    add_library(LodestoneDsp SHARED Tests/DspApi.cpp Source/GUI/PeakTracker.cpp Source/GUI/ToneLevels.cpp ${LODESTONE_DSP_SOURCES})
    target_include_directories(LodestoneDsp PRIVATE Source)
    target_include_directories(LodestoneDsp SYSTEM PRIVATE ${juce_SOURCE_DIR}/modules)
endif()

if(NOT LODESTONE_BUILD_PLUGIN)
    return()
endif()

# Do not change the codes: hosts would treat it as another plugin and break saved sessions
juce_add_plugin(Lodestone
        VERSION "${PROJECT_VERSION}"
        PLUGIN_NAME "Lodestone"
        PRODUCT_NAME "Lodestone"
        COMPANY_NAME "WheatBreadPlugins"
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Source/GUI/Logo/icon.svg"
        PLUGIN_MANUFACTURER_CODE Whbr
        PLUGIN_CODE Lods
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        FORMATS VST3 Standalone
        VST3_CATEGORIES Fx "Pitch Shift"
)

target_sources(Lodestone PRIVATE ${LODESTONE_DSP_SOURCES} ${LODESTONE_PLUGIN_SOURCES})
target_include_directories(Lodestone PRIVATE Source)
target_compile_definitions(Lodestone PUBLIC
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        DONT_SET_USING_NAMESPACE_JUCE=1
)
juce_add_binary_data(LodestoneShaders
        HEADER_NAME Shaders.h
        NAMESPACE Shaders
        SOURCES
        Source/GUI/Shaders/blit.wgsl
        Source/GUI/Shaders/tone.wgsl
        Source/GUI/Shaders/ui.wgsl
)

# IBM Plex Sans: SIL OFL 1.1, see Source/GUI/Fonts/OFL.txt
juce_add_binary_data(LodestoneFonts
        HEADER_NAME Fonts.h
        NAMESPACE FontData
        SOURCES
        Source/GUI/Fonts/IBMPlexSans-Medium.ttf
        Source/GUI/Fonts/IBMPlexSans-Regular.ttf
        Source/GUI/Fonts/IBMPlexSans-SemiBold.ttf
        Source/GUI/Logo/lodestone.ttf
)

file(GLOB LODESTONE_PRESETS CONFIGURE_DEPENDS Source/Presets/Factory/*.lodestone)
juce_add_binary_data(LodestonePresets
        HEADER_NAME FactoryPresets.h
        NAMESPACE FactoryPresets
        SOURCES ${LODESTONE_PRESETS}
)

target_link_libraries(Lodestone PRIVATE
        LodestoneFonts
        LodestonePresets
        LodestoneShaders
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce_webgpu::juce_webgpu
)

if(LODESTONE_BUILD_TESTS)
    add_library(LodestonePluginApi SHARED Tests/PluginApi.cpp)
    target_link_libraries(LodestonePluginApi PRIVATE Lodestone)
    target_include_directories(LodestonePluginApi PRIVATE Source)
    target_include_directories(LodestonePluginApi SYSTEM PRIVATE $<TARGET_PROPERTY:Lodestone,INCLUDE_DIRECTORIES>)
    target_compile_definitions(LodestonePluginApi PRIVATE $<TARGET_PROPERTY:Lodestone,COMPILE_DEFINITIONS>)
endif()
