# phone_link(<target> [LOCAL <image>...]): what every image for the phone (exe
# or dll) needs at link time. LOCAL: DLLs of our own package the target imports
# from (SupCore.dll -> sqlite3.dll); their exports count as present.
#
# There is no KERNEL32.dll on the phone. mingw's own import libs would name it,
# so the phone's import libs come first on the link line, and lld takes every
# symbol from the first library that defines it: KERNELBASE, NTDLL (the Rtl*
# unwinding entry points), KERNEL32LEGACY (GetActiveProcessorCount, behind
# hardware_concurrency), WS2_32 (baileys' win32 socket backend), BCRYPT
# (entropy), USERENV, SECHOST, COMBASE, Media Foundation (+ SHCORE) for
# baileys' video thumbnailer, and D2D1, D3D11, DWRITE, WINDOWSCODECS for the
# live tile's pictures (tile/render). A library nothing references adds no import.
#
# lib/phone was dumped from an ARM device; lib/phone-x86 is the same export
# lists made for the emulator (tools/make_phone_x86_libs.py).
# tools/check_imports.py then proves no import is left that the device does
# not export - a post-build step, so the build fails rather than the loader
# refusing the image without saying which import is missing.
get_filename_component(SUP_ROOT_ ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

function(phone_link target)
  if(NOT SUP_TARGET_PHONE)
    return()
  endif()
  cmake_parse_arguments(PARSE_ARGV 1 _pl "" "" "LOCAL")
  set(_local)
  foreach(_img ${_pl_LOCAL})
    list(APPEND _local --local ${_img})
  endforeach()
  if(SUP_PHONE_ARCH STREQUAL "x86")
    set(_dir ${SUP_ROOT_}/lib/phone-x86)
  else()
    set(_dir ${SUP_ROOT_}/lib/phone)
  endif()
  set(_paths)
  if(SUP_PHONE_ARCH STREQUAL "x86")
    # The CRT accessor functions by name, ahead of mingw's i686 emulations
    # over old exports the phone's msvcrt.dll does not have
    # (lib/phone-x86/msvcrt_compat.def).
    list(APPEND _paths ${_dir}/msvcrt_compat.lib)
  endif()
  foreach(_l kernelbase ntdll kernel32legacy ws2_32 bcrypt userenv sechost combase mfplat mfreadwrite shcore
            d2d1 d3d11 dwrite windowscodecs)
    list(APPEND _paths ${_dir}/${_l}.lib)
  endforeach()
  target_link_libraries(${target} PRIVATE ${_paths})
  # The DWARF goes beside the image (<name>.debug, for gdb/lldb), not into the
  # package: Visual Studio cannot read it, and with baileys inside it is ~90 MB.
  # Release strips the COFF symbol table too (--strip-all): nothing on the
  # phone reads it.
  file(TO_CMAKE_PATH "$ENV{LLVM_MINGW}" _mingw)
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${_mingw}/bin/llvm-objcopy.exe --only-keep-debug $<TARGET_FILE:${target}> $<TARGET_FILE:${target}>.debug
    COMMAND ${CMAKE_STRIP} $<IF:$<CONFIG:Release>,--strip-all,--strip-debug> $<TARGET_FILE:${target}>
    COMMAND ${CMAKE_COMMAND} -E env LLVM_MINGW=$ENV{LLVM_MINGW}
            ${Python3_EXECUTABLE} ${SUP_ROOT_}/tools/check_imports.py ${_local} $<TARGET_FILE:${target}>
    VERBATIM)
endfunction()
