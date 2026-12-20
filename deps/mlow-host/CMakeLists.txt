# baileys-cpp's MLow table generator, built for the build machine: baileys runs
# it while building, and a phone tree (ARM, the emulator's x86) cannot run its
# own (src/voip/mlow/CMakeLists.txt, BAILEYS_MLOW_TABLES_GENERATOR). The same three
# sources and strict FP as baileys builds them; zlib from deps/zlib.
cmake_minimum_required(VERSION 3.24)
project(mlow_host C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(${SUP_DEPS}/zlib zlib EXCLUDE_FROM_ALL)

set(MLOW ${SUP_DEPS}/baileys-cpp/src/voip/mlow)
add_executable(mlow_gen_tables ${MLOW}/tables/gen_tables.cpp ${MLOW}/math.cpp ${MLOW}/range_coder.cpp)
target_include_directories(mlow_gen_tables PRIVATE ${SUP_DEPS}/baileys-cpp/src ${SUP_DEPS}/zlib
  ${CMAKE_BINARY_DIR}/zlib)  # zconf.h
target_compile_options(mlow_gen_tables PRIVATE -ffp-contract=off)  # baileys_mlow_strict_fp
target_link_libraries(mlow_gen_tables PRIVATE zlibstatic)
