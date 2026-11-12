# SupCore: everything llvm-mingw builds (spec §5, §10). The app is MSBuild - a
# WP8.1 appx needs the XAML compiler, the manifest and signing - and MSVC 2013
# cannot compile baileys-cpp (C++20), so the core is its own CMake tree, driven
# from the solution by SupCore.vcxproj (a Makefile project) through build.cmd.
#
# Products, per platform, in ${SUP_OUT} (SupCore\out\<Platform>\<Config>):
#   SupCore.dll  + SupCore.lib   the core; the .lib is an import library for
#   sqlite3.dll  + sqlite3.lib   MSVC, made by llvm-dlltool from the .def lld
#                                writes, as EchoHelper makes lib/appimports
#   cacert.pem                   Mozilla's bundle, packaged by the app
cmake_minimum_required(VERSION 3.24)
project(SupCore LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_filename_component(SUP_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
set(SUP_ROOT ${SUP_ROOT} CACHE INTERNAL "")
include(${SUP_ROOT}/build/toolchain/phone.cmake)
set(SUP_OUT ${CMAKE_BINARY_DIR}/bin CACHE PATH "Where the products are gathered")
file(TO_CMAKE_PATH "${SUP_OUT}" SUP_OUT)   # cmd hands it over with backslashes
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${SUP_OUT})

add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

# Release (build.cmd <platform> Release: the package that ships) - as fast and
# as small as the toolchain makes it, as Sup for MeeGo's n9-release: -O3,
# link-time optimisation across the core, baileys-cpp and everything vendored
# (mbedTLS, yyjson, opus, ... - the targets made after this - and zlib and
# protobuf, built as ExternalProjects with the same flags, deps/), every
# function and object in its own section so lld drops what nothing reaches
# (--gc-sections: only the C ABI is exported, SUP_API) and folds identical
# code (--icf=safe: not functions whose address is taken), symbols stripped
# (phone_link). No -mcpu: WP8.1 runs on Krait and Cortex-A7 alike - the
# ARMv7 + NEON the platform guarantees is what the triple already targets.
# Debug builds RelWithDebInfo (-O2 -g), unchanged.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  include(CheckIPOSupported)
  check_ipo_supported(RESULT sup_ipo OUTPUT sup_ipo_why LANGUAGES C CXX)
  if(NOT sup_ipo)
    message(FATAL_ERROR "LTO not supported by the toolchain: ${sup_ipo_why}")
  endif()
  set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
  set(SUP_RELEASE_FLAGS "-O3 -DNDEBUG -ffunction-sections -fdata-sections")
  set(CMAKE_C_FLAGS_RELEASE "${SUP_RELEASE_FLAGS}")
  set(CMAKE_CXX_FLAGS_RELEASE "${SUP_RELEASE_FLAGS}")
  add_link_options(-Wl,--gc-sections -Wl,--icf=safe)
endif()

add_subdirectory(${SUP_ROOT}/deps deps)

# What builds with a stack protector stays out of the LTO on ARM: lld codegens
# LTO for ARM COFF as PIC (static only on i386), and there LLVM reaches the
# stack guard as movw/movt of "__stack_chk_guard - pc", which ARM COFF has no
# relocation for - "Cannot represent this expression" at the link. First it
# was libopus alone; since baileys-cpp hardens every target of its tree in
# Release (-fstack-protector-strong, cmake/Sanitizers.cmake) it is all of
# them. Compiled the usual way (static model) they are fine, and keep the
# protector: this is the code that parses what comes off the network. Still
# -O3, own sections, GC'd and folded; the LTO is left across Sup's own core,
# zlib and protobuf.
if(CMAKE_BUILD_TYPE STREQUAL "Release" AND SUP_PHONE_ARCH STREQUAL "arm")
  foreach(_guarded opus baileys-cpp baileys_sctp baileys_mlow wa_proto monocypher qrcodegen stb yyjson)
    if(TARGET ${_guarded})
      set_property(TARGET ${_guarded} PROPERTY INTERPROCEDURAL_OPTIMIZATION OFF)
    endif()
  endforeach()
endif()

# import_lib(<target>): <name>.lib for MSVC from the .def lld writes for the
# DLL. x86 needs no -k: every export is __cdecl (SUP_CALL, SQLite's default),
# so llvm-dlltool's leading underscore is exactly MSVC's decoration.
if(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86")
  set(SUP_DLLTOOL_MACHINE i386)
elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")  # the host tests' tree
  set(SUP_DLLTOOL_MACHINE i386:x86-64)
else()
  set(SUP_DLLTOOL_MACHINE arm)
endif()
file(TO_CMAKE_PATH "$ENV{LLVM_MINGW}" _mingw)
set(SUP_DLLTOOL ${_mingw}/bin/llvm-dlltool.exe)
function(import_lib target)
  set(_def ${CMAKE_BINARY_DIR}/${target}.def)
  target_link_options(${target} PRIVATE -Wl,--output-def,${_def})
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${SUP_DLLTOOL} -m ${SUP_DLLTOOL_MACHINE} -d ${_def} -D ${target}.dll -l ${SUP_OUT}/${target}.lib
    VERBATIM)
endfunction()

# ---- sqlite3.dll: one SQLite per process (spec §6), Sup's options. The plain
# Win32 file layer: SQLITE_OS_WINRT is gone, and the phone exports what it uses
# (check_imports proves it).
add_library(sqlite3 SHARED ${SUP_ROOT}/deps/sqlite/sqlite3.c)
set_target_properties(sqlite3 PROPERTIES PREFIX "")
target_include_directories(sqlite3 PUBLIC ${SUP_ROOT}/deps/sqlite)
target_compile_definitions(sqlite3 PRIVATE "SQLITE_API=__declspec(dllexport)"
  SQLITE_THREADSAFE=2 SQLITE_DEFAULT_WAL_SYNCHRONOUS=1 SQLITE_DEFAULT_MEMSTATUS=0 SQLITE_DQS=0
  SQLITE_OMIT_DEPRECATED SQLITE_OMIT_LOAD_EXTENSION SQLITE_OMIT_SHARED_CACHE
  SQLITE_LIKE_DOESNT_MATCH_BLOBS SQLITE_USE_ALLOCA SQLITE_ENABLE_FTS5)
target_compile_options(sqlite3 PRIVATE -w)
import_lib(sqlite3)
phone_link(sqlite3)

# ---- libwebp 1.4.0 (deps/libwebp): stickers are WebP and WinRT 8.1 decodes
# none - the core makes them PNG (chat/sticker). The libraries alone, no
# threads (its Win32 path wants condition variables the phone's loader
# checks; one sticker at a time needs none). SIMD stays on: off, it adds
# -mno-sse2, which x86_64 (the host tests) cannot compile; on, libwebp picks
# its code by the CPU at run time.
set(WEBP_BUILD_ANIM_UTILS OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_CWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_DWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_GIF2WEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_IMG2WEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_VWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_WEBPINFO OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_LIBWEBPMUX OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_WEBPMUX OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
set(WEBP_USE_THREAD OFF CACHE BOOL "" FORCE)
set(WEBP_ENABLE_SIMD ON CACHE BOOL "" FORCE)
add_subdirectory(${SUP_ROOT}/deps/libwebp libwebp EXCLUDE_FROM_ALL)

# ---- supcore: every source of the core but the C ABI - Sup's common and core,
# its daemon as host/ - one static library that SupCore.dll and the host tests
# (tests/) both link. Include roots are Sup's: common/ ("db/db.h"), the core's
# own folder ("store/writer.h"), Shared/ ("wire/protocol.h").
add_library(supcore STATIC
  common/db/db.cpp
  common/db/display.cpp
  common/log/log.cpp
  common/paths.cpp
  common/threading/thread.cpp
  auth/authstore.cpp
  chat/files.cpp
  chat/messenger.cpp
  chat/voicenote.cpp
  chat/sticker.cpp
  notify/alerts.cpp
  tile/render.cpp
  tile/tilestate.cpp
  tile/tiles.cpp
  ops/lane.cpp
  ingest/ingest.cpp
  session/heartbeat.cpp
  session/policy.cpp
  session/session.cpp
  store/records.cpp
  store/schema.cpp
  store/writer.cpp
  call/callbook.cpp
  call/mediabridge.cpp
  call/calls.cpp
  host/corehost.cpp
  host/dispatcher.cpp
  host/selftest.cpp
  host/selftest_net.cpp
  ${SUP_ROOT}/Shared/wire/wire.cpp
  ${SUP_ROOT}/Shared/wire/protocol.cpp)
target_include_directories(supcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR} ${SUP_ROOT}/Shared)
target_compile_definitions(supcore PUBLIC SUP_CORE_BUILD)
target_compile_options(supcore PRIVATE -Wall -Wextra)
target_link_libraries(supcore PUBLIC baileys::baileys-cpp sqlite3 PRIVATE opus webpdemux webp stb)  # chat/voicenote, chat/sticker
# tile/render: Direct2D on Direct3D 11, DirectWrite, WIC (the phone's own, first on the line:
# phone_link); WhatsApp's chat-list icons compiled in by #embed.
target_link_libraries(supcore PRIVATE d2d1 d3d11 dwrite windowscodecs ole32 uuid)
set_source_files_properties(tile/render.cpp PROPERTIES COMPILE_OPTIONS "--embed-dir=${SUP_ROOT}/Sup/Assets/Wa;-Wno-c23-extensions")

# ---- SupCore.dll
add_library(SupCore SHARED api.cpp)
set_target_properties(SupCore PROPERTIES PREFIX "")
target_compile_options(SupCore PRIVATE -Wall -Wextra)
target_link_libraries(SupCore PRIVATE supcore)
import_lib(SupCore)
phone_link(SupCore LOCAL $<TARGET_FILE:sqlite3>)

add_custom_target(supcore_all ALL DEPENDS SupCore sqlite3
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SUP_CACERT_PEM} ${SUP_OUT}/cacert.pem
  VERBATIM)
