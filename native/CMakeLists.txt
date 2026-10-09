# Native part of the WhatsApp client: BaileysCPP behind a flat C API
# (WaCore.dll), plus the media helpers taken over from Lovit-WP
# (LovitWebP.dll, LovitLottie.dll).
#
# One source tree, three kinds of binaries, picked with -DWA_PLATFORM=:
#
#   wp81     Windows Phone 8.1 (ARM / x86 emulator). The phone only has the
#            VS2013 runtime (msvcr120_app) and BaileysCPP is C++20, so the
#            CRT and STL are linked in statically from VS2022, and every import
#            goes through the phone's API sets (WindowsPhoneCore.lib). The
#            handful of Win32 calls the static CRT wants and the phone lacks
#            are provided by wp81/wp81_shims.c.
#   uwp      Windows 10 (Mobile and desktop): the regular UWP runtime
#            (vcruntime140_app), WindowsApp.lib.
#   desktop  plain Win32, for the test programs in tools/ on this machine.
#
# Use build.cmd rather than calling this directly: it sets up the compiler
# environment for the platform/architecture pair.
cmake_minimum_required(VERSION 3.21)
cmake_policy(SET CMP0091 NEW)  # CMAKE_MSVC_RUNTIME_LIBRARY
project(whatsapp-native VERSION 0.1.0 LANGUAGES C CXX)

set(WA_PLATFORM "desktop" CACHE STRING "wp81 | uwp | desktop")
set_property(CACHE WA_PLATFORM PROPERTY STRINGS wp81 uwp desktop)
set(WA_PROTOC "${CMAKE_CURRENT_SOURCE_DIR}/.tools/protoc/bin/protoc.exe" CACHE FILEPATH
    "protoc 21.12 for the build host (tools/fetch-tools.ps1 puts it here)")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE OFF)

# Every DLL/EXE lands next to the others (build.cmd stages them from here).
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

set(TP ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
set(BAILEYS ${TP}/BaileysCPP)

# ------------------------------------------------------------ platform flags
if(WA_PLATFORM STREQUAL "wp81")
  # Static CRT: there is no VS2022 runtime package for Windows Phone 8.1.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_definitions(WINAPI_FAMILY=WINAPI_FAMILY_APP _WIN32_WINNT=0x0603 WA_WP81=1)
elseif(WA_PLATFORM STREQUAL "uwp")
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
  add_compile_definitions(WINAPI_FAMILY=WINAPI_FAMILY_APP _WIN32_WINNT=0x0A00 WA_UWP=1)
else()
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
  add_compile_definitions(_WIN32_WINNT=0x0A00 WA_DESKTOP=1)
endif()
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS
                        _WINSOCK_DEPRECATED_NO_WARNINGS UNICODE _UNICODE)
# /utf-8: sources carry Russian comments and UTF-8 literals.
# /bigobj: the generated WAProto.pb.cc is huge.
add_compile_options(/utf-8 /bigobj /MP /W3 /wd4244 /wd4267 /wd4996 /wd4146 /wd4018 /wd4305 /wd4101)
string(APPEND CMAKE_CXX_FLAGS " /EHsc /Zc:__cplusplus")
# CMake's default /DWIN32 collides with WAProto's WebSubPlatform::WIN32; the
# compiler's own _WIN32 is what every library here checks.
string(REPLACE "/DWIN32" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
string(REPLACE "/DWIN32" "" CMAKE_C_FLAGS "${CMAKE_C_FLAGS}")

# Every DLL of an app package: app container, ASLR, DEP.
set(WA_DLL_LINK_FLAGS "/DYNAMICBASE /NXCOMPAT /OPT:REF /OPT:ICF")
if(NOT WA_PLATFORM STREQUAL "desktop")
  string(APPEND WA_DLL_LINK_FLAGS " /APPCONTAINER")
endif()
if(WA_PLATFORM STREQUAL "wp81")
  # kernel32/ole32/user32 do not exist in the phone's app container: the
  # API-set import library covers the allowed subset.
  string(APPEND WA_DLL_LINK_FLAGS
    " /NODEFAULTLIB:kernel32.lib /NODEFAULTLIB:ole32.lib /NODEFAULTLIB:user32.lib"
    " /NODEFAULTLIB:advapi32.lib /NODEFAULTLIB:msvcrt.lib /NODEFAULTLIB:msvcprt.lib /NODEFAULTLIB:vcruntime.lib /NODEFAULTLIB:ucrt.lib")
endif()
if(NOT WA_PLATFORM STREQUAL "desktop")
  # CMake would add kernel32.lib user32.lib ... to every link: an app
  # container (and the phone's kit) has only the API-set libraries.
  set(CMAKE_C_STANDARD_LIBRARIES "" CACHE STRING "" FORCE)
  set(CMAKE_CXX_STANDARD_LIBRARIES "" CACHE STRING "" FORCE)
endif()
# Nothing here uses pthreads; with try_compile building static libraries
# FindThreads would settle on "-lpthreads".
add_library(Threads::Threads INTERFACE IMPORTED)
set(Threads_FOUND TRUE)
set(CMAKE_THREAD_LIBS_INIT "")

function(wa_platform_link target)
  set_property(TARGET ${target} APPEND_STRING PROPERTY LINK_FLAGS " ${WA_DLL_LINK_FLAGS}")
  if(WA_PLATFORM STREQUAL "wp81")
    target_sources(${target} PRIVATE ${WA_WP81_SHIMS})
    target_link_libraries(${target} PRIVATE WindowsPhoneCore.lib runtimeobject.lib ws2_32.lib)
  elseif(WA_PLATFORM STREQUAL "uwp")
    target_link_libraries(${target} PRIVATE WindowsApp.lib ws2_32.lib)
  else()
    target_link_libraries(${target} PRIVATE ws2_32.lib bcrypt.lib crypt32.lib)
  endif()
endfunction()

# Compiled into every DLL of the wp81 build (see wp81/wp81_shims.c).
set(WA_WP81_SHIMS ${CMAKE_CURRENT_SOURCE_DIR}/wp81/wp81_shims.c ${CMAKE_CURRENT_SOURCE_DIR}/wp81/wp81_random.cpp)

# ------------------------------------------------------------------- zlib
set(ZLIB_DIR ${TP}/zlib)
add_library(wa_zlib STATIC
  ${ZLIB_DIR}/adler32.c ${ZLIB_DIR}/compress.c ${ZLIB_DIR}/crc32.c ${ZLIB_DIR}/deflate.c
  ${ZLIB_DIR}/infback.c ${ZLIB_DIR}/inffast.c ${ZLIB_DIR}/inflate.c ${ZLIB_DIR}/inftrees.c
  ${ZLIB_DIR}/trees.c ${ZLIB_DIR}/uncompr.c ${ZLIB_DIR}/zutil.c)
target_include_directories(wa_zlib PUBLIC ${ZLIB_DIR})
target_compile_definitions(wa_zlib PRIVATE NO_GZIP_FILES)

# --------------------------------------------------------------- protobuf
# 21.12: the last release without abseil. Full runtime (BaileysCPP uses
# reflection), no protoc: the host protoc of the same version generates code.
set(protobuf_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_CONFORMANCE OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_PROTOC_BINARIES OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_LIBPROTOC OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(protobuf_WITH_ZLIB OFF CACHE BOOL "" FORCE)
set(protobuf_INSTALL OFF CACHE BOOL "" FORCE)
set(protobuf_DISABLE_RTTI OFF CACHE BOOL "" FORCE)
if(WA_PLATFORM STREQUAL "wp81")
  set(protobuf_MSVC_STATIC_RUNTIME ON CACHE BOOL "" FORCE)
else()
  set(protobuf_MSVC_STATIC_RUNTIME OFF CACHE BOOL "" FORCE)
endif()
add_subdirectory(${TP}/protobuf ${CMAKE_BINARY_DIR}/protobuf EXCLUDE_FROM_ALL)

set(WA_PROTO_OUT ${CMAKE_BINARY_DIR}/proto)
file(MAKE_DIRECTORY ${WA_PROTO_OUT})
add_custom_command(
  OUTPUT ${WA_PROTO_OUT}/WAProto.pb.cc ${WA_PROTO_OUT}/WAProto.pb.h
  COMMAND "${WA_PROTOC}" --cpp_out=${WA_PROTO_OUT} -I${BAILEYS}/proto ${BAILEYS}/proto/WAProto.proto
  DEPENDS ${BAILEYS}/proto/WAProto.proto
  COMMENT "protoc WAProto.proto")

# ------------------------------------------------------------ BaileysCPP deps
set(BTP ${BAILEYS}/third_party)

# mbedTLS: crypto for BaileysCPP, and the TLS fallback when LovitTls.dll is
# not in the package (the x86 emulator has no OpenSSL build).
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(GEN_FILES OFF CACHE BOOL "" FORCE)
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE BOOL "" FORCE)
# Every platform: thread-safe mbedTLS on SRW locks; on wp81 also entropy from
# the Windows Runtime instead of BCryptGenRandom (mbedtls/wa_mbedtls_config.h).
set(MBEDTLS_USER_CONFIG_FILE ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls/wa_mbedtls_config.h CACHE FILEPATH "" FORCE)
add_subdirectory(${BTP}/mbedtls ${CMAKE_BINARY_DIR}/mbedtls EXCLUDE_FROM_ALL)
# threading_alt.h for everything that includes mbedTLS; the locks themselves.
target_include_directories(mbedcrypto PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls)
target_sources(mbedcrypto PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls/wa_threading.c)
if(WA_PLATFORM STREQUAL "wp81")
  # mbedTLS links bcrypt on every Windows; the phone has no bcrypt.
  foreach(tgt mbedcrypto mbedx509 mbedtls)
  foreach(prop LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
    get_target_property(_libs ${tgt} ${prop})
    if(_libs)
      list(REMOVE_ITEM _libs bcrypt)
      set_target_properties(${tgt} PROPERTIES ${prop} "${_libs}")
    endif()
  endforeach()
  endforeach()
endif()

set(YYJSON_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(${BTP}/yyjson ${CMAKE_BINARY_DIR}/yyjson EXCLUDE_FROM_ALL)

add_library(monocypher STATIC ${BTP}/monocypher/src/monocypher.c)
target_include_directories(monocypher PUBLIC ${BTP}/monocypher/src)

add_library(stb STATIC ${BTP}/stb_impl.c)
target_include_directories(stb SYSTEM PUBLIC ${BTP}/stb)

add_library(qrcodegen STATIC ${BTP}/qrcodegen/cpp/qrcodegen.cpp)
target_include_directories(qrcodegen PUBLIC ${BTP}/qrcodegen/cpp)

set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
# No run-time CPU detection: it needs IsProcessorFeaturePresent paths the
# phone does not export, and plain C decodes voice notes faster than real time.
set(OPUS_DISABLE_INTRINSICS ON CACHE BOOL "" FORCE)
# MSVC has no libm; with try_compile building static libraries (build.cmd)
# the check would wrongly find one and link "m.lib".
set(HAVE_LIBM FALSE CACHE INTERNAL "")
add_subdirectory(${BTP}/opus ${CMAKE_BINARY_DIR}/opus EXCLUDE_FROM_ALL)

# ------------------------------------------------------------- BaileysCPP
# Its own net layer (src/net: TCP, proxies, TLS on mbedTLS) replaced
# IXWebSocket; LovitTls.dll plugs in as its TLS provider from WaCore
# (WaCore/src/lovit_tls_stream.cpp).
file(GLOB_RECURSE BAILEYS_SOURCES CONFIGURE_DEPENDS ${BAILEYS}/src/*.cpp)
# Video thumbnails come from the app (the system's thumbnail of the file):
# no Media Foundation, no GStreamer, and no ffmpeg process - an app container
# cannot start one.
list(FILTER BAILEYS_SOURCES EXCLUDE REGEX "video_thumbnail_(mf|gstreamer)\.cpp$")
add_library(baileys STATIC ${BAILEYS_SOURCES} ${WA_PROTO_OUT}/WAProto.pb.cc)
target_include_directories(baileys PUBLIC ${BAILEYS}/src ${WA_PROTO_OUT})
target_link_libraries(baileys
  PUBLIC libprotobuf yyjson
  PRIVATE mbedtls mbedx509 mbedcrypto monocypher wa_zlib stb opus)
target_compile_definitions(baileys PRIVATE BAILEYS_HAS_OPUS=1 BAILEYS_NO_MEDIA_FOUNDATION
  $<$<NOT:$<STREQUAL:${WA_PLATFORM},desktop>>:BAILEYS_NO_PROCESSES>)
# WAProto.pb.cc: thousands of generated classes, no warnings worth reading.
set_source_files_properties(${WA_PROTO_OUT}/WAProto.pb.cc PROPERTIES COMPILE_OPTIONS "/W0")
target_compile_options(baileys PRIVATE /wd4251 /wd4275 /wd4065)

# ---------------------------------------------------------------- SQLite
# 3.53: no WinRT VFS, every platform builds the Win32 one, in the desktop API
# partition (sqlite/sqlite3_win32.c says why). SQLITE_WIN32_NO_ANSI and
# SQLITE_OMIT_LOAD_EXTENSION are required on wp81: GetTempPathA,
# CreateFileMappingA and LoadLibrary[AW] are not in WindowsPhoneCore.lib.
add_library(wa_sqlite STATIC ${CMAKE_CURRENT_SOURCE_DIR}/sqlite/sqlite3_win32.c)
target_include_directories(wa_sqlite PUBLIC ${TP}/sqlite)
target_compile_definitions(wa_sqlite PRIVATE
  SQLITE_OS_WIN=1 SQLITE_WIN32_NO_ANSI
  SQLITE_THREADSAFE=2 SQLITE_DEFAULT_MEMSTATUS=0 SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
  SQLITE_DQS=0 SQLITE_OMIT_LOAD_EXTENSION SQLITE_OMIT_DEPRECATED SQLITE_OMIT_SHARED_CACHE
  SQLITE_LIKE_DOESNT_MATCH_BLOBS SQLITE_USE_ALLOCA SQLITE_ENABLE_FTS5
  SQLITE_MAX_WORKER_THREADS=0 SQLITE_TEMP_STORE=2)
# /Gy: ARM link.exe stops on sqlite3.obj's one huge code section without it
# (LNK1322, QSD8960 erratum). Release has it through /O2; Debug does not.
target_compile_options(wa_sqlite PRIVATE /Gy)

# ----------------------------------------------------------------- WaCore
file(GLOB WACORE_SOURCES CONFIGURE_DEPENDS WaCore/src/*.cpp)
if(WACORE_SOURCES)
  add_library(WaCore SHARED ${WACORE_SOURCES})
  target_include_directories(WaCore PUBLIC WaCore/include PRIVATE WaCore/src)
  target_link_libraries(WaCore PRIVATE baileys mbedcrypto qrcodegen wa_sqlite wa_zlib opus)
  target_compile_definitions(WaCore PRIVATE WACORE_BUILD)
  wa_platform_link(WaCore)
endif()

# -------------------------------------------------------- Lovit media DLLs
foreach(dir LovitWebP LovitLottie)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/CMakeLists.txt)
    add_subdirectory(${dir})
  endif()
endforeach()

# ----------------------------------------------------- desktop test tools
if(WA_PLATFORM STREQUAL "desktop" AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tools/CMakeLists.txt)
  add_subdirectory(tools)
endif()
