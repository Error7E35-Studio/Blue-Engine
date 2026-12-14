# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.
set(BLUE_ARCHITECTURE_SOURCES
    Architecture_ARM64.cpp
    Architecture_PowerPC64.cpp
    Architecture_RISC-V.cpp
    Architecture_x86-64.cpp
    IArchitectureFactory.cpp
    SIMDDispatch.cpp)

string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" BLUE_ARCHITECTURE_PROCESSOR)
if(BLUE_ARCHITECTURE_PROCESSOR MATCHES "^(arm64|aarch64)$")
    list(APPEND BLUE_ARCHITECTURE_SOURCES SIMD_NEON_AArch64.S)
    set(BLUE_ASSEMBLY_BACKEND BLUE_HAS_NEON_ASM=1)
elseif(BLUE_ARCHITECTURE_PROCESSOR MATCHES "^(riscv64|rv64)$")
    list(APPEND BLUE_ARCHITECTURE_SOURCES SIMD_RVV_RV64.S)
    set(BLUE_ASSEMBLY_BACKEND BLUE_HAS_RVV_ASM=1)
elseif(BLUE_ARCHITECTURE_PROCESSOR MATCHES "^(ppc64le|powerpc64le)$")
    list(APPEND BLUE_ARCHITECTURE_SOURCES SIMD_VSX_PPC64LE.S)
    set(BLUE_ASSEMBLY_BACKEND BLUE_HAS_VSX_ASM=1)
else()
    message(FATAL_ERROR
        "No GNU/Clang assembly SIMD backend for ${CMAKE_SYSTEM_PROCESSOR}")
endif()

add_library(IArchitecture SHARED ${BLUE_ARCHITECTURE_SOURCES})
target_compile_definitions(IArchitecture PRIVATE
    BLUE_ARCHITECTURE_BUILD=1
    ${BLUE_ASSEMBLY_BACKEND})
target_include_directories(IArchitecture PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(IArchitecture PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${BLUE_RUNTIME_DIR}"
    BUILD_RPATH "@loader_path"
    INSTALL_NAME_DIR "@rpath")
