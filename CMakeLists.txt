cmake_minimum_required(VERSION 3.22)
project(HeberixEQ VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
    add_compile_options(/utf-8)
endif()

option(HEBERIX_BUILD_TESTS "Compilar las pruebas" ON)
set(JUCE_DIR "" CACHE PATH "Carpeta con JUCE ya descargado (opcional)")

if(JUCE_DIR)
    add_subdirectory("${JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.8
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(HeberixEQ
    PRODUCT_NAME "HEBERIX EQ"
    COMPANY_NAME "Heberix"
    PLUGIN_MANUFACTURER_CODE Hbrx
    PLUGIN_CODE Heq8
    FORMATS VST3
    VST3_CATEGORIES Fx EQ
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

set(HEBERIX_SOURCES
    Source/Parameters.cpp
    Source/Presets.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/UI/ResponseGraph.cpp
    Source/UI/BandModule.cpp
    Source/UI/Shortcuts.cpp)

target_sources(HeberixEQ PRIVATE ${HEBERIX_SOURCES})

target_compile_definitions(HeberixEQ PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

# En Linux, desactiva las extensiones X11 opcionales cuyas cabeceras no estén instaladas.
if(UNIX AND NOT APPLE)
    target_link_libraries(HeberixEQ PUBLIC GL)
    include(CheckIncludeFile)
    foreach(pair "XRANDR:X11/extensions/Xrandr.h" "XINERAMA:X11/extensions/Xinerama.h"
                 "XCURSOR:X11/Xcursor/Xcursor.h")
        string(REPLACE ":" ";" pair "${pair}")
        list(GET pair 0 name)
        list(GET pair 1 header)
        check_include_file("${header}" HAVE_${name})
        if(NOT HAVE_${name})
            target_compile_definitions(HeberixEQ PUBLIC JUCE_USE_${name}=0)
        endif()
    endforeach()
endif()

target_link_libraries(HeberixEQ
    PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_opengl
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

if(HEBERIX_BUILD_TESTS)
    enable_testing()

    add_executable(DspTests tests/DspTests.cpp)
    target_include_directories(DspTests PRIVATE Source)
    add_test(NAME dsp COMMAND DspTests)

    add_executable(Benchmark tests/Benchmark.cpp)
    target_include_directories(Benchmark PRIVATE Source)

    # Enlaza el mismo código ya compilado del plugin.
    add_executable(PluginTests tests/PluginTests.cpp)
    target_include_directories(PluginTests PRIVATE Source
        $<TARGET_PROPERTY:HeberixEQ,INCLUDE_DIRECTORIES>)
    target_compile_definitions(PluginTests PRIVATE
        $<TARGET_PROPERTY:HeberixEQ,COMPILE_DEFINITIONS>)
    target_link_libraries(PluginTests PRIVATE HeberixEQ)
    add_test(NAME plugin COMMAND PluginTests)
endif()
