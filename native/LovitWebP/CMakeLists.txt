# LovitWebP.dll: Lovit-WP's WebP decoder (stills), plus animated WebP for
# WhatsApp's stickers. libwebp's decoding half only: dec, demux, utils and
# the reading part of dsp.
set(WEBP ${TP}/libwebp)
file(GLOB _dec ${WEBP}/src/dec/*.c)
file(GLOB _demux ${WEBP}/src/demux/*.c)
file(GLOB _utils ${WEBP}/src/utils/*.c)
file(GLOB _dsp ${WEBP}/src/dsp/*.c)
list(FILTER _dsp EXCLUDE REGEX "/(enc|cost|ssim|lossless_enc)[^/]*[.]c$")

add_library(LovitWebP SHARED lovit_webp.c ${_dec} ${_demux} ${_utils} ${_dsp})
target_include_directories(LovitWebP PRIVATE ${WEBP}/src ${WEBP} ${CMAKE_CURRENT_SOURCE_DIR})
# No threads of its own: decoding runs on the app's worker thread.
target_compile_definitions(LovitWebP PRIVATE WEBP_DISABLE_STATS WEBP_REDUCE_CSP WEBP_USE_THREAD=0)
target_compile_options(LovitWebP PRIVATE /W1)
wa_platform_link(LovitWebP)
