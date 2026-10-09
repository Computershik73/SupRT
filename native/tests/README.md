# Host tests (desktop x64)

BaileysCPP's own GoogleTest suite and WaCore's tests, built on this PC with
MSVC (VS2022) against the dependencies WaCore.dll is built with. Nothing here
needs a phone, an emulator or a WhatsApp account.

```
native\build-tests.cmd                    Release, every test
native\build-tests.cmd Debug              another configuration
native\build-tests.cmd Release -R e2e     the arguments after the first go to ctest
```

The driver applies `native\patches` (`tools\apply_patches.py`, as `build.cmd`
does), fetches BaileysCPP's test-only submodules (googletest, IXWebSocket) if
they are missing, sets up `vcvarsall x64`, configures this directory with
Ninja from `native\.tools` into `native\build\tests-desktop-x64`, builds, and
runs `ctest --output-on-failure`. `build.cmd`'s trees (`native\build\<plat>-<arch>-<config>`,
`native\out`) are not touched. Most of a clean build is protobuf and the
generated WAProto.pb.cc; the tests take about 4 minutes, test_net most of it.

By hand, from a VS2022 x64 prompt:

```
cmake -G Ninja -S native\tests -B native\build\tests-desktop-x64 -DCMAKE_MAKE_PROGRAM=native\.tools\ninja.exe -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl
cmake --build native\build\tests-desktop-x64
ctest --test-dir native\build\tests-desktop-x64 --output-on-failure
```

## How the BaileysCPP suite is built

EchoHelper's host tree drives BaileysCPP's own `CMakeLists.txt` with
`BAILEYS_BUILD_TESTS=ON` (llvm-mingw, `find_package(Protobuf/ZLIB)` satisfied
by preseeded variables). That does not carry over to MSVC: BaileysCPP's
top-level file puts its mbedTLS configuration
(`third_party/mbedtls_user_config.h`, `MBEDTLS_THREADING_PTHREAD`) on every
target it builds with `add_compile_definitions`, and MSVC has no pthreads;
WaCore's mbedTLS is configured by `native/mbedtls/wa_mbedtls_config.h`
(`MBEDTLS_THREADING_ALT` on SRW locks) instead, and that is what the tests
should exercise. Overriding a directory-wide definition from outside, or
giving BaileysCPP a pthread shim, would test a configuration nothing ships.

So `CMakeLists.txt` here builds the library and its dependencies the way
`native/CMakeLists.txt` does for `WA_PLATFORM=desktop` - zlib, protobuf 21.12
with the host protoc 21.12, mbedTLS with `wa_mbedtls_config.h` and
`wa_threading.c`, yyjson, Monocypher, stb, qrcodegen, opus (no intrinsics),
the same defines and flags (`_WIN32_WINNT=0x0A00 WA_DESKTOP UNICODE NOMINMAX
WIN32_LEAN_AND_MEAN`, `/utf-8 /bigobj /EHsc /Zc:__cplusplus`, `/DWIN32`
removed) and BaileysCPP as WaCore has it (every `src/*.cpp` but the Media
Foundation and GStreamer thumbnailers, `BAILEYS_HAS_OPUS`,
`BAILEYS_NO_MEDIA_FOUNDATION`) - under the target name `baileys-cpp` - and then
adds BaileysCPP's **own** `tests/CMakeLists.txt` on top of those targets, so
the test list, names, definitions and timeouts stay BaileysCPP's. Only
IXWebSocket's `find_package(ZLIB)` needs satisfying: `ZLIB::ZLIB` is an alias
of the zlib above, which FindZLIB keeps.

Two things the test programs need that WaCore.dll does for itself:

- **mbedTLS's locks.** Under `MBEDTLS_THREADING_ALT` every `mbedtls_mutex_lock`
  fails until `wa_mbedtls_threading_init()` has installed the SRW-lock
  functions (and with it the PSA key store, the DRBGs, TLS). WaCore does it
  while the DLL loads (`net_config.cpp`); every test program here gets
  `mbedtls_threads_init.cpp`, a static initializer in the CRT's library
  section (`#pragma init_seg(lib)`), which runs before any user-level static
  object.
- **test_net's timeout** is raised from 120 s to 480 s (below).

## Results

MSVC 19.44 (VS2022 17.14), Windows 11 x64, Release. 20/20 ctest entries pass:

| ctest     | program                  | tests | result                       |
|-----------|--------------------------|------:|------------------------------|
| wacore    | wacore_tests             |    28 | 28 passed                    |
| wacore_session | wacore_session_tests |  27 | 27 passed (~25 s)            |
| sockets   | test_sockets             |     3 | 3 passed                     |
| files     | test_files               |     4 | 4 passed                     |
| curve     | test_curve               |     5 | 5 passed                     |
| proto     | test_proto               |     1 | 1 passed                     |
| cipher    | test_cipher              |    12 | 12 passed                    |
| jid       | test_jid                 |     5 | 5 passed                     |
| binary    | test_binary              |    11 | 11 passed                    |
| noise     | test_noise               |     2 | 2 passed                     |
| creds     | test_creds               |     3 | 3 passed                     |
| validate  | test_validate_connection |     4 | 4 passed                     |
| e2e       | test_e2e                 |    21 | 21 passed (~29 s)            |
| signal    | test_signal              |    13 | 13 passed                    |
| auth_state| test_auth_state          |     8 | 7 passed, 1 skipped          |
| repository| test_repository          |    10 | 10 passed                    |
| messages  | test_messages            |    26 | 26 passed                    |
| media     | test_media               |    18 | 17 passed, 1 skipped         |
| appstate  | test_appstate            |     8 | 8 passed                     |
| net       | test_net                 |    13 | 13 passed (~200 s)           |

BaileysCPP has 19 test programs; `test_signal_interop` is not built on
Windows by BaileysCPP itself (`if(NOT WIN32)`: it needs `fork()` and node), so
18 suites run.

Skipped, and why:

- `AuthState.BaileysReadsFolderWrittenByCpp` runs Baileys (node) over an auth
  folder the C++ code wrote. It needs `npm ci` in
  `third_party/BaileysCPP/tests/interop` (`node_modules/baileys`), which is not
  done here: it downloads Baileys and libsignal from npm into the submodule.
  Before patch 0011 it was skipped on Windows even with them: its probe
  redirected to `/dev/null`, which `cmd.exe` (what `std::system` runs) cannot
  open. After `npm ci` the probe passes; the rest of that test has not been
  run on Windows.
- `VideoThumbnail.GStreamer`: BaileysCPP is built without
  `BAILEYS_WITH_GSTREAMER` (as WaCore is).
- `VideoThumbnail.Ffmpeg` runs (and passes) when `ffmpeg` is in `PATH`, as it
  is on this PC; it is skipped where it is not.

## Patch 0011 (native/patches/BaileysCPP-0011-tests-the-suite-builds-and-passes-with-MSVC.patch)

What the suite needed from BaileysCPP to build and pass with MSVC; the whole
series (0001-0011) applies to a clean 48dffda and reverses cleanly.

- `src/wa_proto.h` sets aside `WINDOWS` as well as `DELETE`, `ERROR` and
  `WIN32`. WAProto has `Platform::WINDOWS`; zlib's `zconf.h` defines `WINDOWS`
  (empty) - and `WIN32` with it - whenever `_WINDOWS` is defined, and CMake's
  default MSVC flags define `_WINDOWS` (native/CMakeLists.txt keeps it too).
  `test_e2e.cpp` includes `<zlib.h>` before WAProto and did not compile
  (`static constexpr Platform WINDOWS =` became `static constexpr Platform =`).
- `test_auth_state.cpp`: `popen`/`pclose` are `_popen`/`_pclose` in the UCRT;
  the node probe redirects to `NUL` on Windows.
- `test_media.cpp`: no `M_PI` in MSVC's `<cmath>` (without
  `_USE_MATH_DEFINES`); the ffmpeg helpers use `NUL` and double quotes on
  Windows, and close the clip file before removing it (Windows does not remove
  an open file: "being used by another process"); the Media Foundation
  thumbnailer is expected on Windows only without `BAILEYS_NO_MEDIA_FOUNDATION`
  (patch 0009's switch, which WaCore builds with).

## test_net: 200 s

test_net connects to `localhost` over and over. Windows resolves `localhost`
to `::1` first, where the test servers (bound to `127.0.0.1`) do not listen,
and a refused TCP connection is reported only after Windows has retried the
SYN for about 2 s (measured here: 2.0-2.3 s for a refused `::1` or
`127.0.0.1` connect). `wa::net::tcpConnect` tries the addresses in order, so
every such connection costs 2 s before `127.0.0.1` answers. All 13 tests
pass, in about 200 s, past the 120 s BaileysCPP's `tests/CMakeLists.txt`
gives it; `CMakeLists.txt` here raises it to 480 s
(`set_tests_properties(net DIRECTORY ...)`) rather than changing the test.
The library's behaviour is right; only the test is slow on Windows.

## WaCore tests (wacore_tests.cpp)

WaCore's sources compiled into a static library with WaCore.dll's flags
(`WACORE_BUILD`): the C API and the internals are called directly.

- **VoiceEncode / VoiceToWav** - `wa_voice_encode` on generated WAVs (16 kHz
  mono, 44.1 kHz stereo resampled to 16 kHz, 48 kHz float
  `WAVE_FORMAT_EXTENSIBLE`, 8 kHz with a partial last frame, a `LIST` chunk
  before `data`): every Ogg page's CRC (recomputed bit by bit), sequence
  numbers, serial, BOS/EOS flags, packet boundaries; OpusHead (version,
  channels, pre-skip = the encoder's lookahead, input rate) and OpusTags; the
  granule positions (RFC 7845: consistent with the packets, end trimming of
  less than a frame, final granule - pre-skip = the input length); every
  packet decoded with libopus (960 samples each) and the 440 Hz tone found
  again (Goertzel); the JSON (`seconds`, 64 waveform bars, loudest 100);
  rejections (no file, not RIFF, under 0.2 s, 8/24-bit PCM, no `data`, NULL
  paths) leave no file behind. `voiceToWav` (the player's path for received
  notes) decodes an encoded note back to 16 kHz mono PCM of the right length
  and tone.
- **Proxy** - `makeProxyUrl` (percent-encoding of credentials, unreserved
  characters kept, UTF-8 bytes, IPv6 brackets once, port range), round trips
  through `wa::net::parseUrl`, `proxyFor`'s loopback exemption (127/8,
  `localhost`, `::1`, credentials in the target), `checkProxyUrl`'s schemes and
  parse errors, `wa_set_proxy`, `wa_set_proxy_url` (trimming, a refused URL
  kept and reported), `proxyDisplay` / `wa_network_info` without credentials,
  `wa_set_tls_backend`.
- **Store** (SQLite on a temporary folder) - chat list order (pinned, then
  time), archived, offset/limit, search; patches that keep what they do not
  carry; titles from the chat, the address book, the WhatsApp name or the
  number; unread rules (new incoming messages counted once, history and our
  own not, marks kept on re-delivery, `takeUnread` newest first and limited
  but clearing all, absolute counts, "marked as unread"); the chat row
  following the message as stored (status only up, edits and revokes kept on
  re-delivery), service lines never displacing a real last message, previews
  of media, fallbacks after delete/revoke/clear; `messagesJson` paging (ties
  in one second by id, the default page); quoted messages, mentions, sender
  names; media fields, thumbnails kept, cached paths, reactions;
  `oldestProto` / `messageProto(ById)` with binary blobs; `contactsJson`
  order, filters and search; persistence across reopening, batches, the
  once-per-store repair of old previews, groups, kv, `wipe`.
- **Json** - structure and commas, numbers, escapes (control characters,
  NUL), valid UTF-8 kept byte for byte, text that is not UTF-8 re-encoded from
  the ANSI code page (CP1251 here: the expectation is computed with
  `MultiByteToWideChar(CP_ACP)` and checked to be RFC 3629 UTF-8), keys alike;
  `JsonIn`; `pathFromUtf8`/`pathToUtf8` with Cyrillic and an emoji;
  `safeFileName`; `wa_qr_encode`.

### Observations (not failures)

- **Voice notes follow opusenc's layout**: granule positions count from 0,
  the packets cover pre-skip + input (one frame more at the end) and the last
  page's granule, pre-skip + input, trims the rest. ffprobe on a 2.4 s note:
  `start_time=0`, and ffmpeg decodes exactly 2.4 s. When the first audio page
  is also the last (a note under a second), its granule is below the packets'
  samples: that is end trimming, and the starting offset is 0 (RFC 7845 4.5).
- **`validUtf8` (util.cpp) is lenient**: it accepts overlong forms (lead
  bytes C0/C1, E0 80-9F, F0 80-8F), surrogates (ED A0-BF) and F5-F7 leads, so
  such bytes are emitted as they are instead of being read as ANSI. A CP1251
  text that passes it would need every high byte to form such sequences,
  which real Russian text does not; the tests do not rely on it either way.
- **`proxyFor`'s loopback test is a prefix match**: a host name beginning
  with `127.` (`127.0.0.1.example.com`) is treated as loopback and connected
  directly. It is only called with the WebSocket URL and profile-picture URLs
  from WhatsApp's servers.

## WaCore session tests (wacore_session_tests.cpp)

A program of its own (`wacore_session_tests`, ctest `wacore_session`, about
25 s): WaCore's connection loop, built on the same `wacore_static` as
`wacore_tests`, plus IXWebSocket for BaileysCPP's fake WhatsApp server
(`third_party/BaileysCPP/tests/fake_wa_server.h`, the one `test_e2e` uses).
Every connection goes to 127.0.0.1; the client gets the server's URL and
certificate root through `ClientOptions::configure` (tests only, not in the C
API), `fetchVersion = false`, and the server answers the pre-key count with
200 so that no login uploads 812 keys.

- **Policy** - `policy::decide()` and friends, ported from Sup's
  `tests/tst_session.cpp`: the backoff (0, 1 s, 2 s, 4 s ... 60 s), 401/403/
  411/419 wipe a paired session with three different texts, the same codes on
  a registration back off with a new identity and stop after three, 440
  stops (hard), 515 at once, 405 re-fetches the version and backs off (paired
  or not, never stops), a drop waits 1 s and not 0, an exception is a
  failure, an expired QR gives fresh codes while the app is in front (up to
  three rounds) and stops softly otherwise, a failed Noise handshake retries
  up to five times, "error in pairing" stops; `isPaired` (registered, the ADV
  account, a Signal identity or a LID - not creds.me) and
  `isPairingLeftover`.
- **Pairing** - an auth folder with only the creds.me of a pairing-code
  request: `registered()` false, `me()` and `wa_get_me` `null`,
  `wa_client_is_registered` 0, and the next connection is a registration
  (the fake server gets a registration payload, not a login); a paired one is
  registered with its name; a code is refused on a paired account and
  creds.json stays byte for byte, fewer than 7 digits are refused; a code
  asked right after start waits for the connection's first QR.
- **Loop** - a real `wacore::Client` against the fake server: 440 stays
  closed through `networkUp`, the foreground and a `reconnectNow` asked
  while connected, until `reconnectNow`; a dropped connection backs off from
  1 s, an unreachable server grows it (1, 2, 4 s) and `networkUp` cuts it
  short, an open resets it; 405 is `waiting`, never `closed`; 401 wipes with
  its text and gives a QR; logout when open tells WhatsApp
  (`remove-companion-device`, `error` `logout`); logout while closed
  connects first, with no `open` for the app; logout with WhatsApp out of
  reach gives up after `logoutConnectMs` (1.5 s here) and returns 1
  (`logout-local`); the account's presence: BaileysCPP's own on open carries
  the foreground ("unavailable" from the background), then each change once,
  the setting off is never "available", every new connection sends the
  current one again; QR codes stop after one round in the background (408
  `QR code expired`, not woken by the network) and come back with the
  foreground, three rounds in front; an exception thrown inside an attempt is
  a `waiting` and the next attempt opens; a garbled server hello is a
  `waiting` 500 and is retried.
