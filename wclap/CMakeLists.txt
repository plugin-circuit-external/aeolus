# Aeolus as a WCLAP, see circuit-forge/cmake/circuit-forge.cmake for the two configurations. The original's CMakeLists.txt builds with
# its own JUCE for desktop systems.
cmake_minimum_required(VERSION 3.25)
project(aeolus-wclap VERSION 0.3.0 LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CIRCUIT_FORGE "${CMAKE_CURRENT_LIST_DIR}/../../circuit-forge" CACHE PATH "circuit-forge checkout")

set(CIRCUIT_FORGE_JUCE_DEFINITIONS
    JucePlugin_Name="Aeolus" JucePlugin_Desc="Aeolus" JucePlugin_Manufacturer="Arthur Benilov" JucePlugin_ManufacturerWebsite=""
    JucePlugin_VersionString="${PROJECT_VERSION}" JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1
    JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0 JucePlugin_EditorRequiresKeyboardFocus=0)
include("${CIRCUIT_FORGE}/cmake/circuit-forge-juce.cmake")

set(ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
set(SRC "${ROOT}/Source")
set(BUNDLE "${CMAKE_BINARY_DIR}/aeolus.wclap")

# Not from the original: fft, adsrenv, worker and sema, see NOTES.md
file(GLOB SOURCES CONFIGURE_DEPENDS "${SRC}/aeolus/*.cpp" "${SRC}/aeolus/dsp/*.cpp")
list(FILTER SOURCES EXCLUDE REGEX "/(fft|adsrenv|worker|sema)\\.cpp$")
list(APPEND SOURCES "${SRC}/PluginProcessor.cpp" "${SRC}/Parameters.cpp" aeolus/worker.cpp)

# The original's organ, with our own ranks for ten stops
file(GLOB STOPS CONFIGURE_DEPENDS "${ROOT}/Resources/stops/*.ae0" "${ROOT}/Resources/stops/custom/*.json")
list(FILTER STOPS EXCLUDE REGEX "/(II_cornet[1-5]|mixtur[1-5])\\.ae0$")
file(GLOB OUR_STOPS CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/stops/*.json")
set(DATA ${STOPS} ${OUR_STOPS} "${ROOT}/Resources/configs/default_organ.json")

if(CIRCUIT_FORGE_VARIANT STREQUAL "editor")
    file(GLOB LOOK CONFIGURE_DEPENDS "${ROOT}/Resources/fonts/*.ttf" "${CMAKE_CURRENT_LIST_DIR}/images/*.svg")
    file(GLOB UI CONFIGURE_DEPENDS "${SRC}/ui/*.cpp")
    circuit_forge_binary_data(WEB_FONTS WebFonts "${CIRCUIT_FORGE}/.toolchains/fonts/DejaVuSans.ttf")
    circuit_forge_binary_data(RESOURCES BinaryData ${DATA} ${LOOK})
    add_executable(plugin_editor editor.cpp ${SOURCES} "${SRC}/PluginEditor.cpp" ${UI} ${WEB_FONTS} ${RESOURCES})
    set(TARGET plugin_editor)
    circuit_forge_editor(plugin_editor BUNDLE "${BUNDLE}" PAGE "${CMAKE_CURRENT_LIST_DIR}/index.html")
else()
    file(GLOB RESPONSES CONFIGURE_DEPENDS "${ROOT}/Resources/irs/*.wav")
    circuit_forge_binary_data(RESOURCES BinaryData ${DATA} ${RESPONSES})
    add_executable(plugin_module module.cpp ${SOURCES} ${RESOURCES} "${CIRCUIT_FORGE}/modules/wclap_juce/plugin.cpp")
    target_compile_definitions(plugin_module PRIVATE AEOLUS_NO_EDITOR=1)
    set(TARGET plugin_module)
    circuit_forge_module(plugin_module BUNDLE "${BUNDLE}")
    add_custom_command(TARGET plugin_module POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "${ROOT}/LICENSE.txt" "${BUNDLE}/LICENSE" VERBATIM)
endif()

# This folder first: its headers in aeolus and mts replace the original's
target_include_directories(${TARGET} BEFORE PRIVATE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_LIST_DIR}/shim"
    "${CMAKE_CURRENT_BINARY_DIR}/generated" "${SRC}")
target_compile_definitions(${TARGET} PRIVATE AEOLUS_NO_CUSTOM_ORGAN=1 AEOLUS_NO_MTS=1)
target_compile_options(${TARGET} PRIVATE -w)
target_link_libraries(${TARGET} PRIVATE circuit_forge_juce)
