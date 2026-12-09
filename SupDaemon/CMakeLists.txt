# SupDaemon: supd.exe, the background daemon (docs/superpowers/specs/
# 2026-10-27-background-daemon-design.md). Its own tree, next to SupCore's: it
# is a separate product - an NT service outside the app package - that uses
# the core only through its C ABI, as the app does: it links SupCore.lib from
# SupCore\out\<Platform>\<Config> (SupDaemon.vcxproj depends on SupCore in
# Sup.sln) and never the core's sources.
#
# Products, in ${SUP_OUT} (SupDaemon\out\ARM\<Config>), one folder to put on
# the phone: supd.exe, and beside it what it loads - SupCore.dll, sqlite3.dll
# and cacert.pem (supd reads it from its own folder).
#
# ARM only: the daemon is a phone/NT-service thing (SCM + CMD Injector on a
# real device, which the x86 emulator does not run), and an i686 EXE pulls CRT
# startup glue (__p___initenv/__p__commode/__p__fmode) the emulator's msvcrt
# does not export; build.cmd skips Win32. Host tests build these sources on
# desktop msvcrt (tests/CMakeLists.txt) and are unaffected.
cmake_minimum_required(VERSION 3.24)
project(SupDaemon LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_filename_component(SUP_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
include(${SUP_ROOT}/build/toolchain/phone.cmake)
set(SUP_OUT ${CMAKE_BINARY_DIR}/bin CACHE PATH "Where the products are gathered")
file(TO_CMAKE_PATH "${SUP_OUT}" SUP_OUT)   # cmd hands it over with backslashes
set(SUPCORE_OUT "" CACHE PATH "SupCore\\out\\<Platform>\\<Config>: SupCore.lib/.dll, sqlite3.dll, cacert.pem")
file(TO_CMAKE_PATH "${SUPCORE_OUT}" SUPCORE_OUT)
if(NOT EXISTS ${SUPCORE_OUT}/SupCore.lib)
  message(FATAL_ERROR "SupDaemon: no SupCore.lib in '${SUPCORE_OUT}' - build SupCore first")
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${SUP_OUT})

add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

# Release: SupCore's size flags (its CMakeLists says why) - every function in
# its own section, lld drops what nothing reaches and folds twins; phone_link
# strips. No LTO: a few small files, nothing for it to cross. The daemon lives
# around the clock, so what it maps is RAM taken from a 512 MB phone; most of
# it is SupCore.dll, measured on the device (plan task 8).
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG -ffunction-sections -fdata-sections")
  add_link_options(-Wl,--gc-sections -Wl,--icf=safe)
endif()

add_executable(supd supd.cpp service.cpp relay.cpp pipeclient.cpp toaster.cpp toastinfo.cpp
  ${SUP_ROOT}/Shared/wire/wire.cpp ${SUP_ROOT}/Shared/wire/protocol.cpp
  ${SUP_ROOT}/Shared/ipc/framestream.cpp)
target_include_directories(supd PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SUP_ROOT}/Shared)
target_compile_options(supd PRIVATE -Wall -Wextra)
# iphlpapi: Relay's network watch (NotifyIpInterfaceChange), from the phone's dump.
target_link_libraries(supd PRIVATE ${SUPCORE_OUT}/SupCore.lib ${SUP_ROOT}/lib/phone/iphlpapi.lib)
phone_link(supd LOCAL ${SUPCORE_OUT}/SupCore.dll ${SUPCORE_OUT}/sqlite3.dll)

add_custom_target(supd_all ALL DEPENDS supd
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SUPCORE_OUT}/SupCore.dll ${SUPCORE_OUT}/sqlite3.dll
          ${SUPCORE_OUT}/cacert.pem ${SUP_OUT}
  VERBATIM)
