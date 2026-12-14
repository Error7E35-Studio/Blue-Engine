# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
cmake_minimum_required(VERSION 3.25)
project(BlueEngineDeveloperBeta25 LANGUAGES CXX ASM)

option(BLUE_ARCHITECTURE_ONLY
    "Build only the portable architecture DLL and assembly SIMD smoke test" OFF)
set(BLUE_TIER0_LINKAGE "SHARED" CACHE STRING
    "Build tier0 as SHARED (default) or STATIC")
set_property(CACHE BLUE_TIER0_LINKAGE PROPERTY STRINGS SHARED STATIC)
string(TOUPPER "${BLUE_TIER0_LINKAGE}" BLUE_TIER0_LIBRARY_TYPE)
if(NOT BLUE_TIER0_LIBRARY_TYPE STREQUAL "SHARED" AND
   NOT BLUE_TIER0_LIBRARY_TYPE STREQUAL "STATIC")
    message(FATAL_ERROR
        "BLUE_TIER0_LINKAGE must be SHARED or STATIC, got '${BLUE_TIER0_LINKAGE}'")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(BLUE_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Blue Engine Core")

if(BLUE_ARCHITECTURE_ONLY)
    string(TOLOWER "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}"
        BLUE_ARCHITECTURE_RUNTIME_NAME)
    set(BLUE_RUNTIME_DIR
        "${CMAKE_CURRENT_SOURCE_DIR}/game/${BLUE_ARCHITECTURE_RUNTIME_NAME}")
    add_subdirectory("${BLUE_CORE_DIR}/IArchitecture"
        "${CMAKE_CURRENT_BINARY_DIR}/IArchitecture")
    add_executable(blue_architecture_simd_smoke
        "${BLUE_CORE_DIR}/tests/ArchitectureSIMDSmoke.cpp")
    target_link_libraries(blue_architecture_simd_smoke PRIVATE IArchitecture)
    if(APPLE)
        set(BLUE_ARCHITECTURE_TEST_RPATH "@loader_path")
    else()
        set(BLUE_ARCHITECTURE_TEST_RPATH "$ORIGIN")
    endif()
    set_target_properties(blue_architecture_simd_smoke PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${BLUE_RUNTIME_DIR}"
        BUILD_RPATH "${BLUE_ARCHITECTURE_TEST_RPATH}")
    enable_testing()
    add_test(NAME blue_architecture_simd_smoke
        COMMAND blue_architecture_simd_smoke)
    return()
endif()

if(NOT APPLE)
    message(FATAL_ERROR "This CMake entry point currently targets macOS. Use everything.sln on Windows.")
endif()
if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
    message(FATAL_ERROR "The Developer Beta 2.5 macOS port currently requires Apple Silicon (arm64).")
endif()

set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "Blue Engine macOS architecture" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum supported macOS version")

set(BLUE_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/game/macos")

add_subdirectory("${BLUE_CORE_DIR}/IArchitecture"
    "${CMAKE_CURRENT_BINARY_DIR}/IArchitecture")

add_library(tier0 ${BLUE_TIER0_LIBRARY_TYPE}
    "${BLUE_CORE_DIR}/tier0/src/Assert.cpp"
    "${BLUE_CORE_DIR}/tier0/src/Log.cpp"
    "${BLUE_CORE_DIR}/tier0/src/OSMacOS.cpp"
    "${BLUE_CORE_DIR}/tier0/src/Tier0.cpp")
target_include_directories(tier0 PUBLIC
    "${BLUE_CORE_DIR}/tier0/include"
    "${BLUE_CORE_DIR}/IArchitecture")
target_link_libraries(tier0 PUBLIC IArchitecture)
if(BLUE_TIER0_LIBRARY_TYPE STREQUAL "SHARED")
    target_compile_definitions(tier0 PRIVATE BLUE_TIER0_EXPORTS)
else()
    target_compile_definitions(tier0 PUBLIC BLUE_TIER0_STATIC)
endif()
set_target_properties(tier0 PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${BLUE_RUNTIME_DIR}"
    LIBRARY_OUTPUT_DIRECTORY "${BLUE_RUNTIME_DIR}"
    RUNTIME_OUTPUT_DIRECTORY "${BLUE_RUNTIME_DIR}")

add_library(BlueEngineCore STATIC
    "${BLUE_CORE_DIR}/Engine/ECS/BlueSystemScheduler.cpp"
    "${BLUE_CORE_DIR}/Engine/Jobs/BlueJobSystem.cpp")
target_include_directories(BlueEngineCore PUBLIC
    "${BLUE_CORE_DIR}/Engine"
    "${BLUE_CORE_DIR}/Engine/ECS"
    "${BLUE_CORE_DIR}/Engine/Jobs")
target_link_libraries(BlueEngineCore PUBLIC tier0)
set_target_properties(BlueEngineCore PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${BLUE_RUNTIME_DIR}")

add_executable(blue_macos_core_smoke
    "${BLUE_CORE_DIR}/tests/MacOSCoreSmoke.cpp")
target_link_libraries(blue_macos_core_smoke PRIVATE BlueEngineCore)
set_target_properties(blue_macos_core_smoke PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${BLUE_RUNTIME_DIR}"
    BUILD_RPATH "@loader_path")

add_executable(blue_architecture_simd_smoke
    "${BLUE_CORE_DIR}/tests/ArchitectureSIMDSmoke.cpp")
target_link_libraries(blue_architecture_simd_smoke PRIVATE IArchitecture)
set_target_properties(blue_architecture_simd_smoke PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${BLUE_RUNTIME_DIR}"
    BUILD_RPATH "@loader_path")

enable_testing()
add_test(NAME blue_macos_core_smoke COMMAND blue_macos_core_smoke)
add_test(NAME blue_architecture_simd_smoke COMMAND blue_architecture_simd_smoke)
