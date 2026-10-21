# The development PC, with the same compiler family as the phone: protoc (it
# must run here) and the host tests. Same flags as the phone where they
# matter, so a host pass means something for the device.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 6.3)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
if(NOT DEFINED ENV{LLVM_MINGW})
  set(ENV{LLVM_MINGW} C:/tools/llvm-mingw-20261006-msvcrt-x86_64)
endif()
file(TO_CMAKE_PATH "$ENV{LLVM_MINGW}" SUP_LLVM_MINGW)   # cmd hands it over with backslashes
set(CMAKE_C_COMPILER   ${SUP_LLVM_MINGW}/bin/x86_64-w64-mingw32-clang.exe)
set(CMAKE_CXX_COMPILER ${SUP_LLVM_MINGW}/bin/x86_64-w64-mingw32-clang++.exe)
set(CMAKE_RC_COMPILER  ${SUP_LLVM_MINGW}/bin/x86_64-w64-mingw32-windres.exe)
set(CMAKE_AR           ${SUP_LLVM_MINGW}/bin/llvm-ar.exe)
set(CMAKE_RANLIB       ${SUP_LLVM_MINGW}/bin/llvm-ranlib.exe)
set(CMAKE_STRIP        ${SUP_LLVM_MINGW}/bin/llvm-strip.exe)
set(CMAKE_C_FLAGS_INIT   "-D_WIN32_WINNT=0x0603 -DWINVER=0x0603")
set(CMAKE_CXX_FLAGS_INIT "-D_WIN32_WINNT=0x0603 -DWINVER=0x0603")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(SUP_TARGET_PHONE OFF CACHE BOOL "Building for the phone" FORCE)
