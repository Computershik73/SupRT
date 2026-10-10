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

MSVC 19.44 (VS2022 17.14), Windows 11 x64, Release. 22/22 ctest entries pass:

| ctest     | program                  | tests | result                       |
|-----------|--------------------------|------:|------------------------------|
| wacore    | wacore_tests             |   119 | 119 passed                   |
| wacore_session | wacore_session_tests |  29 | 29 passed (~28 s)            |
| wacore_media | wacore_media_tests    |     5 | 5 passed (< 1 s)             |
| wacore_actions | wacore_actions_tests |   37 | 37 passed (~42 s)            |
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
| e2e       | test_e2e                 |    25 | 25 passed (~68 s)            |
| signal    | test_signal              |    13 | 13 passed                    |
| auth_state| test_auth_state          |     8 | 7 passed, 1 skipped          |
| repository| test_repository          |    10 | 10 passed                    |
| messages  | test_messages            |    26 | 26 passed                    |
| media     | test_media               |    19 | 18 passed, 1 skipped         |
| appstate  | test_appstate            |     9 | 9 passed                     |
| net       | test_net                 |    25 | 25 passed (~206 s)           |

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

## Patches 0014-0021 (from Sup for MeeGo's BaileysCPP)

Sup (the Nokia N9 client on BaileysCPP) changed its BaileysCPP in its working
tree; these patches port that, adapted to this net layer (select() on
Windows, the TLS provider) and to WP8.1, and test it. The whole series
(0001-0021) applies to a clean 48dffda.

| patch | what | tests |
|-------|------|-------|
| 0014 | a media body cut short (timeout, dropped connection: still 2xx) fails with its network error, WaError 500 - not the decryptor's 404 "no data" (which asked the phone for a re-upload), a MAC mismatch, or a short ranged read; readMediaInput too | `Net.MediaDownloadCutShortFailsWithTheNetworkError`, `E2E.SendsDownloadsAndReuploadsMedia` (no media-retry receipt) |
| 0015 | the request body in 64 KiB pieces, each with its own deadline (one deadline over the whole body failed slow uploads); `HttpOptions::onSent`, `SendMessageOptions::onUploadProgress`; a throwing callback stops the upload: WaError 499, no other host, no media_conn query | `Net.HttpUploadsInPiecesEachWithItsOwnDeadline`, `E2E.SendsDownloadsAndReuploadsMedia` |
| 0016 | `MediaDownloadOptions::onReceived` (encrypted bytes as they arrive, before the 64 KiB hold-back); a throwing callback stops the download with its own exception; `utils::mediaDownloadUrl` | `Net.MediaDownloadProgressCountsTheNetworkAndCanStopIt`, `Media.DownloadUrlPrefersAMediaHostUrl`, `E2E.SendsDownloadsAndReuploadsMedia` |
| 0017 | `HttpOptions::keepAlive` (a process-wide pool, never freed; 25 s idle; reuse only for GET/HEAD/`idempotent`, sent again on a new connection when the kept one is gone; a body only on one idle < 10 s; 10 s first-line wait on a kept one), `HttpOptions::idempotent`, `utils::closeIdleConnections()`; on for media downloads and `WASocket::httpOptions()` | `Net.HttpKeepAlive*` (Sup's five + TLS, POST x20, plain POST, silent connection), `Net.HttpCloseIdleConnections`, `E2E.SendsDownloadsAndReuploadsMedia` (uploads and downloads in turn) |
| 0018 | `WASocket::logout` waits up to 10 s for the answer to remove-companion-device; once the request is out the close is 401 / Exit whatever ends the connection meanwhile (`loggingOut_`, set by the hook after the send and honoured by `end()`); a request that could not be sent throws 428 and keeps the close as it was, as does an end before the send | `E2E.LogoutWaitsForTheRemoveCompanionDeviceAnswer`, `E2E.LogoutStandsWhateverClosesTheConnection` (the server drops the WebSocket on it: `FakeWaServer::closeHook`; ended as lost meanwhile; closed before; ended as lost just before the send: `WASocket::beforeLogoutSend` - 408 / Reconnect, nothing sent) |
| 0019 | `Config::keepAliveIntervalMs = 0` (the app pings), `sendKeepAlive()`, `sinceLastReceived()`; ours: `probeConnection(timeout)` - any frame received after the probe started counts as alive (a pong queued behind a backlog) | `E2E.KeepAliveDrivenFromOutside`, `E2E.ProbeEndsASilentConnection` (other stanzas and a pong after the timeout: alive; silence: 408) |
| 0020 | a media 403 judged by the server's clock (`WASocket::serverNowSeconds()`), and on a link without `oe` taken as gone (`utils::mediaGoneFromCdn`) | `Media.ReuploadNeededForGoneOrExpiredLinks`, `E2E.SendsDownloadsAndReuploadsMedia` (the server's clock a week ahead) |
| 0021 | app state StickerAction -> `StickerActionUpdate` (with `removed` for a REMOVE mutation, whose `action` still holds the removed sticker; `action` empty only without a value; `ChatMutation::operation`) | `AppState.StickerActionsEmitStickerActionUpdate`, `E2E.SyncsAppStateHistoryPresenceAndSettings` |

Windows notes from these tests:

- Winsock takes a whole multi-megabyte body in one non-blocking `send()`; with
  one deadline the upload test then failed reading the answer ("read timed
  out") while the body drained, not writing it.
- Winsock's `shutdown()` does not wake a thread blocked in `recv()`: a test
  server thread waiting for the next request on a kept connection waited
  out FIN_WAIT_2 (120 s) when the server was destroyed. test_net's
  `HttpServer` closes the client's kept connections first
  (`closeIdleConnections()` in its destructor).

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

## The store and event-ingest tests (wacore_store_tests.cpp)

Linked into `wacore_tests` (one program, `ctest -R wacore`): the cases of
Sup's `tst_ingest`, `tst_records` and `tst_store` on WaCore's code. With
them `wacore_tests` has 87 tests (56 here: 5 MessageView, 16 Ingest, 35
StoreV2); all 21 ctest entries pass (MSVC 19.44, Release, 10 October 2026). The
rules of Client's event handlers are pure functions in
`WaCore/src/ingest.{h,cpp}` (Sup's `ingest.cpp` is pure for the same
reason), so they are tested without a socket.

- **MessageView** - `makeRow` / `isDisplayable`: the device dropped from a
  JID, quotes (id, author, text, kind); an album message not shown (also
  inside an ephemeral envelope), its photos and videos keeping the album id
  (also inside view once; another association is not an album); voice
  levels, GIFs; templates (hydrated with a video header: kind, seconds,
  size, mime; four-row title/body/footer; interactive template with a photo
  header), interactive messages (a title alone, a document header), buttons,
  lists, interactive responses; the header's media for downloads;
  placeholders; what is not a message.
- **Ingest** - LIDs by alt JID, learned, looked up, kept; group authors from
  `WebMessageInfo.participant` (device dropped, LID mapped, the key wins);
  broadcast lists to the sender's chat; `countsUnread` for notify / append /
  our echo / stubs; chats.update and history unread semantics and history
  chunks that carry no flags; reactors (LID mapped, ours, the other side),
  reactions and receipts embedded in history; per-participant receipts;
  contacts with their LID; re-uploaded media inside ephemeral, view once and
  a template header; the write guard (a full disk keeps events, in order,
  at most `Limits::events`, reports `full` / `""` / `corrupt`, other errors
  drop one event; the oldest tried again only at the retry time - a test
  clock - or by `retry(true)`, the events meanwhile kept untried; bounded by
  size: a copy over `eventBytes` not kept, the oldest dropped for room, an
  event without a copy - a history chunk - never kept; `clear()`; a "full"
  the store said itself answered by `""`); LID pairs (a LID and a number
  either way round, nothing else; `Canon::learn` likewise); the LIDs
  `resolveLids` asks again only once mapped.
- **StoreV2** - a store.db as the released core wrote it (user_version 0,
  every table of `kSchemaV1`, rows the steps read again) migrated in place:
  data and kv kept, the new columns and their defaults, group sizes,
  broadcast-list messages moved, new rows indexed at once, the backfills
  (full-text index, album message gone, album ids, a template re-read, a
  history group author mapped through `contacts.lid` and its name), opened
  again without change; a newer schema used as it is; a file that is not a
  database moved aside; `SQLITE_FULL` (`PRAGMA max_page_count`) recognised
  and rolled back; LID chat and author merges (Sup `lidChatMerges`,
  `lidAuthorMerges`, a number without a chat, marked unread kept); marked
  unread arithmetic; receipts raised only, group ticks from them and the
  cap of a stored "read", one person's receipt, receipts gone with the chat;
  acks (by id when the chat differs) and nacks (code kept, a read message
  not failed, incoming ones not touched); edits reaching replies and the
  chat line; revokes keeping nothing; "delete for me" tombstones; the
  newest reaction winning; quotes from the stored message; Cyrillic,
  ё/е and literal `%` `_` in chat and contact search; full-text search
  (prefixes, every word, Cyrillic case, ё, typed syntax harmless, paging,
  edits, revokes, deletes); windows around a message; messages of one
  second in the order they arrived (rowid, "seq": pages, their edges, a
  deleted edge taking in its second, windows, an edit keeping the place,
  the chat's last message, the chat's media) rather than by the random id;
  a chat's media by kind; the wipe (settings kept, every table empty, the index too and
  working again); reactions gone with a deleted chat; an empty subject
  keeping a group's name; contact renames reported; reads during a batch
  of 2000 rows on another thread answered before its commit.
- **StoreV2, the review's fixes** - the steps at open are O(1) (the LID
  indexes over the released store's rows, the groups' sizes and the
  broadcast-list move wait for the backfill, which does them and reports
  the list's chat gone); a step that fails on a table not ours keeps the
  store at v0 (`openProblem` "corrupt", read as it is - search and receipts
  left out -, writes refused, the next open migrates it); a damaged page
  only a step reads (the kv table's root page overwritten) keeps the store
  where it is, readable, writes failing as corrupt, nothing moved aside; a
  full disk at open (`Store(file, maxPages)`) keeps v0 and says "full",
  a guarded write is kept, `upgrade()` once there is room runs the steps
  and the kept write goes in (and a reopen does it too); a failed send
  stays failed against the delayed `storeOwn` (pending), a stale copy (on
  the server) and `updateStatus(1)`, and an ack, a delivered copy or a
  receipt clears it; group ticks keep the members of their time (one who
  joins after a read takes nothing back, a message sent after needs them);
  a released store's group messages from history keep their read ticks
  (no receipts: as stored), and the backfill stores the receipts and
  reactions kept inside them through `ingest::storeEmbedded` (the group
  they went to = the people listed, our phone not counted, a LID mapped)
  and marks the quotes of ours the old core kept as ""; `mergeLid` and
  pairs that are not a LID and a number (swapped, two LIDs, a group);
  receipts and reactions under a LID in `lidJids`; a revoke as a copy of
  the same id (after an edit) keeping nothing, the media path included;
  `quoted.fromMe` only when the stored message is ours or the reply was
  marked so.
- **The second review's fixes** - the replay of the reaction and receipt
  snapshots inside stored messages covers only the released core's
  messages (a v4 store as stage 1 left it, opened by this build: up to
  `store.reparse.upto`), waits for the client's handler (the other jobs and,
  after it, the quote marks of every message before v5 go on), looks up the
  LIDs the snapshots name first (`ingest::embeddedLids`, `Store::lidNumbers`:
  no copy of a person's reaction under the LID) and only adds reactions (a
  live one stored with time 0 stays, one taken back since stays gone); our
  group messages stored before v5 get no group size from the group of now
  (a receipt after someone joined keeps the read, the status rises by the
  group as it is, a stored-again copy sets nothing; a new message still
  gets it); a broadcast-list chat emptied in an early chunk goes - and is
  reported - in that chunk, an untouched empty one with the last, ours
  stays; a new or moved-aside store whose tables cannot be made (a page
  limit of one) does not open, leaves no table behind, and opens with room.
  Ingest: the write guard arms the owner's timer at every kept event, goes
  on while the disk is full with nothing kept (the probe write: room again
  says ""; not after a "full" from a schema step either; another failure of
  the probe is no recovery); the LIDs of a snapshot.

## WaCore session tests (wacore_session_tests.cpp)

A program of its own (`wacore_session_tests`, ctest `wacore_session`, about
65 s): WaCore's connection loop, built on the same `wacore_static` as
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
  (`logout-local`); a connection that drops on the `remove-companion-device`
  itself is still a logout told to WhatsApp (0, `logout`, no `waiting` in
  between: BaileysCPP closes such a socket as 401), and so is one whose
  request is out but unanswered when `logoutConnectMs` (4 s here) runs out -
  Client::logout ends it, and the close is 401, not the local wipe (the
  latter fails deterministically without patch 0018's `loggingOut_`; the
  drop, a race between two closes, only mostly); the account's presence:
  BaileysCPP's own on open carries the foreground ("unavailable" from the
  background), then each change once, the setting off is never "available",
  every new connection sends the current one again; QR codes stop after one
  round in the background (408 `QR code expired`, not woken by the network)
  and come back with the foreground, three rounds in front; an exception
  thrown inside an attempt is a `waiting` and the next attempt opens; a
  garbled server hello is a `waiting` 500 and is retried.
- **Review** - the fixes after the review of the port (test-only hooks in
  `ClientOptions`: `beforeAuth`, `beforeLogoutRequest`, `logoutGraceMs`):
  five garbled hellos stop at `closed` 500, which the window does not end
  and `networkUp` does (`Decision::networkStop`; 440 is not one); an auth
  state that cannot be made right after a 401 wipe - the wipe still takes
  the moved-aside stores, the next attempt is a `waiting` with the error and
  then fresh codes, no crash; a connection that opens while `logout()` is
  being asked gets the one `remove-companion-device` and the logout returns
  0; a logout that gave up throws and the next connection wipes nothing;
  401 and a local logout remove `store.db.corrupt-*` (and only those);
  `WriteGuard::clear()` drops the kept events and still reports the
  recovery.
- **Review, round 2** (hooks `beforeStoreWipe`, `storeMaxPages`,
  `storageRetryMs`): a told logout whose store wipe fails (a full disk)
  throws when it gives up but keeps its request: the loop wipes again after
  its backoff, connects nowhere meanwhile, and says `logged_out` (`logout`,
  401) once the wipe is done, the store empty; a store behind its schema on
  a full disk says "full" at creation, and the guard's timer (armed at the
  open, 300 ms here) runs the steps once there is room and says "" with no
  event; a new store that cannot get its tables makes no client (a
  `StoreError` "full"), with room it does.

## WaCore media tests (wacore_media_tests.cpp)

A program of its own (`wacore_media_tests`, ctest `wacore_media`, under a
second): `Client::readStream` (`wa_stream_read`, video playback) and
`Client::downloadMedia` against a local HTTP server scripted per request
(BaileysCPP's `tests/net_test_util.h` `TcpServer`: the whole answer, a body
cut after n bytes, or an HTTP error; `Range` honoured, `Connection: close`),
serving a file encrypted by `utils::encryptMedia`; the connected cases use
the fake WhatsApp server as `wacore_session_tests` does. All on 127.0.0.1.

- **Stream** - a range cut after ~300 KB (BaileysCPP's 500 since patch
  0014) returns the bytes that came, equal to the file at that offset, with
  no second request, and the next read from there gets the rest; a cut
  before any byte reached the buffer (within BaileysCPP's 64 KiB hold-back)
  is retried once and that read is whole, two such cuts are the 500 after
  exactly two requests; 404, a 403 on a link without `oe` and a 403 past
  `oe` ask the phone for a re-upload at once (not connected here: "not
  connected"), a 403 on a link whose `oe` has not passed is retried once and
  is then the 403; with the fake server's clock a week ahead, a link valid by
  this PC's clock is expired - connected, the phone gets a re-upload request
  (a `server-error` receipt; its "no such media" answer is the error), and
  after a 440 closed the connection the offset that login gave still decides.
- **Download** - a download cut mid-file fails with the 500 and leaves no
  `<file>.part` in `media\`; the next, whole, leaves only the file.

Each case fails on the code before this change (checked by turning the
change off: the cut read failed whole, nothing was retried, the device's
clock decided, the `.part` stayed).

## WaCore actions (wacore_actions_tests.cpp, wacore_actions_e2e_tests.cpp)

Sup's Messenger ported (docs/core-api.md "Действия"): the outbox, read
receipts owed, actions by the stored key, transfers, profile, stickers, the
owed wipe across restarts.

**In wacore_tests** (31 tests, `--gtest_filter=Actions*`):

- **ActionsRules** - `actions_rules.{h,cpp}`: the stored key of a message (a
  LID chat stays the LID, a group's participant as it came, a history group
  author from `WebMessageInfo.participant`, the fallback without a proto);
  pending rows (text with mentions and quote, media kinds - a GIF video,
  documents named by the file, stickers - mimetypes by Sup's table); what a
  failed send leaves (428/408/not connected/connection gone: queued; any
  other error while connected: failed; the person's cancel: failed for good;
  the client's stop: queued); favorite-sticker actions (a SET favorite, a
  REMOVE still carrying its sticker, isFavorite false, no value, the key from
  the index or the file hash in hex, another index ignored); WebP headers
  (VP8X with the animation flag, VP8, VP8L, not a WebP, cut short); a media
  link's `oe` (directPath, then url, inside an envelope, none); the progress
  throttle; stale `.part` files (old ones go, fresh ones and real files
  stay); the owed-wipe marker (round trip, a torn or foreign one refused);
  stage 1's re-upload keeping a Lottie sticker's envelope; the review's: a
  message of someone's broadcast list named in the chat it is stored in
  (`actionKey`; ours, the status broadcast, groups and LIDs keep their
  key), an edit's request (the new text or caption, all else kept).
- **ActionsStore** - a v5 store as stage 1 left it migrated to v6 in place
  (data and kv kept, the three tables, again changes nothing); the pending
  row and its outbox entry through the echo (one row), sent, a nack, a
  resend and the prune (acked or a week old); `resendable` in the message
  JSON only for our failed message with an outbox entry (failed while
  sent, refused after it went; not "file", not an earlier core's 463 with
  no entry, not our history message with ERROR, never someone else's), in
  pages too; the outbox drained in the
  order queued within a second (files picked together, quick texts), older
  seconds first; a file's pending row keeping
  its local path through the echo; deletes, a cleared and a deleted chat
  taking their entries, the wipe all; receipts owed until sent (newest
  first, with the proto, nothing lost reading twice); a count from history
  owing the newest incoming (not ours, not service lines); "marked unread"
  owing the app-state read; a read on the phone taking what was owed;
  favorites and the panel (Lottie never fetched, the same media key keeps
  the file, a new one fetches again, a failed fetch keeps the old file and
  is tried at an open; the chats' stickers one per file, the favorite's twin
  and Lottie and vanished files left out); groups in common by number and by
  LID, newest activity first; `recreate()`. The review's: a failed favorite
  tried at three opens more, then no more; one gone from the CDN never; a
  new media key starts both over; an unsent message's edit rewrites its
  entry (not a sent one's) and is not marked edited; `recreate()` with
  store.db held open elsewhere (no `FILE_SHARE_DELETE`) throws, uses an
  empty store in memory (not the old rows), the next `wipe()` throws while
  it is held and replaces the file once it is let go (the new rows in the
  file).

**wacore_actions** (a program of its own, a real `wacore::Client` against
BaileysCPP's fake WhatsApp server, a fake media CDN (IXWebSocket's
HttpServer) and scripted TCP servers; private parts through
`wacore::ActionsTestAccess`, a friend of Client):

- **Outbox** - a text sent offline is a pending row at once (and a
  `message` event) and goes out at the open, once, with its id, decrypted by
  the peer; with the server's clock a week ahead the row, the message and
  its stored proto carry the server's time; the connection dropped on the
  device lookup of the send: one message after the reconnect; a lookup
  answered with an error: failed with "406", `resend` sends it (the same
  id); a document shows at once with its path and size, uploads with
  rising progress ending whole, the peer gets its name and mimetype, the
  echo leaves the local path; a queued upload cancelled is failed
  ("cancelled") and never uploaded, a file deleted meanwhile fails ("file").
  The review's: "delete for everyone" while the text is in its device
  lookup (held 1.5 s by the server) - a cancel then says false, the delete
  waits for the send, the message goes and the revoke after it (decrypted
  by the peer: REVOKE of that id), the row "deleted"; an edit of a failed
  message sends nothing, the row shows the new text unmarked, the resend
  carries it (one message stanza in all). Stage 2's review: every device
  lookup of the peer dropped - the send stays queued with no mark (a throw
  sent nothing: BaileysCPP writes the stanza last); offline an edit
  rewrites the entry and "delete for everyone" (also of an entry an earlier
  core marked "maybe-sent") takes it here, and the next open sends nothing
  at all (no message, edit or revoke); "delete for everyone" of a document
  whose upload waits on an unanswered media_conn query returns within 2 s
  (not at the query's 60 s timeout), the row and entry gone, the app's file
  kept, and after the stop no message and no upload; a cancel of such an
  upload, then the stop's mark on the transfers (`stopTransfers`), then the
  stop: failed "cancelled" (not queued), and the next open sends nothing.
- **Receipts** - read offline, the receipts go at the open to the LID the
  messages came from, both ids, and nothing stays owed; a count from history
  gets receipts for the newest two; the review's: an app-state read owed
  from an offline read of a "marked unread" chat does not go at the open
  while a message that came since is unread (no patch, still owed), and
  goes with the next read - `markChatAsRead` up to that message.
- **Keys** - a reaction to a message that came from a LID goes to that LID
  with the stored key; "delete for me" with the app-state key: the patch the
  server got decodes to `deleteMessageForMe` with `deleteMedia` and the
  LID's index; the review's: a message of someone's broadcast list - the
  reaction goes to the sender's chat with that chat in its key, and "delete
  for me" names that chat.
- **Prefetch** - an automatic download of an expired link (by the server's
  clock) fails with 410 without a request to the CDN; one gone from the CDN
  fails with 404 without a re-upload request; the same download asked for
  asks the phone (one `server-error` receipt).
- **Transfers** - download progress ending whole; a cancel at the first
  report of a slow download stops it (499, a "stopped" progress, no file).
- **Profile** - a picture whose body broke off is not kept (no file, no
  `.part`) and the next request keeps it whole; the cached flag answers
  without a query; an unanswered picture query gives the old face after
  ~10 s; the about from a usync status (text and time) kept on the card;
  the review's: an unanswered about (a person's, a group's) is 408 after
  `avatarQueryMs` (1.5 s here), not 60 s; the name we set stands in only
  while the creds say what they said then (caught up trimmed, renamed on
  the phone: theirs), and not after another account, a wipe, or for
  another account.
- **Presence** - a group's presence with `count` carries `online`.
- **Probe** - `networkUp` on an answering connection changes nothing; on
  one whose pings go unanswered it ends within ~10 s and the next opens.
- **Stickers** - a favorite kept, fetched to `stickers\fav-<key>.webp`,
  listed, taken back (file gone), sent as ours (copied, a still sticker for
  the peer), a Lottie archive refused; the snapshots read at the open,
  once: only BBB (AAA removed again) - a `deleteChat` and an `archive` in
  the same collection leave the chat as it is, and the collection's
  version is not touched; BBB's fetch (404 from the fake CDN) leaves it
  gone, not to be fetched again; the review's: the snapshots' query
  answered with an error counts as a try (`stickers.tries` 1, 2, 3, then
  `stickers.synced`); stage 2's review: the query cut off by the
  connection three opens in a row (the server closes on it) is no try -
  the fourth open's error answer is try 1, `stickers.synced` not set.
- **History** - a chunk handed to `onHistory` (newest first, as WhatsApp
  sends it) is stored oldest first: three messages of one second come out
  in the order sent, the chat's `lastId` is the newest of them, the newest
  message's push name names the sender (not an older one's), another
  chat's run likewise; an ON_DEMAND chunk of older messages goes below
  them in its own order, `lastId` and the name unchanged.
- **Wipe** - a marker a killed run left: the next one's constructor only
  notes it (nothing wiped, not registered, `me` null), its loop finishes it
  at the start before any connection (logged_out, store empty, auth reset,
  media gone, marker gone, then a QR); a torn marker wipes nothing; a wipe
  that failed on a full disk keeps its marker and the next run's loop
  finishes it; a marker held by another program after the wipe keeps the
  wipe owed (`waiting` with the error, no connection, no logged_out) until
  it is let go; a store that cannot be emptied (a damaged page) is
  replaced and logged_out comes.
- **CApi** - the new exports through the flat C API: a text and a sticker
  sent offline come back as pending rows, the panel lists the sticker, the
  cached picture is empty without a query, a cancel with nothing running
  gives 0, a resend of a message not in the outbox, the about and a profile
  change while not connected, a download of an unknown message are refused
  with their errors.