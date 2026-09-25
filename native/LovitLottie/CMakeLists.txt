# LovitLottie.dll: Lovit-WP's player for animated (Lottie) stickers on top of
# rlottie. Here rlottie is built unpatched with VS2022 (Lovit-WP had to patch
# it down to VS2013). Its optional parts stay off (config.h): no threads, no
# cache, no logging, no image loader modules.
set(LOT ${TP}/rlottie)
file(GLOB _lottie ${LOT}/src/lottie/*.cpp ${LOT}/src/lottie/zip/*.cpp)
file(GLOB _vector ${LOT}/src/vector/*.cpp ${LOT}/src/vector/freetype/*.cpp ${LOT}/src/vector/stb/*.cpp)
list(FILTER _vector EXCLUDE REGEX "vdrawhelper_neon[.]cpp$")

add_library(LovitLottie SHARED lovit_lottie.cpp lottie_shims.cpp ${_lottie} ${_vector})
target_include_directories(LovitLottie PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${LOT}/inc ${LOT}/src/lottie
  ${LOT}/src/vector ${LOT}/src/vector/freetype ${LOT}/src/vector/stb ${LOT}/src/lottie/zip)
target_compile_definitions(LovitLottie PRIVATE RLOTTIE_BUILD LOTTIE_DISABLE_ARM_NEON NDEBUG)
target_compile_options(LovitLottie PRIVATE /W0 /EHsc)
wa_platform_link(LovitLottie)
if(NOT WA_PLATFORM STREQUAL "desktop")
  target_compile_options(LovitLottie PRIVATE "/FI${CMAKE_CURRENT_SOURCE_DIR}/lottie_compat.h")
endif()
