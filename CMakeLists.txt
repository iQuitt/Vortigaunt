cmake_minimum_required(VERSION 3.15)

project(Vortigaunt LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILD_GUI "Build GUI application (requires Qt6)" ON)

set(PROJECT_ROOT_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(ASSIMP_STATIC_LIB ON)

set(VORTIGAUNT_VERSION_MAJOR 2)
set(VORTIGAUNT_VERSION_MINOR 0)
set(VORTIGAUNT_VERSION_PATCH 0)
set(VORTIGAUNT_VERSION_SUFFIX "b")
set(VORTIGAUNT_VERSION_STRING "${VORTIGAUNT_VERSION_MAJOR}.${VORTIGAUNT_VERSION_MINOR}.${VORTIGAUNT_VERSION_PATCH}${VORTIGAUNT_VERSION_SUFFIX}")

# Git info
find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        OUTPUT_VARIABLE VORTIGAUNT_GIT_COMMIT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse --abbrev-ref HEAD
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        OUTPUT_VARIABLE VORTIGAUNT_GIT_BRANCH
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        OUTPUT_VARIABLE VORTIGAUNT_GIT_COMMIT_HASH
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
else()
    set(VORTIGAUNT_GIT_COMMIT "unknown")
    set(VORTIGAUNT_GIT_BRANCH "unknown")
    set(VORTIGAUNT_GIT_COMMIT_HASH "unknown")
endif()

# Build type
if(NOT CMAKE_BUILD_TYPE)
    set(VORTIGAUNT_BUILD_TYPE "Unknown")
else()
    set(VORTIGAUNT_BUILD_TYPE "${CMAKE_BUILD_TYPE}")
endif()

# OS
if(WIN32)
    set(VORTIGAUNT_OS "Windows")
else()
    set(VORTIGAUNT_OS "Linux")
endif()


# Count lines of code at configure time
file(GLOB_RECURSE ALL_SOURCE_FILES "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.hpp")
set(VORTIGAUNT_LINES_OF_CODE 0)
foreach(SRC_FILE ${ALL_SOURCE_FILES})
    file(STRINGS "${SRC_FILE}" LINES)
    list(LENGTH LINES LINE_COUNT)
    math(EXPR VORTIGAUNT_LINES_OF_CODE "${VORTIGAUNT_LINES_OF_CODE} + ${LINE_COUNT}")
endforeach()
message(STATUS "Vortigaunt: ${VORTIGAUNT_LINES_OF_CODE} lines of code")

# Generate version header
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/VortigauntVersion.h.in"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/VortigauntVersion.h"
    @ONLY
)

# Third-party dependencies (all managed via targets)
add_subdirectory(ThirdParty)

if(BUILD_GUI)
    # Qt6 - only needed for GUI builds
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)
    set(CMAKE_AUTOUIC ON)
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network OpenGL OpenGLWidgets LinguistTools Multimedia)
else()
    message(STATUS "BUILD_GUI=OFF, building CLI only (no Qt required)")
endif()

add_subdirectory(src)

# studiomdl from the Half-Life SDK, changed for Vortigaunt. For now its only support Windows
get_target_property(VORTIGAUNT_TOOL_DIR VortigauntTool BINARY_DIR)
if(WIN32)
    add_subdirectory(tools/studiomdl)
    set_target_properties(studiomdl PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${VORTIGAUNT_TOOL_DIR}")
    add_dependencies(VortigauntTool studiomdl)
endif()

# Plugins: every folder of plugins/ with a CMakeLists.txt, each built into <program>/plugins/<name>/<name>.dll.
# A plugin's folder can live in another repository; Vortigaunt only needs src/plugin/VortigauntPlugin.h.
option(VORTIGAUNT_PLUGINS "Build the plugins found in plugins/" ON)
set(VORTIGAUNT_PLUGIN_OUTPUT_DIR "${VORTIGAUNT_TOOL_DIR}/plugins")
# vortigaunt_add_plugin(<name> <sources>...): a plugin library named and placed as the program looks for it
function(vortigaunt_add_plugin name)
    add_library(${name} MODULE ${ARGN})
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/src")
    set_target_properties(${name} PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${name}"
        DEBUG_POSTFIX ""
        LIBRARY_OUTPUT_DIRECTORY "${VORTIGAUNT_PLUGIN_OUTPUT_DIR}/${name}"
        RUNTIME_OUTPUT_DIRECTORY "${VORTIGAUNT_PLUGIN_OUTPUT_DIR}/${name}"
        FOLDER "Plugins"
    )
    install(TARGETS ${name} LIBRARY DESTINATION "plugins/${name}" RUNTIME DESTINATION "plugins/${name}")
    add_dependencies(VortigauntTool ${name})
    if(TARGET VortigauntTool_gui)
        add_dependencies(VortigauntTool_gui ${name})
    endif()
endfunction()
if(VORTIGAUNT_PLUGINS)
    file(GLOB VORTIGAUNT_PLUGIN_FOLDERS LIST_DIRECTORIES true "${CMAKE_CURRENT_SOURCE_DIR}/plugins/*")
    foreach(folder ${VORTIGAUNT_PLUGIN_FOLDERS})
        if(IS_DIRECTORY "${folder}" AND EXISTS "${folder}/CMakeLists.txt")
            add_subdirectory("${folder}")
        endif()
    endforeach()
endif()

option(VORTIGAUNT_TESTS "Build the regression tests (ctest)" ON)
if(VORTIGAUNT_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    enable_testing()
    add_subdirectory(tests)
endif()
