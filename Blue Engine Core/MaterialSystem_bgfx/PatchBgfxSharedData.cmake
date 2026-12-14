# Copyright (c) 2026 Error7E35 Studio
# See the repository LICENSE.txt for Blue Engine licensing terms.

# Device DLLs share the common bgfx state rather than linking private copies.
set(private_header "${BGFX_SRC}/bgfx_p.h")
file(READ "${private_header}" content)
if(NOT content MATCHES "BLUE_BGFX_SHARED_DATA")
 set(anchor "\textern InternalData g_internalData;")
 string(FIND "${content}" "${anchor}" anchor_position)
 if(anchor_position EQUAL -1)
  message(FATAL_ERROR "Unsupported bgfx private header; review the shared-data adapter.")
 endif()
 set(annotation "#if defined(_WIN32) && defined(BLUE_BGFX_DEVICE_BUILD)\n# define BLUE_BGFX_SHARED_DATA __declspec(dllimport)\n#elif defined(_WIN32) && defined(BLUE_BGFX_COMMON_BUILD)\n# define BLUE_BGFX_SHARED_DATA __declspec(dllexport)\n#else\n# define BLUE_BGFX_SHARED_DATA\n#endif\n")
 string(REPLACE "${anchor}" "${annotation}${anchor}" content "${content}")
 foreach(declaration "InternalData g_internalData" "PlatformData g_platformData" "bool g_platformDataChangedSinceReset" "const uint32_t g_uniformTypeSize[UniformType::Count+1]" "CallbackI* g_callback" "bx::AllocatorI* g_allocator" "Caps g_caps")
  string(FIND "${content}" "extern ${declaration};" declaration_position)
  if(declaration_position EQUAL -1)
   message(FATAL_ERROR "bgfx shared-data declaration changed: ${declaration}")
  endif()
  string(REPLACE "extern ${declaration};" "extern BLUE_BGFX_SHARED_DATA ${declaration};" content "${content}")
 endforeach()
 file(WRITE "${private_header}" "${content}")
endif()
