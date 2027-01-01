cmake_minimum_required(VERSION 3.12)
project(linux-wallpaperengine)

# prevent installing to /usr by default so we don't bork anything
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "/opt/${PROJECT_NAME}" CACHE PATH "..." FORCE)
endif()

set_property(GLOBAL PROPERTY OS_FOLDERS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMakeModules")
set(OpenGL_GL_PREFERENCE "LEGACY")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT DEMOMODE)
    set(DEMOMODE 0)
endif()

if(NOT ERRORONLY)
    set(ERRORONLY 0)
endif()

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-narrowing")

option(LWE_LTO "Link time optimization for the engine and its bundled libraries (long link, needs a lot of memory)" OFF)
option(LWE_LINK_TRIM "Put functions and data in their own sections and let the linker drop what is unused" OFF)
if(LWE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT lwe_ipo_ok OUTPUT lwe_ipo_log LANGUAGES C CXX)
    if(NOT lwe_ipo_ok)
        message(FATAL_ERROR "LWE_LTO is not supported by this toolchain: ${lwe_ipo_log}")
    endif()
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
endif()
if(LWE_LINK_TRIM)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -ffunction-sections -fdata-sections")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -ffunction-sections -fdata-sections")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--gc-sections")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -Wl,--gc-sections")
endif()

set(LWE_SANITIZE "" CACHE STRING "Build with sanitizers: address, address;undefined or thread (tools/runtime_analysis.py)")
if(LWE_SANITIZE)
    string(REPLACE ";" "," lwe_sanitize_list "${LWE_SANITIZE}")
    set(lwe_sanitize_flags "-fsanitize=${lwe_sanitize_list} -fno-omit-frame-pointer -g1")
    if(lwe_sanitize_list MATCHES "undefined|thread")
        set(lwe_sanitize_flags "${lwe_sanitize_flags} -fno-sanitize=vptr")
    endif()
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${lwe_sanitize_flags}")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${lwe_sanitize_flags} -Wno-error=maybe-uninitialized -Wno-error=tsan")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=${lwe_sanitize_list}")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -fsanitize=${lwe_sanitize_list}")
endif()

option(LWE_TRACY "Build with Tracy profiler zones on the render loop (off by default, connect tracy-profiler or tracy-capture)" OFF)
option(LWE_TRACY_ON_DEMAND "Tracy only records once a profiler is connected (off: startup and loading are recorded too, which tools/tracy_profile.sh needs for the loader zones)" ON)
set(LWE_TRACY_DIR "" CACHE PATH "A Tracy 0.14.1 source tree to use instead of downloading it")
if(LWE_TRACY)
    if(NOT LWE_TRACY_DIR)
        include(FetchContent)
        FetchContent_Declare(tracy
            URL https://github.com/wolfpld/tracy/archive/refs/tags/v0.14.1.tar.gz
            URL_HASH SHA256=bf4af567e9c7524d07f3caa745fad02fb33bd5694f11910750382d1efbb251c1)
        FetchContent_Populate(tracy)
        set(LWE_TRACY_DIR ${tracy_SOURCE_DIR})
    endif()
    # TracyClient.cpp alone is the whole client, the library it ends up in is a shared one so it needs PIC
    add_library(tracy-client STATIC ${LWE_TRACY_DIR}/public/TracyClient.cpp)
    target_include_directories(tracy-client SYSTEM PUBLIC ${LWE_TRACY_DIR}/public)
    target_compile_definitions(tracy-client PUBLIC LWE_TRACY TRACY_ENABLE)
    if(LWE_TRACY_ON_DEMAND)
        target_compile_definitions(tracy-client PUBLIC TRACY_ON_DEMAND)
    endif()
    set_target_properties(tracy-client PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_link_libraries(tracy-client PUBLIC ${CMAKE_DL_LIBS} pthread)
endif()

find_package(X11)
find_package(OpenGL REQUIRED)
find_package(GLEW REQUIRED)

find_package(DBus REQUIRED)
find_package(GLUT REQUIRED)
find_package(ZLIB REQUIRED)
find_package(SDL2 REQUIRED)
find_package(MPV REQUIRED)
find_package(LZ4 REQUIRED)
find_package(FFMPEG REQUIRED)
find_package(PulseAudio REQUIRED)
find_package(Freetype REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(HARFBUZZ REQUIRED IMPORTED_TARGET harfbuzz)
# scene scripts run on V8 from the system's Node.js library, like WE's scenescript64.dll
find_package(V8 10.2 REQUIRED)

set(ENABLE_OPT OFF)
set(SPIRV_CROSS_FORCE_PIC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(KISSFFT_TEST OFF)
set(KISSFFT_TOOLS OFF)

set(CEF_VERSION "156.0.14+g4fa4ab5+chromium-156.0.8078.48")
# SHA256 of the archives for that version, a CEF_SHA256_<platform> per distribution that is pinned (bump with CEF_VERSION)
set(CEF_SHA256_linux64_minimal "4191ac920a91a052eba04afb6ed830d47aed46a3e246c434a2f062c23588dc8a")
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(default_cef_dist "standard")
else()
    set(default_cef_dist "minimal")
endif()

set(CEF_DISTRIBUTION_TYPE "${default_cef_dist}" CACHE STRING "CEF distribution variant")
set_property(CACHE CEF_DISTRIBUTION_TYPE PROPERTY STRINGS "minimal" "standard")
if("${CMAKE_SYSTEM_NAME}" STREQUAL "Darwin")
    if("${PROJECT_ARCH}" STREQUAL "arm64")
        set(CEF_PLATFORM "macosarm64")
        set(CEF_ARCH_DETECTION "${PROJECT_ARCH}")
    elseif("${PROJECT_ARCH}" STREQUAL "x86_64")
        set(CEF_PLATFORM "macosx64")
        set(CEF_ARCH_DETECTION "${PROJECT_ARCH}")
    elseif("${CMAKE_HOST_SYSTEM_PROCESSOR}" STREQUAL "arm64")
        set(PROJECT_ARCH "arm64")
        set(CEF_PLATFORM "macosarm64")
        set(CEF_ARCH_DETECTION "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    else()
        set(PROJECT_ARCH "x86_64")
        set(CEF_PLATFORM "macosx64")
        set(CEF_ARCH_DETECTION "Default for Darwin")
    endif()
elseif("${CMAKE_SYSTEM_NAME}" STREQUAL "Linux")
    if("${CMAKE_SYSTEM_PROCESSOR}" STREQUAL "arm")
        set(CEF_PLATFORM "linuxarm")
        set(CEF_ARCH_DETECTION "${CMAKE_SYSTEM_PROCESSOR}")
    elseif("${CMAKE_SYSTEM_PROCESSOR}" STREQUAL "arm64")
        set(PROJECT_ARCH "arm64")
        set(CEF_PLATFORM "linuxarm64")
        set(CEF_ARCH_DETECTION "${CMAKE_SYSTEM_PROCESSOR}")
    elseif("${CMAKE_SYSTEM_PROCESSOR}" STREQUAL "aarch64")
        set(PROJECT_ARCH "arm64")
        set(CEF_PLATFORM "linuxarm64")
        set(CEF_ARCH_DETECTION "${CMAKE_SYSTEM_PROCESSOR}")
    elseif(CMAKE_SIZEOF_VOID_P MATCHES 8)
        set(CEF_PLATFORM "linux64")
        set(CEF_ARCH_DETECTION "Based on void size ${CMAKE_SIZEOF_VOID_P} (${CMAKE_SYSTEM_PROCESSOR})")
    else()
        message(FATAL_ERROR "Linux x86 32-bit builds are discontinued.")
    endif()
elseif("${CMAKE_SYSTEM_NAME}" STREQUAL "Windows")
    if("${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" STREQUAL "ARM64")
        set(CEF_PLATFORM "windowsarm64")
        set(CEF_ARCH_DETECTION "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
    elseif(CMAKE_SIZEOF_VOID_P MATCHES 8)
        set(CEF_PLATFORM "windows64")
        set(CEF_ARCH_DETECTION "Based on void size ${CMAKE_SIZEOF_VOID_P}")
    else()
        set(CEF_PLATFORM "windows32")
        set(CEF_ARCH_DETECTION "Default for Windows")
    endif()
endif()

if(CEF_DISTRIBUTION_TYPE AND NOT CEF_DISTRIBUTION_TYPE STREQUAL "standard")
    set(CEF_PLATFORM "${CEF_PLATFORM}_${CEF_DISTRIBUTION_TYPE}")
endif()
message(STATUS "Using CEF for ${CMAKE_SYSTEM_NAME} - ${CEF_PLATFORM} (${CEF_ARCH_DETECTION})")
include(DownloadCEF)
DownloadCEF("${CEF_PLATFORM}" "${CEF_VERSION}" "${CMAKE_CURRENT_BINARY_DIR}/cef")

list(APPEND CMAKE_MODULE_PATH "${CEF_ROOT}/cmake")

find_package(CEF REQUIRED)

list(REMOVE_ITEM CEF_CXX_COMPILER_FLAGS -fno-exceptions)
list(REMOVE_ITEM CEF_CXX_COMPILER_FLAGS -fno-rtti)
list(REMOVE_ITEM CEF_CXX_COMPILER_FLAGS -std=c++17)
# function-local statics (the shaders' regexes, memos, singletons) are first used from worker threads
list(REMOVE_ITEM CEF_CXX_COMPILER_FLAGS -fno-threadsafe-statics)
list(REMOVE_ITEM CEF_COMPILER_FLAGS -fvisibility=hidden)
list(REMOVE_ITEM CEF_COMPILER_FLAGS -fvisibility-inlines-hidden)
# CEF's release flags set _FORTIFY_SOURCE=2 with a -U in front; CMake drops that repeated -U when our own target options
# carry one, which leaves two -D with different values and -Werror turns the redefinition into an error
list(REMOVE_ITEM CEF_COMPILER_FLAGS_RELEASE -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2)
list(APPEND CEF_CXX_COMPILER_FLAGS -std=c++20)
list(APPEND CEF_EXE_LINKER_FLAGS -rdynamic)
# remove the vulkan library from the files to copy so it doesn't fail after removing it
list(REMOVE_ITEM CEF_BINARY_FILES libvulkan.so.1)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/output)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/lib)
set(TARGET_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/output)

# build dirs as RPATH during development, \$ORIGIN once installed (escaped for CMake); must come before any add_executable()
set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
set(CMAKE_INSTALL_RPATH "\$ORIGIN;\$ORIGIN/lib;\$ORIGIN/lib64")
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH FALSE)

add_subdirectory(${CEF_LIBCEF_DLL_WRAPPER_PATH} libcef_dll_wrapper)
add_subdirectory(src/External/glslang-WallpaperEngine glslang)
# SPIRV-Cross and kissfft want CMake < 3.13, the options set above only stick with CMP0077 NEW
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
# EXCLUDE_FROM_ALL keeps their install rules (headers, cmake and pkg-config files, SPIRV-Cross' libraries and CLI) out of
# the prefix, the targets we link still get built
add_subdirectory(src/External/SPIRV-Cross-WallpaperEngine spirv-cross EXCLUDE_FROM_ALL)
add_subdirectory(src/External/kissfft kissfft EXCLUDE_FROM_ALL)
unset(CMAKE_POLICY_DEFAULT_CMP0077)
# only msdfgen's core is needed, its own CMake project pulls in vcpkg/skia/tinyxml
file(GLOB MSDFGEN_CORE_SOURCES src/External/msdfgen/core/*.cpp)
add_library(msdfgen-core STATIC ${MSDFGEN_CORE_SOURCES})
target_include_directories(msdfgen-core PUBLIC src/External/msdfgen)
# an empty export macro makes base.h skip the msdfgen-config.h its CMake project would generate
target_compile_definitions(msdfgen-core PUBLIC "MSDFGEN_PUBLIC=")
# IJG libjpeg 10, the one Wallpaper Engine 2.9's FreeImage carries: it decodes JPEGs with its chroma upsampling (in the
# scaled IDCT) that neither libjpeg-turbo nor stb have, and the texture compiler's JPEG levels are saved with its
# encoder (frequency ordered Huffman tables since 9d). Its jpeg_* names stay hidden: the system libjpeg that mpv or
# ffmpeg load into the same process has the same names with another ABI
file(GLOB LWE_JPEG_SOURCES src/External/libjpeg/*.c)
add_library(lwe-jpeg STATIC ${LWE_JPEG_SOURCES})
set_target_properties(lwe-jpeg PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
target_include_directories(lwe-jpeg PUBLIC src/External/libjpeg)
target_compile_options(lwe-jpeg PRIVATE -w)

# zlib 1.2.11 (the deflate half), the zlib FreeImage 3.18 writes PNG with: the texture compiler's PNG levels come out
# byte for byte like the original's only with it (the system's zlib-ng packs differently); Z_PREFIX keeps its names
# apart from the system zlib the rest links
file(GLOB LWE_ZLIB1211_SOURCES src/External/zlib1211/*.c)
add_library(lwe-zlib1211 STATIC ${LWE_ZLIB1211_SOURCES})
set_target_properties(lwe-zlib1211 PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
target_compile_definitions(lwe-zlib1211 PRIVATE Z_PREFIX)
target_include_directories(lwe-zlib1211 INTERFACE src/External)
target_compile_options(lwe-zlib1211 PRIVATE -w)
add_subdirectory(src/External/argparse argparse)
if(BUILD_TESTING)
    add_subdirectory(src/External/Catch2)
endif()
pkg_check_modules(WAYLAND_SUPPORT wayland-cursor wayland-protocols egl wayland-egl)
# WebDmabufImport.cpp is part of every build and calls EGL, so it is linked whether or not Wayland is there (the Wayland
# libraries below bring it along, an X11 only configure had no EGL on its link line and the tests failed to link)
# the system's libEGL.so.1 by its file name: a plain EGL search also finds the libEGL.so of CEF or Electron (soname
# libEGL.so, no device enumeration), which then gets loaded from the install folder and answers every EGL call
unset(LWE_EGL_LIBRARY CACHE)
find_library(LWE_EGL_LIBRARY NAMES libEGL.so.1 EGL)
if(NOT LWE_EGL_LIBRARY)
    message(FATAL_ERROR "libEGL not found (libegl-dev / mesa-libEGL-devel / libglvnd-devel)")
endif()
option(DISABLE_KDE_FEATURES "Build without the KDE Plasma integration (plasma-shell surfaces, KWin fullscreen detection and cursor tracking)" OFF)

if(WAYLAND_SUPPORT_FOUND)
    find_program(WaylandScanner NAMES wayland-scanner)
    message(STATUS "Found WaylandScanner at ${WaylandScanner}")
    execute_process(
        COMMAND pkg-config --variable=pkgdatadir wayland-protocols
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE WAYLAND_PROTOCOLS_DIR
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    message(STATUS "Found wayland-protocols at ${WAYLAND_PROTOCOLS_DIR}")
    set(WAYLAND_OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/wayland)

    file(MAKE_DIRECTORY ${WAYLAND_OUTPUT_DIR})

    message(STATUS "Building protocols...")
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/wlr-foreign-toplevel-management-unstable-v1-protocol.h
        COMMAND ${WaylandScanner} client-header ${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-foreign-toplevel-management-unstable-v1.xml ${WAYLAND_OUTPUT_DIR}/wlr-foreign-toplevel-management-unstable-v1-protocol.h)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/wlr-foreign-toplevel-management-unstable-v1-protocol.c
        COMMAND ${WaylandScanner} private-code ${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-foreign-toplevel-management-unstable-v1.xml ${WAYLAND_OUTPUT_DIR}/wlr-foreign-toplevel-management-unstable-v1-protocol.c)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/wlr-layer-shell-unstable-v1-protocol.h
        COMMAND ${WaylandScanner} client-header ${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml ${WAYLAND_OUTPUT_DIR}/wlr-layer-shell-unstable-v1-protocol.h)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/wlr-layer-shell-unstable-v1-protocol.c
        COMMAND ${WaylandScanner} private-code ${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml ${WAYLAND_OUTPUT_DIR}/wlr-layer-shell-unstable-v1-protocol.c)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/color-management-v1-protocol.h
        COMMAND ${WaylandScanner} client-header ${CMAKE_CURRENT_SOURCE_DIR}/protocols/color-management-v1.xml ${WAYLAND_OUTPUT_DIR}/color-management-v1-protocol.h)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/color-management-v1-protocol.c
        COMMAND ${WaylandScanner} private-code ${CMAKE_CURRENT_SOURCE_DIR}/protocols/color-management-v1.xml ${WAYLAND_OUTPUT_DIR}/color-management-v1-protocol.c)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/fractional-scale-v1-protocol.h
        COMMAND ${WaylandScanner} client-header ${CMAKE_CURRENT_SOURCE_DIR}/protocols/fractional-scale-v1.xml ${WAYLAND_OUTPUT_DIR}/fractional-scale-v1-protocol.h)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/fractional-scale-v1-protocol.c
        COMMAND ${WaylandScanner} private-code ${CMAKE_CURRENT_SOURCE_DIR}/protocols/fractional-scale-v1.xml ${WAYLAND_OUTPUT_DIR}/fractional-scale-v1-protocol.c)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/ext-idle-notify-v1-protocol.h
        COMMAND ${WaylandScanner} client-header ${CMAKE_CURRENT_SOURCE_DIR}/protocols/ext-idle-notify-v1.xml ${WAYLAND_OUTPUT_DIR}/ext-idle-notify-v1-protocol.h)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/ext-idle-notify-v1-protocol.c
        COMMAND ${WaylandScanner} private-code ${CMAKE_CURRENT_SOURCE_DIR}/protocols/ext-idle-notify-v1.xml ${WAYLAND_OUTPUT_DIR}/ext-idle-notify-v1-protocol.c)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/viewporter-protocol.h
        COMMAND ${WaylandScanner} client-header ${WAYLAND_PROTOCOLS_DIR}/stable/viewporter/viewporter.xml ${WAYLAND_OUTPUT_DIR}/viewporter-protocol.h)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/viewporter-protocol.c
        COMMAND ${WaylandScanner} private-code ${WAYLAND_PROTOCOLS_DIR}/stable/viewporter/viewporter.xml ${WAYLAND_OUTPUT_DIR}/viewporter-protocol.c)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/xdg-shell-protocol.h
        COMMAND ${WaylandScanner} client-header ${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml ${WAYLAND_OUTPUT_DIR}/xdg-shell-protocol.h)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/xdg-shell-protocol.c
        COMMAND ${WaylandScanner} private-code ${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml ${WAYLAND_OUTPUT_DIR}/xdg-shell-protocol.c)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/xdg-output-unstable-v1-protocol.h
        COMMAND ${WaylandScanner} client-header ${WAYLAND_PROTOCOLS_DIR}/unstable/xdg-output/xdg-output-unstable-v1.xml ${WAYLAND_OUTPUT_DIR}/xdg-output-unstable-v1-protocol.h)
    add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/xdg-output-unstable-v1-protocol.c
        COMMAND ${WaylandScanner} private-code ${WAYLAND_PROTOCOLS_DIR}/unstable/xdg-output/xdg-output-unstable-v1.xml ${WAYLAND_OUTPUT_DIR}/xdg-output-unstable-v1-protocol.c)

    # COSMIC's window state: cosmic-comp has no wlr foreign toplevel, it speaks ext-foreign-toplevel-list plus its own
    # toplevel info extension (which refers to the workspace interfaces)
    set(COSMIC_PROTOCOL_SOURCES)
    foreach(proto cosmic-toplevel-info-unstable-v1 cosmic-workspace-unstable-v1 ext-foreign-toplevel-list-v1 ext-workspace-v1
            ext-image-capture-source-v1 ext-image-copy-capture-v1)
        add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/${proto}-protocol.h
            COMMAND ${WaylandScanner} client-header ${CMAKE_CURRENT_SOURCE_DIR}/protocols/${proto}.xml ${WAYLAND_OUTPUT_DIR}/${proto}-protocol.h)
        add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/${proto}-protocol.c
            COMMAND ${WaylandScanner} private-code ${CMAKE_CURRENT_SOURCE_DIR}/protocols/${proto}.xml ${WAYLAND_OUTPUT_DIR}/${proto}-protocol.c)
        list(APPEND COSMIC_PROTOCOL_SOURCES ${WAYLAND_OUTPUT_DIR}/${proto}-protocol.c ${WAYLAND_OUTPUT_DIR}/${proto}-protocol.h)
    endforeach()

    include_directories(${WAYLAND_SUPPORT_INCLUDE_DIRS})
    include_directories(${WAYLAND_OUTPUT_DIR})
    set(WAYLAND_LIBRARIES
        pthread
        wayland-cursor
        wayland-client
        wayland-egl)
    set(WAYLAND_SOURCES
        src/WallpaperEngine/Render/Drivers/HeadlessOpenGLDriver.h
        src/WallpaperEngine/Render/Drivers/HeadlessCursor.h
        src/WallpaperEngine/Render/Drivers/HeadlessOpenGLDriver.cpp
        src/WallpaperEngine/Render/Drivers/WaylandOpenGLDriver.h
        src/WallpaperEngine/Render/Drivers/WaylandOpenGLDriver.cpp
        src/WallpaperEngine/Desktop/HostWayland.h
        src/WallpaperEngine/Desktop/HostWayland.cpp
        src/WallpaperEngine/Render/Drivers/Detectors/WaylandFullScreenDetector.cpp
        src/WallpaperEngine/Render/Drivers/Detectors/WaylandFullScreenDetector.h
        src/WallpaperEngine/Render/Drivers/Detectors/GnomeFullScreenDetector.cpp
        src/WallpaperEngine/Render/Drivers/Detectors/GnomeFullScreenDetector.h
        src/WallpaperEngine/Render/Drivers/Output/WaylandOutput.cpp
        src/WallpaperEngine/Render/Drivers/Output/WaylandOutput.h
        src/WallpaperEngine/Render/Drivers/Output/WaylandOutputViewport.cpp
        src/WallpaperEngine/Render/Drivers/Output/WaylandOutputViewport.h
        src/WallpaperEngine/Input/Drivers/WaylandMouseInput.cpp
        src/WallpaperEngine/Input/Drivers/WaylandMouseInput.h
        ${WAYLAND_OUTPUT_DIR}/xdg-shell-protocol.c
        ${WAYLAND_OUTPUT_DIR}/xdg-shell-protocol.h
        ${WAYLAND_OUTPUT_DIR}/wlr-foreign-toplevel-management-unstable-v1-protocol.c
        ${WAYLAND_OUTPUT_DIR}/wlr-foreign-toplevel-management-unstable-v1-protocol.h
        ${WAYLAND_OUTPUT_DIR}/wlr-layer-shell-unstable-v1-protocol.c
        ${WAYLAND_OUTPUT_DIR}/wlr-layer-shell-unstable-v1-protocol.h
        ${WAYLAND_OUTPUT_DIR}/xdg-output-unstable-v1-protocol.c
        ${WAYLAND_OUTPUT_DIR}/xdg-output-unstable-v1-protocol.h
        ${WAYLAND_OUTPUT_DIR}/color-management-v1-protocol.c
        ${WAYLAND_OUTPUT_DIR}/color-management-v1-protocol.h
        ${WAYLAND_OUTPUT_DIR}/fractional-scale-v1-protocol.c
        ${WAYLAND_OUTPUT_DIR}/fractional-scale-v1-protocol.h
        ${WAYLAND_OUTPUT_DIR}/viewporter-protocol.c
        ${WAYLAND_OUTPUT_DIR}/viewporter-protocol.h
        ${COSMIC_PROTOCOL_SOURCES}
        ${WAYLAND_OUTPUT_DIR}/ext-idle-notify-v1-protocol.c
        ${WAYLAND_OUTPUT_DIR}/ext-idle-notify-v1-protocol.h)

    if(NOT DISABLE_KDE_FEATURES)
        pkg_check_modules(DBUS dbus-1)
        if(NOT DBUS_FOUND)
            message(FATAL_ERROR "The KDE integration needs the dbus-1 development files (libdbus-1-dev, dbus-devel or dbus depending on the distro). Install them or configure with -DDISABLE_KDE_FEATURES=ON")
        endif()
        set(KDE_FEATURES_ENABLED TRUE)
        message(STATUS "KDE integration enabled")
        include_directories(${DBUS_INCLUDE_DIRS})
        list(APPEND WAYLAND_LIBRARIES ${DBUS_LIBRARIES})
        add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/plasma-shell-protocol.h
            COMMAND ${WaylandScanner} client-header ${CMAKE_CURRENT_SOURCE_DIR}/protocols/plasma-shell.xml ${WAYLAND_OUTPUT_DIR}/plasma-shell-protocol.h)
        add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/plasma-shell-protocol.c
            COMMAND ${WaylandScanner} private-code ${CMAKE_CURRENT_SOURCE_DIR}/protocols/plasma-shell.xml ${WAYLAND_OUTPUT_DIR}/plasma-shell-protocol.c)
        add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/kwin-dpms-protocol.h
            COMMAND ${WaylandScanner} client-header ${CMAKE_CURRENT_SOURCE_DIR}/protocols/kwin-dpms.xml ${WAYLAND_OUTPUT_DIR}/kwin-dpms-protocol.h)
        add_custom_command(OUTPUT ${WAYLAND_OUTPUT_DIR}/kwin-dpms-protocol.c
            COMMAND ${WaylandScanner} private-code ${CMAKE_CURRENT_SOURCE_DIR}/protocols/kwin-dpms.xml ${WAYLAND_OUTPUT_DIR}/kwin-dpms-protocol.c)
        list(APPEND WAYLAND_SOURCES
            ${WAYLAND_OUTPUT_DIR}/kwin-dpms-protocol.c
            ${WAYLAND_OUTPUT_DIR}/kwin-dpms-protocol.h
            src/WallpaperEngine/Render/Drivers/Detectors/KDEWaylandFullScreenDetector.cpp
            src/WallpaperEngine/Render/Drivers/Detectors/KDEWaylandFullScreenDetector.h
            src/WallpaperEngine/Input/Drivers/KDECursorInput.cpp
            src/WallpaperEngine/Input/Drivers/KDECursorInput.h
            src/WallpaperEngine/Desktop/KDESession.cpp
            src/WallpaperEngine/Desktop/KDESession.h
            ${WAYLAND_OUTPUT_DIR}/plasma-shell-protocol.c
            ${WAYLAND_OUTPUT_DIR}/plasma-shell-protocol.h)
    endif()
endif()

if(X11_FOUND)
    if(NOT X11_Xrandr_FOUND)
        message(WARNING "X11 support disabled. Xrandr package is missing")
        set(X11_SUPPORT_FOUND FALSE)
    elseif(NOT X11_xf86vmode_FOUND)
        message(WARNING "X11 support disabled. Xxf86vm package is missing")
        set(X11_SUPPORT_FOUND FALSE)
    else()
        message("X11 support enabled")
        set(X11_SUPPORT_FOUND TRUE)
    endif()
endif()

if(X11_SUPPORT_FOUND)
    include_directories(${X11_INCLUDE_DIR} ${XRANDR_INCLUDE_DIR})

    set(X11_LIBRARIES
        ${X11_LIBRARIES}
        ${X11_Xrandr_LIB}
        ${X11_Xext_LIB})
    if(X11_Xcomposite_FOUND AND X11_Xdamage_FOUND)
        set(X11_ICONS_SOURCES
            src/WallpaperEngine/Render/Drivers/Output/X11DesktopIcons.cpp
            src/WallpaperEngine/Render/Drivers/Output/X11DesktopIcons.h)
        set(X11_LIBRARIES ${X11_LIBRARIES} ${X11_Xcomposite_LIB} ${X11_Xdamage_LIB})
        add_compile_definitions(HAVE_X11_DESKTOP_ICONS)
    else()
        message(WARNING "Xcomposite or Xdamage is missing, desktop icons stay under the wallpaper on XFCE")
    endif()
    set(X11_SOURCES
        ${X11_ICONS_SOURCES}
        src/WallpaperEngine/Render/Drivers/Output/X11Output.cpp
        src/WallpaperEngine/Render/Drivers/Output/X11Output.h
        src/WallpaperEngine/Render/Drivers/Detectors/X11FullScreenDetector.cpp
        src/WallpaperEngine/Render/Drivers/Detectors/X11FullScreenDetector.h)
    SET(X11_INCLUDES
        ${X11_INCLUDE_DIR}
        ${XRANDR_INCLUDE_DIR})
    set(CMAKE_REQUIRED_LIBRARIES ${X11_LIBRARIES})
endif()

if(DEMOMODE)
    set(DEMOMODE_SOURCES
        src/recording.cpp
        src/recording.h)
    message(WARNING "Enabling demo mode will automatically record 5 seconds and stop the software. This is used internally to produce the video seen on the website as a sort of status report")
endif()
if(NOT WAYLAND_SUPPORT_FOUND AND NOT X11_SUPPORT_FOUND)
    message(WARNING "No window server detected at build time. You will only be able to preview backgrounds")
endif()

add_library(ceflib SHARED IMPORTED)
set_target_properties(ceflib
        PROPERTIES IMPORTED_LOCATION ${TARGET_OUTPUT_DIRECTORY}/libcef.so)

ADD_LOGICAL_TARGET(libcef_lib "${CEF_LIB_DEBUG}" "${CEF_LIB_RELEASE}")
PRINT_CEF_CONFIG()

set(WPENGINE_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(WPENGINE_BUILTINS_JS "${CMAKE_CURRENT_SOURCE_DIR}/src/WallpaperEngine/Scripting/resources/builtins.js")
file(READ "${WPENGINE_BUILTINS_JS}" WPENGINE_SCRIPT_BUILTINS)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/WallpaperEngine/Scripting/resources/Builtins.generated.h.in"
    "${WPENGINE_GENERATED_DIR}/WallpaperEngine/Scripting/Builtins.generated.h"
    @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${WPENGINE_BUILTINS_JS}")

set(WPENGINE_DEFAULT_HRTF "${CMAKE_CURRENT_SOURCE_DIR}/src/WallpaperEngine/Audio/resources/default_hrtf.mhr")
file(READ "${WPENGINE_DEFAULT_HRTF}" WPENGINE_DEFAULT_HRTF_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," WPENGINE_DEFAULT_HRTF_BYTES "${WPENGINE_DEFAULT_HRTF_HEX}")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/WallpaperEngine/Audio/resources/DefaultHrtf.generated.h.in"
    "${WPENGINE_GENERATED_DIR}/WallpaperEngine/Audio/DefaultHrtf.generated.h"
    @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${WPENGINE_DEFAULT_HRTF}")

include_directories(
    ${WPENGINE_GENERATED_DIR}
    src
    src/External/glslang-WallpaperEngine
    src/External/SPIRV-Cross-WallpaperEngine
    src/External/MimeTypes
    src/External/nanosvg
    src/External/json/include
    src/External/stb
    src/External/kissfft
    ${MPV_INCLUDE_DIR}
    ${GLEW_INCLUDE_DIR}
    ${LZ4_INCLUDE_DIR}
    ${SDL2_INCLUDE_DIRS}
    ${FFMPEG_INCLUDE_DIR}
    ${PULSEAUDIO_INCLUDE_DIR}
    ${CEF_INCLUDE_PATH}
    ${CMAKE_SOURCE_DIR}
    ${X11_INCLUDES}
    ${DBUS_INCLUDE_DIRS})

set(COMMON_SOURCES
    src/External/MimeTypes/MimeTypes.cpp
    src/External/MimeTypes/MimeTypes.h

    src/Steam/FileSystem/FileSystem.cpp
    src/Steam/FileSystem/FileSystem.h

    src/WallpaperEngine/Logging/Log.cpp
    src/WallpaperEngine/Logging/Log.h

    src/WallpaperEngine/Debugging/CallStack.cpp
    src/WallpaperEngine/Debugging/CallStack.h

    src/WallpaperEngine/Application/ApplicationArguments.cpp
    src/WallpaperEngine/Application/ApplicationContext.cpp
    src/WallpaperEngine/Application/ApplicationContext.h
    src/WallpaperEngine/Application/WallpaperApplication.cpp
    src/WallpaperEngine/Application/WallpaperApplicationHotswap.cpp
    src/WallpaperEngine/Application/WallpaperApplicationWebHost.cpp
    src/WallpaperEngine/Application/WallpaperApplicationScreenshot.cpp
    src/WallpaperEngine/Application/WallpaperApplication.h
    src/WallpaperEngine/Application/HotswapRequest.cpp
    src/WallpaperEngine/Application/HotswapRequest.h
    src/WallpaperEngine/Application/DayNight.cpp
    src/WallpaperEngine/Application/DayNight.h
    src/WallpaperEngine/Application/PlaylistSchedule.cpp
    src/WallpaperEngine/Application/PlaylistSchedule.h

    src/WallpaperEngine/Assets/AssetLoadException.cpp
    src/WallpaperEngine/Assets/AssetLoadException.h
    src/WallpaperEngine/Assets/AssetLocator.cpp
    src/WallpaperEngine/Assets/AssetLocator.h

    src/WallpaperEngine/FileSystem/Container.h
    src/WallpaperEngine/FileSystem/StateDirectory.h
    src/WallpaperEngine/FileSystem/Container.cpp
    src/WallpaperEngine/FileSystem/Adapters/Types.h
    src/WallpaperEngine/FileSystem/Adapters/Directory.cpp
    src/WallpaperEngine/FileSystem/Adapters/Directory.h
    src/WallpaperEngine/FileSystem/Adapters/Package.cpp
    src/WallpaperEngine/FileSystem/Adapters/Package.h
    src/WallpaperEngine/FileSystem/Adapters/Virtual.cpp
    src/WallpaperEngine/FileSystem/Adapters/Virtual.h
    src/WallpaperEngine/FileSystem/Adapters/MediaCover.h
    src/WallpaperEngine/FileSystem/Adapters/MediaCover.cpp

    src/WallpaperEngine/Audio/Drivers/Recorders/PulseAudioPlaybackRecorder.cpp
    src/WallpaperEngine/Audio/Drivers/Recorders/PulseAudioPlaybackRecorder.h
    src/WallpaperEngine/Audio/Drivers/Recorders/PlaybackRecorder.cpp
    src/WallpaperEngine/Desktop/IconTheme.cpp
    src/WallpaperEngine/Desktop/IconTheme.h
    src/WallpaperEngine/Desktop/UserShortcut.cpp
    src/WallpaperEngine/Desktop/UserShortcut.h
    src/WallpaperEngine/Audio/SpectrumAnalyzer.cpp
    src/WallpaperEngine/Audio/SpectrumAnalyzer.h
    src/WallpaperEngine/Audio/SpectrumProcessor.cpp
    src/WallpaperEngine/Audio/SpectrumProcessor.h
    src/WallpaperEngine/Audio/Drivers/Recorders/PlaybackRecorder.h

    src/WallpaperEngine/Audio/Drivers/Detectors/PulseAudioPlayingDetector.cpp
    src/WallpaperEngine/Audio/Drivers/PulseProcessVolume.h
    src/WallpaperEngine/Audio/Drivers/PulseProcessVolume.cpp
    src/WallpaperEngine/Audio/Drivers/Detectors/PulseAudioPlayingDetector.h
    src/WallpaperEngine/Audio/Drivers/Detectors/AudioPlayingDetector.cpp
    src/WallpaperEngine/Audio/Drivers/Detectors/AudioPlayingDetector.h
    src/WallpaperEngine/Audio/Drivers/Detectors/HeadphonesDetector.cpp
    src/WallpaperEngine/Audio/Drivers/Detectors/HeadphonesDetector.h

    src/WallpaperEngine/Audio/Drivers/AudioDriver.cpp
    src/WallpaperEngine/Audio/Drivers/AudioDriver.h
    src/WallpaperEngine/Audio/Drivers/SDLAudioDriver.cpp
    src/WallpaperEngine/Audio/Drivers/SDLAudioDriver.h
    src/WallpaperEngine/Audio/AudioContext.cpp
    src/WallpaperEngine/Audio/AudioInput.h
    src/WallpaperEngine/Audio/AudioContext.h
    src/WallpaperEngine/Audio/AudioStream.cpp
    src/WallpaperEngine/Audio/AudioStream.h
    src/WallpaperEngine/Audio/Hrtf.cpp
    src/WallpaperEngine/Audio/Spatializer.cpp
    src/WallpaperEngine/Audio/Hrtf.h

    src/WallpaperEngine/Input/InputContext.cpp
    src/WallpaperEngine/Input/InputContext.h
    src/WallpaperEngine/Input/MouseInput.h
    src/WallpaperEngine/Input/ForwardedButton.h
    src/WallpaperEngine/Input/ForwardedButton.cpp
    src/WallpaperEngine/Input/Drivers/GLFWMouseInput.cpp
    src/WallpaperEngine/Input/Drivers/GLFWMouseInput.h

    src/WallpaperEngine/Media/CoverDownloader.h
    src/WallpaperEngine/Media/CoverDownloader.cpp
    src/WallpaperEngine/Media/CoverImage.h
    src/WallpaperEngine/Media/CoverImage.cpp
    src/WallpaperEngine/Media/MediaSource.h
    src/WallpaperEngine/Media/MediaSource.cpp
    src/WallpaperEngine/Media/DBusMediaSource.h
    src/WallpaperEngine/Media/DBusMediaSource.cpp
    src/WallpaperEngine/Desktop/GnomeShell.h
    src/WallpaperEngine/Desktop/GnomeShell.cpp
    src/WallpaperEngine/Desktop/PantheonShell.h
    src/WallpaperEngine/Desktop/PantheonShell.cpp
    src/WallpaperEngine/Desktop/WindowState.h
    src/WallpaperEngine/Desktop/WindowState.cpp
    src/WallpaperEngine/Desktop/KWinScript.h
    src/WallpaperEngine/Desktop/KWinScript.cpp
    src/WallpaperEngine/Desktop/SessionBus.h
    src/WallpaperEngine/Desktop/SessionBus.cpp
    src/WallpaperEngine/Desktop/SessionMonitor.h
    src/WallpaperEngine/Desktop/SessionMonitor.cpp
    src/WallpaperEngine/Desktop/PowerMonitor.h
    src/WallpaperEngine/Desktop/PowerMonitor.cpp
    src/WallpaperEngine/Desktop/HyprlandIPC.h
    src/WallpaperEngine/Desktop/HyprlandIPC.cpp
    src/WallpaperEngine/Media/ThumbnailPalette.h
    src/WallpaperEngine/Media/ThumbnailPalette.cpp

    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariable.h
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariable.cpp
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariableFloat.h
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariableFloat.cpp
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariableInteger.h
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariableInteger.cpp
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariableVector2.h
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariableVector2.cpp
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariableVector3.h
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariableVector3.cpp
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariableVector4.h
    src/WallpaperEngine/Render/Shaders/Variables/ShaderVariableVector4.cpp

    src/WallpaperEngine/Render/Shaders/Shader.h
    src/WallpaperEngine/Render/Shaders/Shader.cpp
    src/WallpaperEngine/Render/Shaders/ShaderUnit.cpp
    src/WallpaperEngine/Render/Shaders/ShaderUnit.h
    src/WallpaperEngine/Render/Shaders/ClusteredLighting.cpp
    src/WallpaperEngine/Render/Shaders/ClusteredLighting.h
    src/WallpaperEngine/Render/Shaders/ShaderDump.h
    src/WallpaperEngine/Render/Shaders/ConditionalDirectives.cpp
    src/WallpaperEngine/Render/Shaders/ConditionalDirectives.h
    src/WallpaperEngine/Render/Shaders/GLSLContext.cpp
    src/WallpaperEngine/Render/Shaders/GLSLContext.h
    src/WallpaperEngine/Render/Shaders/ShaderCache.cpp
    src/WallpaperEngine/Render/Shaders/ShaderCache.h

    src/WallpaperEngine/Render/Helpers/ContextAware.cpp
    src/WallpaperEngine/Render/Helpers/ContextAware.h

    src/WallpaperEngine/Render/Drivers/VideoFactories.cpp
    src/WallpaperEngine/Render/Drivers/VideoFactories.h

    src/WallpaperEngine/Render/Drivers/Detectors/FullScreenDetector.cpp
    src/WallpaperEngine/Render/Drivers/Detectors/FullScreenDetector.h

    src/WallpaperEngine/Render/Drivers/Output/Output.cpp
    src/WallpaperEngine/Render/Drivers/Output/Output.h
    src/WallpaperEngine/Render/Drivers/Output/GLFWWindowOutput.cpp
    src/WallpaperEngine/Render/Drivers/Output/GLFWWindowOutput.h
    src/WallpaperEngine/Render/Drivers/Output/X11BackgroundWindow.cpp
    src/WallpaperEngine/Render/Drivers/Output/X11BackgroundWindow.h
    src/WallpaperEngine/Render/Drivers/Output/GLFWOutputViewport.cpp
    src/WallpaperEngine/Render/Drivers/Output/GLFWOutputViewport.h
    src/WallpaperEngine/Render/Drivers/Output/OutputViewport.cpp
    src/WallpaperEngine/Render/Drivers/Output/OutputViewport.h
    src/WallpaperEngine/Render/Drivers/GLFWOpenGLDriver.h
    src/WallpaperEngine/Render/Drivers/GLFWOpenGLDriver.cpp
    src/WallpaperEngine/Render/Drivers/VideoDriver.h
    src/WallpaperEngine/Render/Drivers/VideoDriver.cpp
    src/WallpaperEngine/Render/RenderContext.h
    src/WallpaperEngine/Render/RenderContext.cpp
    src/WallpaperEngine/Render/RenderContextWeTransition.cpp
    src/WallpaperEngine/Render/FrameClock.h
    src/WallpaperEngine/Render/GlStateScope.h
    src/WallpaperEngine/Render/RenderTarget.h
    src/WallpaperEngine/Render/WeTransitions.h
    src/WallpaperEngine/Render/WeTransitions.cpp
    src/WallpaperEngine/Render/WeTransitionShaders.cpp
    src/WallpaperEngine/Render/SplitLayout.h
    src/WallpaperEngine/Render/SplitLayout.cpp
    src/WallpaperEngine/Render/TextureCache.h
    src/WallpaperEngine/Render/TextureCache.cpp
    src/WallpaperEngine/Render/TexturePatches.cpp
    src/WallpaperEngine/Render/ImageDecoder.h
    src/WallpaperEngine/Render/ImageDecoder.cpp
    src/WallpaperEngine/Render/JpegDecoder.h
    src/WallpaperEngine/Render/JpegDecoder.c
    src/WallpaperEngine/Render/GifAnimation.h
    src/WallpaperEngine/Render/GifAnimation.cpp
    src/WallpaperEngine/Render/FBOProvider.cpp
    src/WallpaperEngine/Render/FBOProvider.h

    src/WallpaperEngine/Render/Helpers/ContextAware.cpp
    src/WallpaperEngine/Render/Helpers/ContextAware.h

    src/WallpaperEngine/Render/CWallpaper.h
    src/WallpaperEngine/Render/CWallpaper.cpp
    src/WallpaperEngine/Render/WallpaperState.h
    src/WallpaperEngine/Render/WallpaperState.cpp
    src/WallpaperEngine/Render/Wallpapers/CScene.h
    src/WallpaperEngine/Render/Wallpapers/CScene.cpp
    src/WallpaperEngine/Render/Wallpapers/CSceneLoad.cpp
    src/WallpaperEngine/Render/Wallpapers/CSceneLighting.cpp
    src/WallpaperEngine/Render/Wallpapers/CSceneScriptApi.cpp
    src/WallpaperEngine/Render/Wallpapers/CStillImage.h
    src/WallpaperEngine/Render/Wallpapers/CStillImage.cpp
    src/WallpaperEngine/Render/Wallpapers/StillImageFrame.h
    src/WallpaperEngine/Render/Wallpapers/StillImageFrame.cpp
    src/WallpaperEngine/Render/Wallpapers/CVideo.h
    src/WallpaperEngine/Render/Wallpapers/CVideo.cpp
    src/WallpaperEngine/Render/Wallpapers/CWeb.h
    src/WallpaperEngine/Render/Wallpapers/CWeb.cpp
    src/WallpaperEngine/Render/Wallpapers/CSplat.h
    src/WallpaperEngine/Render/Wallpapers/CSplat.cpp

    src/WallpaperEngine/Splat/SogLoader.h
    src/WallpaperEngine/Splat/SogLoader.cpp
    src/WallpaperEngine/Editor/StyledJsonWriter.h
    src/WallpaperEngine/Editor/StyledJsonWriter.cpp
    src/WallpaperEngine/Editor/SceneDocument.h
    src/WallpaperEngine/Editor/SceneDocument.cpp
    src/WallpaperEngine/Editor/UnusedAssets.h
    src/WallpaperEngine/Editor/UnusedAssets.cpp
    src/WallpaperEngine/Editor/UserProperty.h
    src/WallpaperEngine/Editor/UserProperty.cpp
    src/WallpaperEngine/Editor/TextureCompiler.h
    src/WallpaperEngine/Editor/TextureCompiler.cpp
    src/WallpaperEngine/Editor/FreeImageJpeg.cpp
    src/WallpaperEngine/Editor/FreeImagePng.cpp
    src/WallpaperEngine/Editor/PackageWriter.h
    src/WallpaperEngine/Editor/PackageWriter.cpp
    src/WallpaperEngine/Editor/PuppetCompiler.h
    src/WallpaperEngine/Editor/PuppetCompiler.cpp
    src/WallpaperEngine/Editor/PuppetFile.h
    src/WallpaperEngine/Editor/PuppetSplice.h
    src/WallpaperEngine/Editor/PuppetFile.cpp
    src/WallpaperEngine/Editor/PuppetSplice.cpp
    src/WallpaperEngine/Editor/AppearanceEdit.h
    src/WallpaperEngine/Editor/AppearanceEdit.cpp
    src/WallpaperEngine/Editor/PuppetAppearances.h
    src/WallpaperEngine/Editor/PuppetAppearances.cpp
    src/WallpaperEngine/Editor/PuppetAttachments.cpp
    src/WallpaperEngine/Editor/AutoMesh.h
    src/WallpaperEngine/Editor/AutoMesh.cpp
    src/WallpaperEngine/Editor/AutoWeights.h
    src/WallpaperEngine/Editor/AutoWeights.cpp
    src/WallpaperEngine/Editor/PuppetDepth.h
    src/WallpaperEngine/Editor/PuppetDepth.cpp
    src/WallpaperEngine/Editor/PuppetMesh.h
    src/WallpaperEngine/Editor/PuppetMesh.cpp
    src/WallpaperEngine/Editor/PuppetMotion.h
    src/WallpaperEngine/Editor/PuppetMotion.cpp
    src/WallpaperEngine/Editor/PuppetView.h
    src/WallpaperEngine/Editor/PuppetView.cpp
    src/WallpaperEngine/Editor/ProjectBuilder.h
    src/WallpaperEngine/Editor/ProjectBuilder.cpp
    src/WallpaperEngine/Editor/ModelFeatures.h
    src/WallpaperEngine/Editor/ModelFeatures.cpp
    src/WallpaperEngine/Editor/EmbeddedTextures.h
    src/WallpaperEngine/Editor/EmbeddedTextures.cpp
    src/WallpaperEngine/Editor/ObjectTemplates.h
    src/WallpaperEngine/Editor/DropPlace.h
    src/WallpaperEngine/Editor/DropPlace.cpp
    src/WallpaperEngine/Editor/SceneView.h
    src/WallpaperEngine/Editor/SceneView.cpp
    src/WallpaperEngine/Editor/ObjectTemplates.cpp
    src/WallpaperEngine/Editor/PropertyTranslations.h
    src/WallpaperEngine/Editor/PropertyTranslations.cpp
    src/WallpaperEngine/Editor/CustomEffect.h
    src/WallpaperEngine/Editor/CustomEffect.cpp
    src/WallpaperEngine/Editor/PropertyBinding.h
    src/WallpaperEngine/Editor/PropertyBinding.cpp
    src/WallpaperEngine/Editor/SceneMotion.h
    src/WallpaperEngine/Editor/SceneMotion.cpp
    src/WallpaperEngine/Editor/ShaderSnippets.h
    src/WallpaperEngine/Editor/ShaderSnippets.cpp
    src/WallpaperEngine/Editor/ScriptSnippets.h
    src/WallpaperEngine/Editor/ScriptSnippets.cpp
    src/WallpaperEngine/Editor/ScriptNumber.h
    src/WallpaperEngine/Editor/AssetJson.h
    src/WallpaperEngine/Editor/AssetJson.cpp
    src/WallpaperEngine/Editor/PanelSchema.cpp
    src/WallpaperEngine/Editor/PathEdit.cpp
    src/WallpaperEngine/Editor/OnnxModel.h
    src/WallpaperEngine/Editor/OnnxModel.cpp
    src/WallpaperEngine/Editor/ImageOps.h
    src/WallpaperEngine/Editor/ImageOps.cpp
    src/WallpaperEngine/Editor/AiSeparation.h
    src/WallpaperEngine/Editor/AiSeparation.cpp
    src/WallpaperEngine/Editor/PictureMaps.h
    src/WallpaperEngine/Editor/PictureMaps.cpp
    src/WallpaperEngine/Editor/FogGround.h
    src/WallpaperEngine/Editor/FogGround.cpp
    src/WallpaperEngine/Editor/FogSurface.h
    src/WallpaperEngine/Editor/FogSurface.cpp
    src/WallpaperEngine/Editor/FogRelief.cpp
    src/WallpaperEngine/Editor/FogRemesh.cpp
    src/WallpaperEngine/Editor/FogDistances.cpp
    src/WallpaperEngine/Editor/GroundMesh.h
    src/WallpaperEngine/Editor/GroundMesh.cpp
    src/WallpaperEngine/Editor/SweepTriangulation.h
    src/WallpaperEngine/Editor/SweepTriangulation.cpp
    src/WallpaperEngine/Editor/PsdDocument.h
    src/WallpaperEngine/Editor/PsdDocument.cpp
    src/WallpaperEngine/Editor/PsdPuppet.h
    src/WallpaperEngine/Editor/PsdPuppet.cpp
    src/WallpaperEngine/Editor/QuickEffects.h
    src/WallpaperEngine/Editor/QuickEffects.cpp
    src/WallpaperEngine/Editor/TimelineEdit.h
    src/WallpaperEngine/Editor/TimelineEdit.cpp
    src/WallpaperEngine/Editor/EffectPackager.h
    src/WallpaperEngine/Editor/EffectPackager.cpp
    src/WallpaperEngine/Editor/MaterialSchema.h
    src/WallpaperEngine/Editor/MaterialSchema.cpp
    src/WallpaperEngine/Editor/TexturePreview.h
    src/WallpaperEngine/Editor/TexturePreview.cpp
    src/WallpaperEngine/Editor/VideoWallpaper.h
    src/WallpaperEngine/Editor/VideoWallpaper.cpp
    src/WallpaperEngine/Editor/WebWallpaper.h
    src/WallpaperEngine/Editor/WebWallpaper.cpp
    src/WallpaperEngine/Editor/PublishFolder.h
    src/WallpaperEngine/Editor/PublishFolder.cpp
    src/WallpaperEngine/Editor/VideoExport.h
    src/WallpaperEngine/Editor/VideoExport.cpp
    src/WallpaperEngine/Editor/PropertyCondition.h
    src/WallpaperEngine/Editor/PropertyCondition.cpp
    src/WallpaperEngine/Editor/Translator.h
    src/WallpaperEngine/Editor/Translator.cpp
    src/WallpaperEngine/Editor/ForegroundSeparation.h
    src/WallpaperEngine/Editor/ForegroundSeparation.cpp
    src/WallpaperEngine/Editor/CharacterSheet.h
    src/WallpaperEngine/Editor/CharacterSheet.cpp
    src/WallpaperEngine/Editor/ExrFile.h
    src/WallpaperEngine/Editor/ExrFile.cpp
    src/WallpaperEngine/Editor/SheetDepth.h
    src/WallpaperEngine/Editor/SheetDepth.cpp
    src/WallpaperEngine/Editor/SheetPuppet.h
    src/WallpaperEngine/Editor/SheetPuppet.cpp
    src/WallpaperEngine/Editor/TextureChannels.h
    src/WallpaperEngine/Editor/TextureChannels.cpp
    src/WallpaperEngine/Editor/ModelCompiler.h
    src/WallpaperEngine/Editor/ModelCompiler.cpp
    src/WallpaperEngine/Editor/FbxReader.h
    src/WallpaperEngine/Editor/FbxReader.cpp
    src/WallpaperEngine/Editor/FbxTree.h
    src/WallpaperEngine/Editor/FbxTree.cpp
    src/WallpaperEngine/Editor/FbxModel.h
    src/WallpaperEngine/Editor/FbxModel.cpp
    src/WallpaperEngine/Editor/FbxSceneImport.cpp
    src/WallpaperEngine/Editor/AssimpPost.cpp
    src/WallpaperEngine/Editor/ModelParts.h
    src/WallpaperEngine/Editor/PuppetMath.h
    src/WallpaperEngine/Editor/UcrtMath.h
    src/WallpaperEngine/Editor/SkeletalModel.h
    src/WallpaperEngine/Editor/SkeletalModel.cpp
    src/WallpaperEngine/Editor/AnimationGraphWriter.h
    src/WallpaperEngine/Editor/AnimationGraphWriter.cpp
    src/WallpaperEngine/Editor/BlendPlane.h
    src/WallpaperEngine/Editor/BlendPlane.cpp
    src/WallpaperEngine/Editor/GraphRoute.h
    src/WallpaperEngine/Editor/GraphRoute.cpp
    src/WallpaperEngine/Editor/SkeletalIkPreview.h
    src/WallpaperEngine/Editor/SkeletalIkPreview.cpp
    src/WallpaperEngine/Editor/IkSections.h
    src/WallpaperEngine/Editor/IkSections.cpp
    src/WallpaperEngine/Editor/AssimpMath.h
    src/WallpaperEngine/Editor/AssimpScene.h
    src/WallpaperEngine/Editor/DxtEncoder.h
    src/WallpaperEngine/Editor/DxtEncoder.cpp
    src/WallpaperEngine/Editor/Bc7Encoder.h
    src/WallpaperEngine/Editor/Bc7Encoder.cpp
    src/WallpaperEngine/Editor/ProjectStorage.h
    src/WallpaperEngine/Editor/ProjectStorage.cpp
    src/WallpaperEngine/Editor/AssetPack.h
    src/WallpaperEngine/Editor/AssetPack.cpp
    src/WallpaperEngine/Editor/WallpaperSource.h
    src/WallpaperEngine/Editor/WallpaperSource.cpp
    src/WallpaperEngine/Led/LedHub.h
    src/WallpaperEngine/Led/LedHub.cpp
    src/WallpaperEngine/Led/LedLayout.h
    src/WallpaperEngine/Led/LedLayout.cpp
    src/WallpaperEngine/Led/LedOutput.h
    src/WallpaperEngine/Led/LedOutput.cpp
    src/WallpaperEngine/Led/OpenRgbProtocol.h
    src/WallpaperEngine/Led/OpenRgbProtocol.cpp
    src/WallpaperEngine/Led/VideoFeed.h
    src/WallpaperEngine/Led/VideoFeed.cpp
    src/WallpaperEngine/Render/LedFrameGrabber.h
    src/WallpaperEngine/Render/LedFrameGrabber.cpp
    src/WallpaperEngine/Render/DepthRange.h
    src/WallpaperEngine/Render/DepthRange.cpp
    src/WallpaperEngine/Render/Camera.h
    src/WallpaperEngine/Render/Camera.cpp
    src/WallpaperEngine/Render/PathCurve.cpp
    src/WallpaperEngine/Render/PathCurve.h
    src/WallpaperEngine/Render/PathRibbon.cpp
    src/WallpaperEngine/Render/Objects/PathRibbonMesh.cpp
    src/WallpaperEngine/Render/PathRibbon.h
    src/WallpaperEngine/Render/PathText.cpp
    src/WallpaperEngine/Render/PathText.h
    src/WallpaperEngine/Render/CObject.h
    src/WallpaperEngine/Render/CObject.cpp
    src/WallpaperEngine/Render/CTexture.cpp
    src/WallpaperEngine/Render/CTexture.h
    src/WallpaperEngine/Render/TextureWrap.h
    src/WallpaperEngine/Render/AlbumTexture.h
    src/WallpaperEngine/Render/AlbumTexture.cpp
    src/WallpaperEngine/Render/MissingTexture.h
    src/WallpaperEngine/Render/MissingTexture.cpp
    src/WallpaperEngine/Render/TextureProvider.h

    src/WallpaperEngine/Render/Objects/CRenderable.cpp
    src/WallpaperEngine/Render/Objects/CRenderable.h
    src/WallpaperEngine/Render/Objects/CImage.h
    src/WallpaperEngine/Render/Objects/CImage.cpp
    src/WallpaperEngine/Render/Objects/CImagePuppet.cpp
    src/WallpaperEngine/Render/Objects/CImagePuppetShadow.cpp
    src/WallpaperEngine/Render/Objects/ParticleMeshCollision.cpp
    src/WallpaperEngine/Render/Objects/ParticleSphereCollision.cpp
    src/WallpaperEngine/Render/Objects/PuppetClipping.h
    src/WallpaperEngine/Render/Objects/PuppetClipping.cpp
    src/WallpaperEngine/Render/Objects/PuppetMeshFile.h
    src/WallpaperEngine/Render/Objects/PuppetMeshFile.cpp
    src/WallpaperEngine/Render/Objects/PuppetIK.h
    src/WallpaperEngine/Render/Objects/PuppetIK.cpp
    src/WallpaperEngine/Render/Objects/PuppetPhysics.h
    src/WallpaperEngine/Render/Objects/PuppetPhysics.cpp
    src/WallpaperEngine/Render/Objects/PuppetRootMotion.h
    src/WallpaperEngine/Render/Objects/PuppetRootMotion.cpp
    src/WallpaperEngine/Render/Objects/PuppetStateMachine.cpp
    src/WallpaperEngine/Render/Objects/PuppetRig.h
    src/WallpaperEngine/Render/Objects/PuppetStateMachine.h
    src/WallpaperEngine/Render/Objects/PuppetRig.cpp
    src/WallpaperEngine/Render/Objects/CSound.h
    src/WallpaperEngine/Render/Objects/CSound.cpp
    src/WallpaperEngine/Render/FrameDmabufExporter.h
    src/WallpaperEngine/Render/FrameDmabufExporter.cpp
    src/WallpaperEngine/Render/GpuVendor.cpp
    src/WallpaperEngine/Render/FrameMailbox.h
    src/WallpaperEngine/Render/FrameMailbox.cpp
    src/WallpaperEngine/Render/Objects/CParticle.h
    src/WallpaperEngine/Render/Objects/CParticle.cpp
    src/WallpaperEngine/Render/Objects/CParticleOperators.cpp
    src/WallpaperEngine/Render/Objects/CParticlePaths.cpp
    src/WallpaperEngine/Render/Objects/CParticleRender.cpp
    src/WallpaperEngine/Render/Objects/CText.h
    src/WallpaperEngine/Render/Objects/CText.cpp
    src/WallpaperEngine/Render/Objects/TextLayout.h
    src/WallpaperEngine/Render/Objects/TextLayout.cpp
    src/WallpaperEngine/Render/Fonts/SystemFonts.h
    src/WallpaperEngine/Render/Fonts/SystemFonts.cpp
    src/WallpaperEngine/Render/Objects/CLight.h
    src/WallpaperEngine/Render/Objects/CLight.cpp
    src/WallpaperEngine/Render/Objects/CCamera.h
    src/WallpaperEngine/Render/Objects/CCamera.cpp
    src/WallpaperEngine/Render/Volumetrics.h
    src/WallpaperEngine/Render/Volumetrics.cpp
    src/WallpaperEngine/Render/FrameMaterial.h
    src/WallpaperEngine/Render/FrameMaterial.cpp
    src/WallpaperEngine/Render/ShadowMapping.h
    src/WallpaperEngine/Render/ShadowMapping.cpp
    src/WallpaperEngine/Render/DepthResolve.cpp
    src/WallpaperEngine/Render/EditorDrawPass.h
    src/WallpaperEngine/Render/EditorDrawPass.cpp
    src/WallpaperEngine/Render/EditorDrawing.h
    src/WallpaperEngine/Render/EditorDrawing.cpp
    src/WallpaperEngine/Render/Ssao.cpp
    src/WallpaperEngine/Render/Ssao.h
    src/WallpaperEngine/Render/ModelData.h
    src/WallpaperEngine/Render/ModelData.cpp
    src/WallpaperEngine/Render/Objects/CMesh.h
    src/WallpaperEngine/Render/Objects/CMesh.cpp
    src/WallpaperEngine/Render/Objects/SpriteLayer.cpp
    src/WallpaperEngine/Render/Objects/SpriteLayer.h

    src/WallpaperEngine/Render/CFBO.h
    src/WallpaperEngine/Render/CFBO.cpp
    src/WallpaperEngine/Render/Objects/Effects/CPass.h
    src/WallpaperEngine/Render/Objects/Effects/CPass.cpp
    src/WallpaperEngine/Render/Objects/Effects/EffectBounds.h
    src/WallpaperEngine/Render/Objects/Effects/EffectBounds.cpp

    src/WallpaperEngine/WebBrowser/CEF/SharedMemoryRenderHandler.cpp
    src/WallpaperEngine/WebBrowser/CEF/SharedMemoryRenderHandler.h
    src/WallpaperEngine/WebBrowser/CEF/BrowserClient.cpp
    src/WallpaperEngine/WebBrowser/CEF/PageBridge.cpp
    src/WallpaperEngine/WebBrowser/CEF/PageBridge.h
    src/WallpaperEngine/WebBrowser/CEF/BrowserClient.h
    src/WallpaperEngine/WebBrowser/CEF/BrowserApp.cpp
    src/WallpaperEngine/WebBrowser/CEF/BrowserApp.h
    src/WallpaperEngine/WebBrowser/CEF/SubprocessApp.cpp
    src/WallpaperEngine/WebBrowser/CEF/SubprocessApp.h
    src/WallpaperEngine/WebBrowser/CEF/WPSchemeHandlerFactory.cpp
    src/WallpaperEngine/WebBrowser/CEF/WPSchemeHandlerFactory.h
    src/WallpaperEngine/WebBrowser/CEF/WPSchemeHandler.cpp
    src/WallpaperEngine/WebBrowser/CEF/WebCompat.h
    src/WallpaperEngine/WebBrowser/CEF/WebCompat.cpp
    src/WallpaperEngine/WebBrowser/CEF/WPSchemeHandler.h
    src/WallpaperEngine/WebBrowser/WebBrowserContext.cpp
    src/WallpaperEngine/WebBrowser/WebBrowserContext.h
    src/WallpaperEngine/WebBrowser/IPC/WebHostSharedMemory.cpp
    src/WallpaperEngine/WebBrowser/IPC/WebHostSharedMemory.h
    src/WallpaperEngine/WebBrowser/IPC/DmabufChannel.cpp
    src/WallpaperEngine/WebBrowser/IPC/DmabufChannel.h
    src/WallpaperEngine/WebBrowser/IPC/DmabufImageAttributes.h
    src/WallpaperEngine/Render/Wallpapers/WebDmabufImport.cpp
    src/WallpaperEngine/Render/Wallpapers/WebDmabufImport.h

    src/WallpaperEngine/Data/Assets/Types.h
    src/WallpaperEngine/Data/Assets/Texture.h
    src/WallpaperEngine/Data/Assets/Package.h
    src/WallpaperEngine/Data/Model/Types.h
    src/WallpaperEngine/Data/Model/Project.h
    src/WallpaperEngine/Data/Model/ImageAdjustments.h
    src/WallpaperEngine/Data/Model/WallpaperOverrides.h
    src/WallpaperEngine/Data/Model/WallpaperOverrides.cpp
    src/WallpaperEngine/Data/Model/Wallpaper.h
    src/WallpaperEngine/Data/Model/Alignment.h
    src/WallpaperEngine/Data/Model/Object.h
    src/WallpaperEngine/Data/Model/Path.h
    src/WallpaperEngine/Data/Model/ObjectIds.h
    src/WallpaperEngine/Data/Model/Material.h
    src/WallpaperEngine/Data/Model/Effect.h
    src/WallpaperEngine/Data/Model/Model.h
    src/WallpaperEngine/Data/Model/UserSetting.h
    src/WallpaperEngine/Data/Model/DynamicValue.h
    src/WallpaperEngine/Data/Model/DynamicValue.cpp
    src/WallpaperEngine/Data/Model/Effect.cpp
    src/WallpaperEngine/Data/Model/Path.cpp
    src/WallpaperEngine/Data/Model/ObjectIds.cpp
    src/WallpaperEngine/Data/Model/PropertyAnimation.h
    src/WallpaperEngine/Data/Model/Property.h
    src/WallpaperEngine/Data/Utils/TypeCaster.h
    src/WallpaperEngine/Data/Utils/BinaryReader.cpp
    src/WallpaperEngine/Data/Utils/BinaryReader.h
    src/WallpaperEngine/Data/Utils/MemoryStream.h
    src/WallpaperEngine/Data/Utils/SFINAE.h
    src/WallpaperEngine/Data/Utils/Fnv1a.h
    src/WallpaperEngine/Data/Utils/JsonDepth.h
    src/WallpaperEngine/Data/Parsers/DynamicValueParser.h
    src/WallpaperEngine/Data/Parsers/DynamicValueParser.cpp
    src/WallpaperEngine/Data/Parsers/EffectParser.cpp
    src/WallpaperEngine/Data/Parsers/EffectParser.h
    src/WallpaperEngine/Data/Parsers/Localization.cpp
    src/WallpaperEngine/Data/Parsers/Localization.h
    src/WallpaperEngine/Data/Parsers/ProjectParser.cpp
    src/WallpaperEngine/Data/Parsers/ProjectParser.h
    src/WallpaperEngine/Data/Parsers/WallpaperParser.cpp
    src/WallpaperEngine/Data/Parsers/WallpaperParser.h
    src/WallpaperEngine/Data/Parsers/UserSettingParser.cpp
    src/WallpaperEngine/Data/Parsers/UserSettingParser.h
    src/WallpaperEngine/Data/Parsers/ObjectParser.cpp
    src/WallpaperEngine/Data/Parsers/PathParser.cpp
    src/WallpaperEngine/Data/Parsers/ObjectParser.h
    src/WallpaperEngine/Data/Parsers/MaterialParser.cpp
    src/WallpaperEngine/Data/Parsers/MaterialParser.h
    src/WallpaperEngine/Data/Parsers/ModelParser.cpp
    src/WallpaperEngine/Data/Parsers/ModelParser.h
    src/WallpaperEngine/Data/Parsers/ShaderConstantParser.cpp
    src/WallpaperEngine/Data/Parsers/ShaderConstantParser.h
    src/WallpaperEngine/Data/Parsers/PackageParser.cpp
    src/WallpaperEngine/Data/Parsers/PackageParser.h
    src/WallpaperEngine/Data/Parsers/PropertyParser.cpp
    src/WallpaperEngine/Data/Parsers/PropertyParser.h
    src/WallpaperEngine/Data/Parsers/TextureParser.cpp
    src/WallpaperEngine/Data/Parsers/TextureParser.h
    src/WallpaperEngine/Data/Builders/ColorBuilder.h
    src/WallpaperEngine/Data/Builders/ColorBuilder.cpp
    src/WallpaperEngine/Data/Builders/UserSettingBuilder.h
    src/WallpaperEngine/Data/Builders/VectorBuilder.cpp
    src/WallpaperEngine/Data/Builders/VectorBuilder.h
    src/WallpaperEngine/Data/Dumpers/StringPrinter.cpp
    src/WallpaperEngine/Data/Dumpers/StringPrinter.h
    src/WallpaperEngine/Data/JSON.cpp

    src/WallpaperEngine/VideoPlayback/MPV/GLPlayer.cpp
    src/WallpaperEngine/VideoPlayback/MPV/GLPlayer.h
    src/WallpaperEngine/VideoPlayback/MPV/MemoryStreamProtocol.cpp
    src/WallpaperEngine/VideoPlayback/MPV/MemoryStreamProtocol.h

    src/WallpaperEngine/Scripting/Adapters/VectorAdapter.h
    src/WallpaperEngine/Scripting/Adapters/VectorAdapter.cpp
    src/WallpaperEngine/Scripting/Adapters/ScriptableObjectAdapter.h
    src/WallpaperEngine/Scripting/Adapters/ScriptableObjectAdapter.cpp

    src/WallpaperEngine/Scripting/JS.h
    src/WallpaperEngine/Scripting/JS.cpp
    src/WallpaperEngine/Scripting/ConsoleObject.h
    src/WallpaperEngine/Scripting/ConsoleObject.cpp
    src/WallpaperEngine/Scripting/EditorDrawObject.h
    src/WallpaperEngine/Scripting/EditorDrawObject.cpp
    src/WallpaperEngine/Scripting/LocalStorage.h
    src/WallpaperEngine/Scripting/LocalStorage.cpp
    src/WallpaperEngine/Scripting/LocalStorageObject.h
    src/WallpaperEngine/Scripting/LocalStorageObject.cpp
    src/WallpaperEngine/Scripting/EngineObject.h
    src/WallpaperEngine/Scripting/EngineObject.cpp
    src/WallpaperEngine/Scripting/InputObject.h
    src/WallpaperEngine/Scripting/InputObject.cpp
    src/WallpaperEngine/Scripting/SceneObject.h
    src/WallpaperEngine/Scripting/SceneSettings.h
    src/WallpaperEngine/Scripting/SceneObject.cpp
    src/WallpaperEngine/Scripting/ScriptEngine.h
    src/WallpaperEngine/Scripting/ScriptPropertiesObject.h
    src/WallpaperEngine/Scripting/ScriptPropertiesObject.cpp
    src/WallpaperEngine/Scripting/ScriptEngine.cpp
    src/WallpaperEngine/Scripting/LimitedAllocator.h
    src/WallpaperEngine/Scripting/LimitedAllocator.cpp
    src/WallpaperEngine/Scripting/ScriptWatchdog.cpp
    src/WallpaperEngine/Scripting/ScriptableObject.h
    src/WallpaperEngine/Scripting/ScriptableObject.cpp
    src/WallpaperEngine/Scripting/AnimationSystem.h
    src/WallpaperEngine/Scripting/AnimationSystem.cpp

    src/WallpaperEngine/Maths.h
    src/WallpaperEngine/Maths.cpp)

if(BUILD_TESTING)
    add_executable(
        tests

        ${COMMON_SOURCES}

        src/WallpaperEngine/Testing/Cases/CallStack.cpp
        src/WallpaperEngine/Testing/Cases/SoundDevice.cpp
        src/WallpaperEngine/Testing/Cases/CreateLayerPaths.cpp
        src/WallpaperEngine/Testing/Cases/DropPlace.cpp
        src/WallpaperEngine/Testing/Cases/SceneView.cpp
        src/WallpaperEngine/Testing/Cases/ScriptSnippets.cpp
        src/WallpaperEngine/Testing/Cases/CustomEffect.cpp
        src/WallpaperEngine/Testing/Cases/SceneMotion.cpp
        src/WallpaperEngine/Testing/Cases/PropertyBinding.cpp
        src/WallpaperEngine/Testing/Cases/ShaderSnippets.cpp
        src/WallpaperEngine/Testing/Cases/PropertyTranslations.cpp
        src/WallpaperEngine/Testing/Cases/UserProperty.cpp
        src/WallpaperEngine/Testing/Cases/DmabufChannel.cpp
        src/WallpaperEngine/Testing/Cases/DrawStats.cpp
        src/WallpaperEngine/Testing/Cases/DynamicValueListeners.cpp
        src/WallpaperEngine/Testing/Cases/EffectBounds.cpp
        src/WallpaperEngine/Testing/Cases/Example.cpp
        src/WallpaperEngine/Testing/Cases/Leds.cpp
        src/WallpaperEngine/Testing/Cases/FramePacer.cpp
        src/WallpaperEngine/Testing/Cases/AudioStream.cpp
        src/WallpaperEngine/Testing/Cases/Hrtf.cpp
        src/WallpaperEngine/Testing/Cases/Spatializer.cpp
        src/WallpaperEngine/Testing/Render/TestingOpenGLDriver.cpp
        src/WallpaperEngine/Testing/Render/TestingOpenGLDriver.h
        src/WallpaperEngine/Testing/Input/TestingMouseInput.cpp
        src/WallpaperEngine/Testing/Input/TestingMouseInput.h
        src/WallpaperEngine/Testing/Harnesses/RenderHarness.cpp
        src/WallpaperEngine/Testing/Harnesses/RenderHarness.h
        src/WallpaperEngine/Testing/Cases/MouseCoordinates.cpp
        src/WallpaperEngine/Testing/Cases/MprisPlayers.cpp
        src/WallpaperEngine/Testing/Cases/SystemFonts.cpp
        src/WallpaperEngine/Testing/Cases/PropertyParser.cpp
        src/WallpaperEngine/Testing/Cases/SpectrumListeners.cpp
        src/WallpaperEngine/Testing/Cases/SpectrumPipeline.cpp
        src/WallpaperEngine/Testing/Cases/ParticleMeshCollision.cpp
        src/WallpaperEngine/Testing/Cases/ParticleSphereCollision.cpp
        src/WallpaperEngine/Testing/Cases/ParticleNoise.cpp
        src/WallpaperEngine/Testing/Cases/ParticleRenderers.cpp
        src/WallpaperEngine/Testing/Cases/UserShortcut.cpp
        src/WallpaperEngine/Testing/Cases/Localization.cpp
        src/WallpaperEngine/Testing/Cases/ScalingModes.cpp
        src/WallpaperEngine/Testing/Cases/StillImageFrame.cpp
        src/WallpaperEngine/Testing/Cases/CornerColor.cpp
        src/WallpaperEngine/Testing/Cases/GlobalAnimations.cpp
        src/WallpaperEngine/Testing/Cases/RayBox.cpp
        src/WallpaperEngine/Testing/Cases/PanelSchema.cpp
        src/WallpaperEngine/Testing/Cases/PathEdit.cpp
        src/WallpaperEngine/Testing/Cases/PuppetAppearances.cpp
        src/WallpaperEngine/Testing/Cases/TimelineEdit.cpp
        src/WallpaperEngine/Testing/Cases/PsdPuppet.cpp
        src/WallpaperEngine/Testing/Cases/GroundMesh.cpp
        src/WallpaperEngine/Testing/Cases/QuickEffects.cpp
        src/WallpaperEngine/Testing/Cases/GnomeSession.cpp
        src/WallpaperEngine/Testing/Cases/JsonVectorParsing.cpp
        src/WallpaperEngine/Testing/Cases/ModuleNamespaceTiming.cpp
        src/WallpaperEngine/Testing/Cases/AudioSensitivity.cpp
        src/WallpaperEngine/Testing/Cases/ThumbnailPalette.cpp
        src/WallpaperEngine/Testing/Cases/WebCompat.cpp
        src/WallpaperEngine/Testing/Cases/TexturePatches.cpp
        src/WallpaperEngine/Testing/Cases/WeTransitions.cpp
        src/WallpaperEngine/Testing/Cases/Transition.cpp
        src/WallpaperEngine/Testing/Cases/TextInputProperty.cpp
        src/WallpaperEngine/Testing/Cases/TextLayoutRules.cpp
        src/WallpaperEngine/Testing/Cases/MediaCover.cpp
        src/WallpaperEngine/Testing/Cases/ForwardedButton.cpp
        src/WallpaperEngine/Testing/Cases/LocalStorage.cpp
        src/WallpaperEngine/Testing/Cases/HyprlandIPC.cpp
        src/WallpaperEngine/Testing/Cases/WebHostFiles.cpp
        src/WallpaperEngine/Testing/Cases/OutputCoverage.cpp
        src/WallpaperEngine/Testing/Cases/PowerSupply.cpp
        src/WallpaperEngine/Testing/Cases/EncodedImages.cpp
        src/WallpaperEngine/Testing/Cases/AuthoringJson.cpp
        src/WallpaperEngine/Testing/Cases/ReaderLimits.cpp
        src/WallpaperEngine/Testing/Cases/SteamLibraries.cpp
        src/WallpaperEngine/Testing/Cases/ErrorRepeatFilter.cpp
        src/WallpaperEngine/Testing/Cases/WebTestHooks.cpp
        src/WallpaperEngine/Testing/Cases/DirectoryAdapter.cpp
        src/WallpaperEngine/Testing/Cases/ControlFileOwner.cpp
        src/WallpaperEngine/Testing/Cases/HandleTable.cpp
        src/WallpaperEngine/Testing/Cases/PuppetMesh.cpp
        src/WallpaperEngine/Testing/Cases/PuppetMeshFile.cpp
        src/WallpaperEngine/Testing/Cases/PuppetMotion.cpp
        src/WallpaperEngine/Testing/Cases/PuppetFile.cpp
        src/WallpaperEngine/Testing/Cases/PuppetSplice.cpp
        src/WallpaperEngine/Testing/Cases/PuppetStateMachine.cpp
        src/WallpaperEngine/Testing/Cases/ScriptLocalStorage.cpp
        src/WallpaperEngine/Testing/Cases/KWinScriptFiles.cpp
        src/WallpaperEngine/Testing/Cases/NumericGuards.cpp
        src/WallpaperEngine/Testing/Cases/ThreadGuard.cpp
        src/WallpaperEngine/Testing/Cases/ScriptCallbackGuard.cpp
        src/WallpaperEngine/Testing/Cases/WeJsonTypes.cpp
        src/WallpaperEngine/Testing/Cases/ScriptLimits.cpp
        src/WallpaperEngine/Testing/Cases/ShaderCompat.cpp
        src/WallpaperEngine/Testing/Cases/ShaderConditions.cpp
        src/WallpaperEngine/Testing/Cases/ShaderCache.cpp
        src/WallpaperEngine/Testing/Cases/ShaderUniforms.cpp
        src/WallpaperEngine/Testing/Cases/ScriptWatchdog.cpp
        src/WallpaperEngine/Testing/Cases/WebFrameSlots.cpp
        src/WallpaperEngine/Testing/Cases/AlbumArtworkUpload.cpp
        src/WallpaperEngine/Testing/Cases/SplitLayout.cpp
        src/WallpaperEngine/Testing/Cases/HotswapRequest.cpp
        src/WallpaperEngine/Testing/Cases/DayNight.cpp
        src/WallpaperEngine/Testing/Cases/PathCurve.cpp
        src/WallpaperEngine/Testing/Cases/ObjectIds.cpp
        src/WallpaperEngine/Testing/Cases/ModelData.cpp
        src/WallpaperEngine/Testing/Cases/EditorDrawing.cpp
        src/WallpaperEngine/Testing/Cases/PlaylistSchedule.cpp
        src/WallpaperEngine/Testing/Cases/AutomuteDetector.cpp
        src/WallpaperEngine/Testing/Cases/WindowState.cpp
        src/WallpaperEngine/Testing/Cases/IconTheme.cpp
        src/WallpaperEngine/Testing/Cases/ApplicationArguments.cpp
        src/WallpaperEngine/Testing/Cases/PuppetClipClock.cpp
        src/WallpaperEngine/Testing/Cases/PuppetIK.cpp
        src/WallpaperEngine/Testing/Cases/PuppetPhysics.cpp
        src/WallpaperEngine/Testing/Cases/PuppetRootMotion.cpp
        src/WallpaperEngine/Testing/Cases/StyledJsonWriter.cpp
        src/WallpaperEngine/Testing/Cases/SceneDocument.cpp
        src/WallpaperEngine/Testing/Cases/UnusedAssets.cpp
        src/WallpaperEngine/Testing/Cases/SpriteLayer.cpp
        src/WallpaperEngine/Testing/Cases/TextureCompiler.cpp
        src/WallpaperEngine/Testing/Cases/TextureWrap.cpp
        src/WallpaperEngine/Testing/Cases/PackageWriter.cpp
        src/WallpaperEngine/Testing/Cases/PuppetCompiler.cpp
        src/WallpaperEngine/Testing/Cases/SkeletalModel.cpp
        src/WallpaperEngine/Testing/Cases/AnimationGraphWriter.cpp
        src/WallpaperEngine/Testing/Cases/BlendPlane.cpp
        src/WallpaperEngine/Testing/Cases/GraphRoute.cpp
        src/WallpaperEngine/Testing/Cases/AssimpPost.cpp
        src/WallpaperEngine/Testing/Cases/AutoMesh.cpp
        src/WallpaperEngine/Testing/Cases/AutoWeights.cpp
        src/WallpaperEngine/Testing/Cases/MaskCoverage.cpp
        src/WallpaperEngine/Testing/Cases/NearestSample.cpp
        src/WallpaperEngine/Testing/Cases/SogLoader.cpp
        src/WallpaperEngine/Testing/Cases/PuppetDepth.cpp
        src/WallpaperEngine/Testing/Cases/PuppetView.cpp
        src/WallpaperEngine/Testing/Cases/IkRealEditor.cpp
        src/WallpaperEngine/Testing/Cases/FrameMailbox.cpp
        src/WallpaperEngine/Testing/Cases/SharedHelpers.cpp
        src/WallpaperEngine/Testing/Cases/ProjectBuilder.cpp
        src/WallpaperEngine/Testing/Cases/ModelFeatures.cpp
        src/WallpaperEngine/Testing/Cases/ObjectTemplates.cpp
        src/WallpaperEngine/Testing/Cases/EffectPackager.cpp
        src/WallpaperEngine/Testing/Cases/MaterialSchema.cpp
        src/WallpaperEngine/Testing/Cases/TexturePreview.cpp
        src/WallpaperEngine/Testing/Cases/WallpaperSource.cpp
        src/WallpaperEngine/Testing/Cases/VideoWallpaper.cpp
        src/WallpaperEngine/Testing/Cases/PublishFolder.cpp
        src/WallpaperEngine/Testing/Cases/VideoExport.cpp
        src/WallpaperEngine/Testing/Cases/AssetPack.cpp
        src/WallpaperEngine/Testing/Cases/ModelCompiler.cpp
        src/WallpaperEngine/Testing/Cases/FbxReader.cpp
        src/WallpaperEngine/Testing/Cases/DxtEncoder.cpp
        src/WallpaperEngine/Testing/Cases/Bc7Encoder.cpp
        src/WallpaperEngine/Testing/Cases/ForegroundSeparation.cpp
        src/WallpaperEngine/Testing/Cases/AiSeparation.cpp
        src/WallpaperEngine/Testing/Cases/ScriptReadOnlyAccessors.cpp
        src/WallpaperEngine/Testing/Cases/CharacterSheet.cpp
        src/WallpaperEngine/Testing/Cases/SheetDepth.cpp
        src/WallpaperEngine/Testing/Cases/TextureChannels.cpp
        src/WallpaperEngine/Testing/Cases/Translator.cpp
        src/WallpaperEngine/Testing/Cases/PropertyCondition.cpp
        src/WallpaperEngine/Testing/Cases/WebWallpaper.cpp
        src/WallpaperEngine/Testing/Cases/HeadlessCursor.cpp
        src/WallpaperEngine/Testing/Cases/CoverRect.cpp
        src/WallpaperEngine/Testing/Cases/ScriptLocaleFree.cpp
        src/WallpaperEngine/Testing/Cases/ScriptNewBuiltins.cpp
        src/WallpaperEngine/Testing/Cases/ScriptEnumValues.cpp
        src/WallpaperEngine/Testing/Cases/ScriptVectorValues.cpp
        src/WallpaperEngine/Testing/Cases/ProjectScenes.cpp)
endif()

# the one file that derives from a V8 class: libnode is built without RTTI and exports no typeinfo of V8's classes
set_source_files_properties(src/WallpaperEngine/Scripting/LimitedAllocator.cpp PROPERTIES COMPILE_OPTIONS -fno-rtti)
# the automatic mesh, the texture encoders and the model importers match the real compiler's float arithmetic bit for bit:
# no fused multiply add
set(LWE_EXACT_FLOAT_SOURCES
    src/WallpaperEngine/Editor/AutoMesh.cpp
    src/WallpaperEngine/Editor/FogGround.cpp
    src/WallpaperEngine/Editor/FogSurface.cpp
    src/WallpaperEngine/Editor/FogRelief.cpp
    src/WallpaperEngine/Editor/FogRemesh.cpp
    src/WallpaperEngine/Editor/FogDistances.cpp
    src/WallpaperEngine/Editor/GroundMesh.cpp
    src/WallpaperEngine/Editor/SweepTriangulation.cpp
    src/WallpaperEngine/Editor/DxtEncoder.cpp
    src/WallpaperEngine/Editor/Bc7Encoder.cpp
    src/WallpaperEngine/Editor/FbxReader.cpp
    src/WallpaperEngine/Editor/FbxModel.cpp
    src/WallpaperEngine/Editor/FbxSceneImport.cpp
    src/WallpaperEngine/Editor/AssimpPost.cpp
    src/WallpaperEngine/Editor/SkeletalModel.cpp
    src/WallpaperEngine/Editor/AnimationGraphWriter.cpp
    src/WallpaperEngine/Editor/IkSections.cpp
    src/WallpaperEngine/Editor/ModelCompiler.cpp
)
set_source_files_properties(${LWE_EXACT_FLOAT_SOURCES} PROPERTIES COMPILE_OPTIONS -ffp-contract=off)

add_library(
    linux-wallpaperengine-lib SHARED

    ${COMMON_SOURCES}
    ${WAYLAND_SOURCES}
    ${X11_SOURCES}
    ${DEMOMODE_SOURCES})

target_link_libraries (linux-wallpaperengine-lib PUBLIC
    $<$<BOOL:${LWE_TRACY}>:tracy-client>
    ${OPENGL_LIBRARIES}
    GLEW::GLEW
    ${GLUT_LIBRARIES}
    ${ZLIB_LIBRARIES}
    ${LZ4_LIBRARY}
    ${SDL2_LIBRARIES}
    ${FFMPEG_LIBRARIES}
    ${MPV_LIBRARY}
    ${PULSEAUDIO_LIBRARY}
    Freetype::Freetype
    PkgConfig::HARFBUZZ
    msdfgen-core
    ${WAYLAND_LIBRARIES}
    ${LWE_EGL_LIBRARY}
    ${X11_LIBRARIES}
    ${DBUS_LIBRARIES}
    kissfft
    lwe-jpeg
    lwe-zlib1211
    glslang
    spirv-cross-core
    spirv-cross-glsl
    glfw
    libcef_lib
    libcef_dll_wrapper
    argparse
    V8::V8)

if (BUILD_TESTING)
    target_link_libraries (tests PRIVATE
        Catch2::Catch2WithMain
        ${OPENGL_LIBRARIES}
        GLEW::GLEW
        ${GLUT_LIBRARIES}
        ${ZLIB_LIBRARIES}
        ${LZ4_LIBRARY}
        ${SDL2_LIBRARIES}
        ${FFMPEG_LIBRARIES}
        ${MPV_LIBRARY}
        ${PULSEAUDIO_LIBRARY}
        Freetype::Freetype
        PkgConfig::HARFBUZZ
        msdfgen-core
        ${WAYLAND_LIBRARIES}
        ${LWE_EGL_LIBRARY}
        ${X11_LIBRARIES}
        ${DBUS_LIBRARIES}
        kissfft
        lwe-jpeg
        lwe-zlib1211
        glslang
        spirv-cross-core
        spirv-cross-glsl
        glfw
        libcef_lib
        libcef_dll_wrapper
        argparse
        V8::V8)
endif()

# the shader caches under ~/.cache hold what these sources and compilers made, so their content is the key (a build date
# stays the same in reproducible builds)
set(SHADER_CACHE_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/WallpaperEngine/Render/Shaders/ShaderUnit.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/WallpaperEngine/Render/Shaders/FogVisibility.inc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/WallpaperEngine/Render/Shaders/PointShadowProjection.inc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/WallpaperEngine/Render/Shaders/ClusteredLighting.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/WallpaperEngine/Render/Shaders/ClusteredLighting.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/WallpaperEngine/Render/Shaders/GLSLContext.cpp)
set(SHADER_CACHE_ID "")
foreach(SHADER_CACHE_SOURCE ${SHADER_CACHE_SOURCES})
    file(SHA256 ${SHADER_CACHE_SOURCE} SHADER_CACHE_HASH)
    string(APPEND SHADER_CACHE_ID ${SHADER_CACHE_HASH})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SHADER_CACHE_SOURCE})
endforeach()
foreach(SHADER_CACHE_DEP glslang-WallpaperEngine SPIRV-Cross-WallpaperEngine)
    execute_process(
        COMMAND git -C ${CMAKE_CURRENT_SOURCE_DIR}/src/External/${SHADER_CACHE_DEP} rev-parse HEAD
        OUTPUT_VARIABLE SHADER_CACHE_REVISION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    string(APPEND SHADER_CACHE_ID ${SHADER_CACHE_REVISION})
endforeach()
string(SHA256 SHADER_CACHE_ID "${SHADER_CACHE_ID}")
target_compile_definitions(linux-wallpaperengine-lib PRIVATE "LWE_SHADER_CACHE_ID=\"${SHADER_CACHE_ID}\"")
target_compile_definitions(linux-wallpaperengine-lib PUBLIC ERRORONLY=${ERRORONLY})
target_compile_definitions(linux-wallpaperengine-lib PUBLIC DEMOMODE=${DEMOMODE})

if (BUILD_TESTING)
    target_compile_definitions(tests PRIVATE ERRORONLY=0)
    target_compile_definitions(tests PRIVATE "LWE_SHADER_CACHE_ID=\"${SHADER_CACHE_ID}\"")
    target_compile_definitions(tests PRIVATE DEMOMODE=0)
endif()

if(X11_SUPPORT_FOUND)
    target_compile_definitions(linux-wallpaperengine-lib PUBLIC ENABLE_X11)

    check_function_exists(XSetIOErrorExitHandler HAVE_XSETIOERROREXITHANDLER)

    if(HAVE_XSETIOERROREXITHANDLER)
        target_compile_definitions(linux-wallpaperengine-lib PUBLIC HAVE_XSETIOERROREXITHANDLER=1)
    endif()
endif()

if(WAYLAND_SUPPORT_FOUND)
    target_compile_definitions(linux-wallpaperengine-lib PUBLIC ENABLE_WAYLAND)
endif()

if(KDE_FEATURES_ENABLED)
    target_compile_definitions(linux-wallpaperengine-lib PUBLIC ENABLE_KDE_FEATURES)
endif()

if(WAYLAND_SUPPORT_FOUND AND NOT X11_SUPPORT_FOUND)
    target_compile_definitions(linux-wallpaperengine-lib PUBLIC GLEW_EGL)
endif()

target_include_directories(linux-wallpaperengine-lib PUBLIC
    src
    src/External/glslang-WallpaperEngine
    src/External/SPIRV-Cross-WallpaperEngine
    src/External/MimeTypes
    src/External/nanosvg
    src/External/json/include
    src/External/stb
    src/External/kissfft
    ${MPV_INCLUDE_DIR}
    ${GLEW_INCLUDE_DIR}
    ${LZ4_INCLUDE_DIR}
    ${SDL2_INCLUDE_DIRS}
    ${FFMPEG_INCLUDE_DIR}
    ${PULSEAUDIO_INCLUDE_DIR}
    ${CEF_INCLUDE_PATH}
    ${CMAKE_SOURCE_DIR}
    ${X11_INCLUDES}
    ${WAYLAND_OUTPUT_DIR})

COPY_FILES(linux-wallpaperengine-lib "${CEF_BINARY_FILES}" "${CEF_BINARY_DIR}" "${TARGET_OUTPUT_DIRECTORY}")
COPY_FILES(linux-wallpaperengine-lib "${CEF_RESOURCE_FILES}" "${CEF_RESOURCE_DIR}" "${TARGET_OUTPUT_DIRECTORY}")
# remove the vulkan lib as chromium includes a broken libvulkan.so.1 with it
file(REMOVE "${CEF_BINARY_DIR}/libvulkan.so.1")
set_target_properties(linux-wallpaperengine-lib PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY ${TARGET_OUTPUT_DIRECTORY})

# hardening for our own code only (the CEF wrapper builds with -Werror and its own flags)
# packagers set their own level (Fedora, Arch: 3) through CXXFLAGS, glibc before 2.33 treats 3 as 2
if(NOT CMAKE_CXX_FLAGS MATCHES "_FORTIFY_SOURCE")
    target_compile_options(linux-wallpaperengine-lib PRIVATE
        $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Release,RelWithDebInfo>>:-U_FORTIFY_SOURCE>
        $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Release,RelWithDebInfo>>:-D_FORTIFY_SOURCE=3>)
endif()
target_link_options(linux-wallpaperengine-lib PRIVATE -Wl,-z,relro,-z,now)
# Debugging/ThreadSafety.h carries the lock annotations, only clang checks them
target_compile_options(linux-wallpaperengine-lib PRIVATE $<$<CXX_COMPILER_ID:Clang>:-Wthread-safety>)

add_dependencies(linux-wallpaperengine-lib libcef_dll_wrapper glslang spirv-cross-core spirv-cross-glsl)
# CEF's SET_EXECUTABLE_TARGET_PROPERTIES without C++ flags on C files
REPLACED_SET_EXECUTABLE_TARGET_PROPERTIES(linux-wallpaperengine-lib)
# after CEF's options, the compilers keep the last of -fstack-protector and -fstack-protector-strong
target_compile_options(linux-wallpaperengine-lib PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-fstack-protector-strong>)

# -pie, relro and --no-as-needed for an executable; libcef has to load before libc (Chromium finds close() via RTLD_NEXT),
# --as-needed distros dropped the dependency
function(lwe_harden_executable target)
    target_link_options(${target} PRIVATE -Wl,--no-as-needed -pie -Wl,-z,relro,-z,now)
endfunction()

function(lwe_check_no_bundled_egl target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -DFILE=$<TARGET_FILE:${target}> -P ${CMAKE_CURRENT_SOURCE_DIR}/CMakeModules/CheckNoBundledEgl.cmake)
endfunction()

add_executable(linux-wallpaperengine
    src/main.cpp)

target_link_libraries (linux-wallpaperengine PUBLIC linux-wallpaperengine-lib)
lwe_harden_executable(linux-wallpaperengine)
lwe_check_no_bundled_egl(linux-wallpaperengine)
lwe_check_no_bundled_egl(linux-wallpaperengine-lib)

# the editor library's files without the editor (textures, puppets, packages, the editor's JSON text), built on demand
add_executable(lwe-editor-tool EXCLUDE_FROM_ALL src/editor_tool.cpp)
target_link_libraries(lwe-editor-tool PUBLIC linux-wallpaperengine-lib)
lwe_harden_executable(lwe-editor-tool)

# the Qt 6 wallpaper editor (built by default, needs the Qt 6 Widgets and OpenGLWidgets development files; -DLWE_DISABLE_EDITOR=ON leaves it out)
option(LWE_DISABLE_EDITOR "Do not build lwe-editor, the Qt 6 wallpaper editor" OFF)
if(NOT LWE_DISABLE_EDITOR)
    find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGLWidgets)
    add_executable(lwe-editor
        src/editor/main.cpp
        src/editor/AddAssetDialog.cpp
        src/editor/AnimationEventsDialog.cpp
        src/editor/CameraPathDialog.cpp
        src/editor/DmabufImporter.cpp
        src/editor/EditorTheme.cpp
        src/editor/EditorWindow.cpp
        src/editor/EditorWindowSmoke.cpp
        src/editor/EditorWindowMenuCheck.cpp
        src/editor/EditorWindowPath.cpp
        src/editor/EditorWindowWorkshop.cpp
        src/editor/ExportVideoDialog.cpp
        src/editor/ForegroundSeparationDialog.cpp
        src/editor/IkConstraintBox.cpp
        src/editor/ImportImageDialog.cpp
        src/editor/ImportModelDialog.cpp
        src/editor/MaskPaintDialog.cpp
        src/editor/MaterialPanel.cpp
        src/editor/ModelEditorDialog.cpp
        src/editor/AnimationGraphPage.cpp
        src/editor/BlendPlaneCanvas.cpp
        src/editor/MachinePreview.cpp
        src/editor/StateMachineCanvas.cpp
        src/editor/NewWallpaperDialog.cpp
        src/editor/OpenProjectDialog.cpp
        src/editor/ParticleEditorDialog.cpp
        src/editor/PresetThumbnails.cpp
        src/editor/PreviewGlWidget.cpp
        src/editor/PreviewRenderer.cpp
        src/editor/PropertyEditors.cpp
        src/editor/PropertyForm.cpp
        src/editor/PuppetSheetDialog.cpp
        src/editor/PuppetImport.cpp
        src/editor/PuppetWarpDialog.cpp
        src/editor/AppearancesDialog.cpp
        src/editor/MeshCanvas.cpp
        src/editor/TopologyDialog.cpp
        src/editor/ShapesDialog.cpp
        src/editor/ClipsDialog.cpp
        src/editor/TimelineView.cpp
        src/editor/QuickEffectsDialog.cpp
        src/editor/EditorWindowBindings.cpp
        src/editor/EditorWindowTimeline.cpp
        src/editor/EditorWindowPsd.cpp
        src/editor/EditorWindowSheet.cpp
        src/editor/PsdImport.cpp
        src/editor/ShareAssetsDialog.cpp
        src/editor/TexturePanel.cpp
        src/editor/TexturePickerDialog.cpp
        src/editor/TimelineDialog.cpp
        src/editor/UiTranslation.cpp
        src/editor/UserPropertyDialog.cpp
        src/editor/VideoOptimizeDialog.cpp
        src/editor/VideoOptimizer.cpp
        src/editor/RatingBoxes.h
        src/editor/RatingBoxes.cpp
        src/editor/ShaderDialog.h
        src/editor/ShaderDialog.cpp
        src/editor/TranslationsDialog.h
        src/editor/TranslationsDialog.cpp
        src/editor/VideoPanel.cpp
        src/editor/ViewportWidget.cpp
        src/editor/WallpaperPicker.cpp
        src/editor/WelcomeDialog.cpp
        src/editor/AddAssetDialog.h
        src/editor/AnimationEventsDialog.h
        src/editor/CameraPathDialog.h
        src/editor/DmabufImporter.h
        src/editor/EditorHelpers.h
        src/editor/EditorTheme.h
        src/editor/EditorWindow.h
        src/editor/ExportVideoDialog.h
        src/editor/ForegroundSeparationDialog.h
        src/editor/ImportImageDialog.h
        src/editor/ImportModelDialog.h
        src/editor/MaskPaintDialog.h
        src/editor/MaterialPanel.h
        src/editor/ModelEditorDialog.h
        src/editor/AnimationGraphPage.h
        src/editor/BlendPlaneCanvas.h
        src/editor/NewWallpaperDialog.h
        src/editor/OpenProjectDialog.h
        src/editor/ParticleEditorDialog.h
        src/editor/PresetThumbnails.h
        src/editor/PreviewGlWidget.h
        src/editor/PreviewRenderer.h
        src/editor/PropertyEditors.h
        src/editor/PropertyForm.h
        src/editor/PuppetSheetDialog.h
        src/editor/PuppetImport.h
        src/editor/PuppetWarpDialog.h
        src/editor/AppearancesDialog.h
        src/editor/MeshCanvas.h
        src/editor/TopologyDialog.h
        src/editor/ShapesDialog.h
        src/editor/ClipsDialog.h
        src/editor/TimelineView.h
        src/editor/QuickEffectsDialog.h
        src/editor/PsdImport.h
        src/editor/ShareAssetsDialog.h
        src/editor/TexturePanel.h
        src/editor/TexturePickerDialog.h
        src/editor/TimelineDialog.h
        src/editor/UiTranslation.h
        src/editor/UserPropertyDialog.h
        src/editor/VideoOptimizeDialog.h
        src/editor/VideoOptimizer.h
        src/editor/VideoPanel.h
        src/editor/ViewportWidget.h
        src/editor/WallpaperPicker.h
        src/editor/WelcomeDialog.h
    )
    set_target_properties(lwe-editor PROPERTIES AUTOMOC ON)
    target_link_libraries(lwe-editor PRIVATE linux-wallpaperengine-lib Qt6::Widgets Qt6::OpenGLWidgets)
    lwe_harden_executable(lwe-editor)
    lwe_check_no_bundled_egl(lwe-editor)
    # unless disabled the editor is part of the release: built with everything else, installed next to the engine
    # (the install rpath finds the library there), listed in the desktop menu
    install(TARGETS lwe-editor RUNTIME DESTINATION .)
    install(FILES resources/lwe-editor.desktop DESTINATION share/applications)
endif()

add_executable(linux-wallpaperengine-web-helper
    src/web_helper.cpp
    src/WallpaperEngine/WebBrowser/CEF/SubprocessApp.cpp)

target_include_directories(linux-wallpaperengine-web-helper PRIVATE
    src
    ${CEF_INCLUDE_PATH}
    ${CMAKE_SOURCE_DIR})

target_link_libraries(linux-wallpaperengine-web-helper PRIVATE
    libcef_lib
    libcef_dll_wrapper
    ${CMAKE_DL_LIBS})

add_dependencies(linux-wallpaperengine-web-helper libcef_dll_wrapper)
REPLACED_SET_EXECUTABLE_TARGET_PROPERTIES(linux-wallpaperengine-web-helper)

# unloads the engine's KWin scripts once the engine is gone, however it went; libdbus only (the engine is over 100 MB
# resident), next to the engine like the web helper
if(KDE_FEATURES_ENABLED)
    add_executable(linux-wallpaperengine-kwin-janitor src/kwin_janitor.cpp)
    target_include_directories(linux-wallpaperengine-kwin-janitor PRIVATE ${DBUS_INCLUDE_DIRS})
    target_link_libraries(linux-wallpaperengine-kwin-janitor PRIVATE ${DBUS_LIBRARIES})
    set_target_properties(linux-wallpaperengine-kwin-janitor PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${TARGET_OUTPUT_DIRECTORY})
    add_dependencies(linux-wallpaperengine linux-wallpaperengine-kwin-janitor)
endif()

# GNOME 45-48 helper spawned by the Shell extension, static so it also runs on the host for Flatpak
include(CheckCSourceCompiles)
include(CMakePushCheckState)
# RESET: the X11 checks above leave shared libraries in CMAKE_REQUIRED_LIBRARIES, no static link takes those
cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_LINK_OPTIONS -static)
check_c_source_compiles("int main(void) { return 0; }" LWE_STATIC_HELPER_LINKS)
cmake_pop_check_state()
add_executable(linux-wallpaperengine-gnome-helper src/gnome_wayland_helper.c)
if(LWE_STATIC_HELPER_LINKS)
    target_link_options(linux-wallpaperengine-gnome-helper PRIVATE -static)
endif()
set_target_properties(linux-wallpaperengine-gnome-helper PROPERTIES RUNTIME_OUTPUT_DIRECTORY
    ${TARGET_OUTPUT_DIRECTORY}/gnome-shell-extension/linux-wallpaperengine@wallpaperenginelover.github.io)

add_custom_target(gnome-shell-extension ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/gnome-shell-extension ${TARGET_OUTPUT_DIRECTORY}/gnome-shell-extension)
add_dependencies(gnome-shell-extension linux-wallpaperengine-gnome-helper)
add_dependencies(linux-wallpaperengine gnome-shell-extension)

# install(TARGETS) so CMake replaces the build-time RPATH
install(TARGETS linux-wallpaperengine linux-wallpaperengine-web-helper
    RUNTIME DESTINATION .
)
if(KDE_FEATURES_ENABLED)
    install(TARGETS linux-wallpaperengine-kwin-janitor RUNTIME DESTINATION .)
endif()
install(TARGETS linux-wallpaperengine-lib
    LIBRARY DESTINATION .
)
include(GNUInstallDirs)
install(TARGETS kissfft LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})

install(DIRECTORY resources/icons/hicolor DESTINATION share/icons)
install(FILES resources/linux-wallpaperengine.desktop DESTINATION share/applications)

install(DIRECTORY ${TARGET_OUTPUT_DIRECTORY}/ DESTINATION . USE_SOURCE_PERMISSIONS
    PATTERN "linux-wallpaperengine" EXCLUDE
    PATTERN "linux-wallpaperengine-web-helper" EXCLUDE
    PATTERN "linux-wallpaperengine-kwin-janitor" EXCLUDE
    PATTERN "lwe-editor-tool" EXCLUDE
    PATTERN "lwe-editor" EXCLUDE
    PATTERN "liblinux-wallpaperengine-lib.so" EXCLUDE
    PATTERN "glslang" EXCLUDE
    PATTERN "glslangValidator" EXCLUDE
    PATTERN "spirv-cross" EXCLUDE
    PATTERN "spirv-remap" EXCLUDE
    PATTERN "tests" EXCLUDE
    PATTERN "lwe-*-bin" EXCLUDE
)

# Chromium's sandbox helper only works setuid root. Only root can set that up (as another user the bit would run it as
# that user, and the engine ignores a chrome-sandbox that root doesn't own). Under fakeroot (packages) id -u says 0 too
install(CODE [[
    execute_process(COMMAND id -u OUTPUT_VARIABLE lwe_uid OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(lwe_sandbox "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/chrome-sandbox")

    if(EXISTS "${lwe_sandbox}")
        if(lwe_uid STREQUAL "0")
            execute_process(COMMAND chown 0:0 "${lwe_sandbox}" RESULT_VARIABLE lwe_chown)
            execute_process(COMMAND chmod 4755 "${lwe_sandbox}" RESULT_VARIABLE lwe_chmod)

            if(lwe_chown OR lwe_chmod)
                message(WARNING "Could not make ${lwe_sandbox} setuid root, web wallpapers need user namespaces")
            else()
                message(STATUS "Set chrome-sandbox setuid root: ${lwe_sandbox}")
            endif()
        else()
            message(STATUS "chrome-sandbox is not setuid (not installing as root), web wallpapers need user namespaces: "
                "chown root:root chrome-sandbox; chmod 4755 chrome-sandbox")
        endif()
    endif()
]])

# results that are compared byte for byte must not depend on the compiler's default target: Ubuntu 26.04's amd64v3 toolchain
# defaults to x86-64-v3 and fuses multiply adds in whatever has no -march of its own
foreach(lwe_target tests linux-wallpaperengine-lib lwe-editor-tool lwe-editor)
    if(TARGET ${lwe_target})
        target_compile_options(${lwe_target} PRIVATE -ffp-contract=off)
    endif()
endforeach()
