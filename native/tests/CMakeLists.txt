# Host tests (desktop x64): BaileysCPP's own GoogleTest suite and WaCore's
# tests, built with MSVC against the dependencies WaCore.dll is built with.
#
# Use native\build-tests.cmd: it sets up the compiler and configures this into
# native\build\tests-desktop-x64, apart from build.cmd's trees.
#
# Why not BaileysCPP's own CMakeLists.txt with BAILEYS_BUILD_TESTS=ON (as
# EchoHelper's host tree does with llvm-mingw): it puts its mbedTLS
# configuration (third_party/mbedtls_user_config.h: MBEDTLS_THREADING_PTHREAD)
# on every target it builds, and MSVC has no pthreads. WaCore's mbedTLS is
# configured by native/mbedtls/wa_mbedtls_config.h (SRW locks) instead, and
# that is what the tests should run on. So the library and its dependencies
# are built here the way native/CMakeLists.txt builds them for
# WA_PLATFORM=desktop (same sources, same options and defines), and
# BaileysCPP's tests/CMakeLists.txt is added on top of those targets: its test
# list, names and timeouts stay BaileysCPP's. See README.md.
cmake_minimum_required(VERSION 3.21)
cmake_policy(SET CMP0091 NEW)  # CMAKE_MSVC_RUNTIME_LIBRARY
project(whatsapp-native-tests LANGUAGES C CXX)

if(NOT MSVC)
  message(FATAL_ERROR "native/tests is the MSVC host build (build-tests.cmd)")
endif()

get_filename_component(WA_NATIVE ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
set(TP ${WA_NATIVE}/third_party)
set(BAILEYS ${TP}/BaileysCPP)
set(BTP ${BAILEYS}/third_party)
set(WA_PROTOC "${WA_NATIVE}/.tools/protoc/bin/protoc.exe" CACHE FILEPATH
    "protoc 21.12 for the build host (tools/fetch-tools.ps1 puts it here)")

foreach(_marker googletest/CMakeLists.txt IXWebSocket/CMakeLists.txt mbedtls/framework/CMakeLists.txt)
  if(NOT EXISTS ${BTP}/${_marker})
    message(FATAL_ERROR "BaileysCPP/third_party/${_marker} is missing:\n"
                        "  git -C native/third_party/BaileysCPP submodule update --init --depth 1 third_party/googletest third_party/IXWebSocket")
  endif()
endforeach()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# ------------------------------------------- native/CMakeLists.txt, desktop
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
add_compile_definitions(_WIN32_WINNT=0x0A00 WA_DESKTOP=1)
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS
                        _WINSOCK_DEPRECATED_NO_WARNINGS UNICODE _UNICODE)
add_compile_options(/utf-8 /bigobj /MP /W3 /wd4244 /wd4267 /wd4996 /wd4146 /wd4018 /wd4305 /wd4101)
string(APPEND CMAKE_CXX_FLAGS " /EHsc /Zc:__cplusplus")
# WAProto's WebSubPlatform::WIN32 (see native/CMakeLists.txt).
string(REPLACE "/DWIN32" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
string(REPLACE "/DWIN32" "" CMAKE_C_FLAGS "${CMAKE_C_FLAGS}")

# zlib
set(ZLIB_DIR ${TP}/zlib)
add_library(wa_zlib STATIC
  ${ZLIB_DIR}/adler32.c ${ZLIB_DIR}/compress.c ${ZLIB_DIR}/crc32.c ${ZLIB_DIR}/deflate.c
  ${ZLIB_DIR}/infback.c ${ZLIB_DIR}/inffast.c ${ZLIB_DIR}/inflate.c ${ZLIB_DIR}/inftrees.c
  ${ZLIB_DIR}/trees.c ${ZLIB_DIR}/uncompr.c ${ZLIB_DIR}/zutil.c)
target_include_directories(wa_zlib PUBLIC ${ZLIB_DIR})
target_compile_definitions(wa_zlib PRIVATE NO_GZIP_FILES)
# BaileysCPP's tests link ZLIB::ZLIB, and IXWebSocket does find_package(ZLIB):
# both get this one (FindZLIB keeps an existing ZLIB::ZLIB target).
add_library(ZLIB::ZLIB ALIAS wa_zlib)
set(ZLIB_INCLUDE_DIR ${ZLIB_DIR} CACHE PATH "" FORCE)
set(ZLIB_LIBRARY wa_zlib CACHE STRING "" FORCE)

# protobuf 21.12, full runtime, no protoc (the host protoc of the same version)
set(protobuf_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_CONFORMANCE OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_PROTOC_BINARIES OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_LIBPROTOC OFF CACHE BOOL "" FORCE)
set(protobuf_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(protobuf_WITH_ZLIB OFF CACHE BOOL "" FORCE)
set(protobuf_INSTALL OFF CACHE BOOL "" FORCE)
set(protobuf_DISABLE_RTTI OFF CACHE BOOL "" FORCE)
set(protobuf_MSVC_STATIC_RUNTIME OFF CACHE BOOL "" FORCE)
add_subdirectory(${TP}/protobuf ${CMAKE_BINARY_DIR}/protobuf EXCLUDE_FROM_ALL)

set(WA_PROTO_OUT ${CMAKE_BINARY_DIR}/proto)
file(MAKE_DIRECTORY ${WA_PROTO_OUT})
add_custom_command(
  OUTPUT ${WA_PROTO_OUT}/WAProto.pb.cc ${WA_PROTO_OUT}/WAProto.pb.h
  COMMAND "${WA_PROTOC}" --cpp_out=${WA_PROTO_OUT} -I${BAILEYS}/proto ${BAILEYS}/proto/WAProto.proto
  DEPENDS ${BAILEYS}/proto/WAProto.proto
  COMMENT "protoc WAProto.proto")

# mbedTLS with WaCore's configuration: SRW-lock threading (MBEDTLS_THREADING_ALT).
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(GEN_FILES OFF CACHE BOOL "" FORCE)
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE BOOL "" FORCE)
set(MBEDTLS_USER_CONFIG_FILE ${WA_NATIVE}/mbedtls/wa_mbedtls_config.h CACHE FILEPATH "" FORCE)
add_subdirectory(${BTP}/mbedtls ${CMAKE_BINARY_DIR}/mbedtls EXCLUDE_FROM_ALL)
target_include_directories(mbedcrypto PUBLIC ${WA_NATIVE}/mbedtls)
target_sources(mbedcrypto PRIVATE ${WA_NATIVE}/mbedtls/wa_threading.c)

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
set(OPUS_DISABLE_INTRINSICS ON CACHE BOOL "" FORCE)
set(HAVE_LIBM FALSE CACHE INTERNAL "")
add_subdirectory(${BTP}/opus ${CMAKE_BINARY_DIR}/opus EXCLUDE_FROM_ALL)

# BaileysCPP as WaCore.dll has it: every src/*.cpp but the Media Foundation and
# GStreamer thumbnailers, BAILEYS_HAS_OPUS, BAILEYS_NO_MEDIA_FOUNDATION. Named
# baileys-cpp, the target BaileysCPP's tests/CMakeLists.txt links. The
# NO_MEDIA_FOUNDATION define is public here: test_media checks for the
# thumbnailer that it turns off.
file(GLOB_RECURSE BAILEYS_SOURCES CONFIGURE_DEPENDS ${BAILEYS}/src/*.cpp)
list(FILTER BAILEYS_SOURCES EXCLUDE REGEX "video_thumbnail_(mf|gstreamer)\\.cpp$")
add_library(baileys-cpp STATIC ${BAILEYS_SOURCES} ${WA_PROTO_OUT}/WAProto.pb.cc)
target_include_directories(baileys-cpp PUBLIC ${BAILEYS}/src ${WA_PROTO_OUT})
target_link_libraries(baileys-cpp
  PUBLIC libprotobuf yyjson ws2_32
  PRIVATE mbedtls mbedx509 mbedcrypto monocypher wa_zlib stb opus)
target_compile_definitions(baileys-cpp PRIVATE BAILEYS_HAS_OPUS=1 PUBLIC BAILEYS_NO_MEDIA_FOUNDATION)
set_source_files_properties(${WA_PROTO_OUT}/WAProto.pb.cc PROPERTIES COMPILE_OPTIONS "/W0")
target_compile_options(baileys-cpp PRIVATE /wd4251 /wd4275 /wd4065)

# SQLite, as native/CMakeLists.txt builds it.
add_library(wa_sqlite STATIC ${WA_NATIVE}/sqlite/sqlite3_win32.c)
target_include_directories(wa_sqlite PUBLIC ${TP}/sqlite)
target_compile_definitions(wa_sqlite PRIVATE
  SQLITE_OS_WIN=1 SQLITE_WIN32_NO_ANSI
  SQLITE_THREADSAFE=2 SQLITE_DEFAULT_MEMSTATUS=0 SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
  SQLITE_DQS=0 SQLITE_OMIT_LOAD_EXTENSION SQLITE_OMIT_DEPRECATED SQLITE_OMIT_SHARED_CACHE
  SQLITE_LIKE_DOESNT_MATCH_BLOBS SQLITE_USE_ALLOCA SQLITE_ENABLE_FTS5
  SQLITE_MAX_WORKER_THREADS=0 SQLITE_TEMP_STORE=2)
target_compile_options(wa_sqlite PRIVATE /Gy)

# WaCore's sources as a static library: the C API (wa_core.h) and the
# internals the tests look at (net_config, Store, Json), compiled as for
# WaCore.dll (WACORE_BUILD: the exports are dllexport, harmless in an EXE).
file(GLOB WACORE_SOURCES CONFIGURE_DEPENDS ${WA_NATIVE}/WaCore/src/*.cpp)
add_library(wacore_static STATIC ${WACORE_SOURCES})
target_include_directories(wacore_static PUBLIC ${WA_NATIVE}/WaCore/include ${WA_NATIVE}/WaCore/src)
target_link_libraries(wacore_static PUBLIC baileys-cpp mbedcrypto qrcodegen wa_sqlite wa_zlib opus
  bcrypt crypt32)
target_compile_definitions(wacore_static PUBLIC WACORE_BUILD)

# ------------------------------------------------------- test-only third party
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
add_subdirectory(${BTP}/googletest ${CMAKE_BINARY_DIR}/googletest EXCLUDE_FROM_ALL)

# IXWebSocket: the fake WA server's WebSocket/HTTP servers (test_e2e, test_net),
# TLS on the mbedTLS above, as BaileysCPP's third_party/CMakeLists.txt sets it up.
set(USE_TLS ON CACHE BOOL "" FORCE)
set(USE_MBED_TLS ON CACHE BOOL "" FORCE)
set(IXWEBSOCKET_INSTALL OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FOUND TRUE)
set(MBEDTLS_INCLUDE_DIRS ${BTP}/mbedtls/include)
set(MBEDTLS_LIBRARIES mbedtls mbedx509 mbedcrypto)
add_subdirectory(${BTP}/IXWebSocket ${CMAKE_BINARY_DIR}/IXWebSocket EXCLUDE_FROM_ALL)
target_compile_definitions(ixwebsocket PRIVATE IXWEBSOCKET_USE_MBED_TLS_MIN_VERSION_3)

# ---------------------------------------------------------------- the tests
enable_testing()

# What BaileysCPP's tests/CMakeLists.txt expects from its top-level file.
set(BAILEYS_WITH_OPUS ON)
function(baileys_set_warnings target)
  # BAILEYS_WARNINGS is off, as when BaileysCPP is not the top-level project.
endfunction()
add_subdirectory(${BAILEYS}/tests ${CMAKE_BINARY_DIR}/baileys-tests)
# test_net connects to "localhost" over and over. Windows resolves that to ::1
# first, where its servers (bound to 127.0.0.1) do not listen, and reports a
# refused connection only after retrying the SYN for ~2 s, so every such
# connection costs 2 s before 127.0.0.1 is tried. All of test_net passes, in
# about 200 s: past the 120 s BaileysCPP gives it.
set_tests_properties(net DIRECTORY ${BAILEYS}/tests PROPERTIES TIMEOUT 480)

# WaCore's own tests.
add_executable(wacore_tests wacore_tests.cpp)
target_link_libraries(wacore_tests PRIVATE wacore_static opus GTest::gtest_main)
add_test(NAME wacore COMMAND wacore_tests)

# ---- the store and the event-ingest rules (Sup's tst_ingest, tst_records,
# tst_store on our code): in the same program.
target_sources(wacore_tests PRIVATE wacore_store_tests.cpp)

# Every test program installs mbedTLS's locks before main() (WaCore.dll does
# it while it loads, in net_config.cpp): without them every mbedTLS lock fails.
get_property(_baileys_tests DIRECTORY ${BAILEYS}/tests PROPERTY BUILDSYSTEM_TARGETS)
foreach(_t IN LISTS _baileys_tests wacore_tests)
  get_target_property(_type ${_t} TYPE)
  if(_type STREQUAL "EXECUTABLE")
    target_sources(${_t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls_threads_init.cpp)
  endif()
endforeach()

# WaCore's connection loop: the pure disconnect policy, and a real Client
# against BaileysCPP's fake WhatsApp server (its tests/fake_wa_server.h, on
# IXWebSocket - the same as test_e2e). A program of its own, beside wacore_tests.
add_executable(wacore_session_tests wacore_session_tests.cpp ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls_threads_init.cpp)
target_include_directories(wacore_session_tests PRIVATE ${BAILEYS}/tests)
target_link_libraries(wacore_session_tests PRIVATE wacore_static ixwebsocket mbedtls mbedx509 mbedcrypto wa_zlib
  GTest::gtest_main)
add_test(NAME wacore_session COMMAND wacore_session_tests)
set_tests_properties(wacore_session PROPERTIES TIMEOUT 300)

# WaCore's media reads (video streams, downloads) against a scripted local
# HTTP server (BaileysCPP's tests/net_test_util.h) and, connected, the fake
# WhatsApp server. A program of its own.
add_executable(wacore_media_tests wacore_media_tests.cpp ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls_threads_init.cpp)
target_include_directories(wacore_media_tests PRIVATE ${BAILEYS}/tests)
target_link_libraries(wacore_media_tests PRIVATE wacore_static ixwebsocket mbedtls mbedx509 mbedcrypto wa_zlib
  GTest::gtest_main)
add_test(NAME wacore_media COMMAND wacore_media_tests)
set_tests_properties(wacore_media PROPERTIES TIMEOUT 300)

# ---- actions (Sup's Messenger ported: the outbox, receipts, keys, transfers,
# profile, stickers). The rules and the store's v6 in wacore_tests; a real
# Client against the fake WhatsApp server and a fake media CDN in a program
# of its own.
target_sources(wacore_tests PRIVATE wacore_actions_tests.cpp)
add_executable(wacore_actions_tests wacore_actions_e2e_tests.cpp ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls_threads_init.cpp)
target_include_directories(wacore_actions_tests PRIVATE ${BAILEYS}/tests)
target_link_libraries(wacore_actions_tests PRIVATE wacore_static ixwebsocket mbedtls mbedx509 mbedcrypto wa_zlib
  GTest::gtest_main)
add_test(NAME wacore_actions COMMAND wacore_actions_tests)
set_tests_properties(wacore_actions PROPERTIES TIMEOUT 300)

