# usage: cmake -DFILE=<elf> -P CheckNoBundledEgl.cmake
# CEF and Electron ship an EGL of their own (soname libEGL.so). Linked by accident it is loaded from the install folder
# and answers every EGL call instead of the system's libEGL.so.1 (no device enumeration: headless rendering and Qt's
# Wayland OpenGL fail). Better a failed build than that engine.
find_program(LWE_READELF readelf)

if(NOT LWE_READELF)
    return()
endif()

execute_process(COMMAND ${LWE_READELF} -d ${FILE} OUTPUT_VARIABLE dynamic ERROR_QUIET)

if(dynamic MATCHES "Shared library: \\[(libEGL|libGLESv2)\\.so\\]")
    message(FATAL_ERROR "${FILE} depends on ${CMAKE_MATCH_1}.so (a bundled copy from CEF or Electron) instead of "
        "${CMAKE_MATCH_1}.so.1. A plain library search found it, usually through PATH or CMAKE_PREFIX_PATH: remove the "
        "folder with that file from them, delete CMakeCache.txt and configure again.")
endif()
