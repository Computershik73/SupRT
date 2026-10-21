# The WP8.1 emulator (the same system on x86) through llvm-mingw's msvcrt release. The device has msvcrt.dll and
# no UCRT - hence msvcrt, not ucrt; there is no KERNEL32.dll either, which
# phone.cmake handles at link time. Every image built with this file goes
# through phone_link().
#
# Images say 6.2, not 6.3 (--subsystem sets both the OS and the subsystem
# version): the emulator's loader refuses a package DLL that says 6.3 -
# 0xC000007B, ERROR_BAD_EXE_FORMAT from LoadPackagedLibrary - although the
# emulator is NT 6.3.9651; 6.2 and 6.0 load. Single-variable probe DLLs proved
# it (the COFF symbol table and the APPCONTAINER flag made no difference).
# 6.2 is what MSVC's v120_wp81 writes into Sup.exe. The ARM device takes 6.3.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 6.3)
set(CMAKE_SYSTEM_PROCESSOR x86)
if(NOT DEFINED ENV{LLVM_MINGW})
  set(ENV{LLVM_MINGW} C:/tools/llvm-mingw-20261006-msvcrt-x86_64)
endif()
file(TO_CMAKE_PATH "$ENV{LLVM_MINGW}" SUP_LLVM_MINGW)   # cmd hands it over with backslashes
set(CMAKE_C_COMPILER   ${SUP_LLVM_MINGW}/bin/i686-w64-mingw32-clang.exe)
set(CMAKE_CXX_COMPILER ${SUP_LLVM_MINGW}/bin/i686-w64-mingw32-clang++.exe)
set(CMAKE_RC_COMPILER  ${SUP_LLVM_MINGW}/bin/i686-w64-mingw32-windres.exe)
set(CMAKE_AR           ${SUP_LLVM_MINGW}/bin/llvm-ar.exe)
set(CMAKE_RANLIB       ${SUP_LLVM_MINGW}/bin/llvm-ranlib.exe)
set(CMAKE_STRIP        ${SUP_LLVM_MINGW}/bin/llvm-strip.exe)
set(CMAKE_C_FLAGS_INIT   "-D_WIN32_WINNT=0x0603 -DWINVER=0x0603")
set(CMAKE_CXX_FLAGS_INIT "-D_WIN32_WINNT=0x0603 -DWINVER=0x0603")
# -static: libc++, libunwind and winpthreads go into the image.
set(CMAKE_EXE_LINKER_FLAGS_INIT    "-static -Wl,--subsystem,console:6.2")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-static -Wl,--subsystem,windows:6.2")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(SUP_TARGET_PHONE ON CACHE BOOL "Building for the phone" FORCE)
set(SUP_PHONE_ARCH x86 CACHE STRING "arm or x86: which lib/phone* to link" FORCE)
