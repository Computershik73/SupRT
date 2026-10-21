# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

**SupRT** is Sup — a WhatsApp client (linked device, like WhatsApp Web) — for **Windows Phone 8.1**,
written in pure **C++/CX + XAML** (WinRT). No Qt, no C#. The protocol is
[baileys-cpp](https://github.com/IarChep/BaileysCPP) (`master`); the logic is ported from Sup for
MeeGo Harmattan (`F:\opt\projects\sup`); the UI comes from the official WhatsApp for WP.

**Read the spec first:** [docs/superpowers/specs/2026-10-21-suprt-design.md](docs/superpowers/specs/2026-10-21-suprt-design.md)
— structure, threads, the core seam, data, UI sources, localization, build, code rules, phases.
It is the source of truth; when code and spec disagree, fix one of them in the same change.

**Status:** skeleton. The solution builds end to end: SupCore.dll (baileys-cpp linked in whole,
answering Sup's `Hello` with `Reply` + `State`) and sqlite3.dll through llvm-mingw, the app through
MSBuild 12, the core packaged into the appx. Nothing of Sup's logic is ported yet. Next: phase 0's
on-device checks (spec §15/§16), then phase 1.

## Build

```sh
git submodule update --init --recursive --depth 1

# Everything (the solution builds SupCore first: a dependency in Sup.sln)
MSBUILD="C:/Program Files (x86)/MSBuild/12.0/Bin/MSBuild.exe"
"$MSBUILD" Sup.sln -p:Configuration=Debug -p:Platform=ARM     # or Platform=Win32 (emulator)

# The core alone
SupCore/build.cmd ARM Debug        # -> SupCore/out/ARM/Debug: SupCore.dll/.lib, sqlite3.dll/.lib, cacert.pem
SupCore/build.cmd ARM Debug clean

# Host tests (llvm-mingw x86_64 + googletest from deps/baileys-cpp) -> tests/out, then ctest
tests/build.cmd
```

- `SupCore.vcxproj` is a desktop Makefile project: it has only `Win32`, so the phone platform is
  in its configuration name (`Debug-ARM`, `Debug-x86`, ...), mapped by `Sup.sln`.
- `build.cmd` configures once into `SupCore/out/<Platform>/<Config>/build` (CMake + Ninja from
  `C:\msys64\ucrt64\bin`, llvm-mingw from `C:\tools\llvm-mingw-20261006-msvcrt-x86_64`;
  `CMAKE`, `NINJA`, `LLVM_MINGW` override). Delete that folder after changing CMake options.
- Import libraries for MSVC are made by `llvm-dlltool` from the `.def` lld writes (`import_lib()`
  in `SupCore/CMakeLists.txt`); every image goes through `phone_link()` + `check_imports.py`
  (`build/toolchain/phone.cmake`).
- The first build compiles protoc (host), protobuf, zlib, mbedTLS and baileys-cpp: minutes.

## Shape (spec §3)

- **`Sup.exe`** — the app: MSVC 2013, `v120_wp81`, C++/CX + XAML. Pages, models, platform services.
- **`SupCore.dll`** — the core: llvm-mingw (armv7 / i686, msvcrt, `-static`), C++20. baileys-cpp +
  Sup's `common`/`core`/`daemon` logic, same file and class names as Sup.
- **`sqlite3.dll`** — one SQLite per process, built like the core.
- The seam is **Sup's control protocol** (`Shared/wire`: frames `Hello`, `Reply`, `State`,
  `Changed`, commands) passed through a tiny C ABI (`Shared/sup_core.h`). The core is the only
  writer of `sup.db`; the app reads it read-only and catches up by `seq`. A future daemon moves the
  same DLL into a service exe and the same frames onto a pipe — the app does not change.

## References (read-only — never edit them)

| Path | What to take from it |
|---|---|
| `F:\opt\projects\sup` | the logic to port (core, protocol, schema), its CLAUDE.md and spec |
| `..\EchoHelper` | llvm-mingw toolchain for the phone, `lib/phone` (import libs dumped from the device + `exports_index.tsv`), `tools/check_imports.py`, `lib/appimports` (per-symbol `.def` imports for the app), Sup's wire ported to MSVC 2013 |
| `..\WhatsAppUWP` | **only the look** of the setup wizard and the Zune main page (`docs/superpowers/specs/2026-10-20-setup-flow-design.md`), `lib/phone-x86`. Do not copy its code or structure |
| `..\WhatsAppDecompilated\WhatsApp` | WhatsApp 2.18.370 for WP (Silverlight 8.0): pages, controls, message panels, Metro main page |
| `..\WhatsAppDecompilated\WhatsAppCommon` | `Loc/AppResources.resx` (1880 en-US strings), plurals, date/preview/system-message texts, rich text, emoji (spec §8.7) |
| `C:\Users\yarch\Documents\Visual Studio 2013\Projects\CPPExample` | the project layout and `.vcxproj` form to follow; `Common/` comes from here |

## Rules that bite

- **MSVC 2013 is a partial C++11 compiler.** No `noexcept`, `constexpr`, `namespace a::b {`,
  inheriting constructors; **no implicit move constructors**; **function-local statics are not
  thread-safe**. MSBuild 12: no `NormalizeDirectory`, no `Update=`/`Remove=`.
- **The UI thread never waits**: no SQL, file I/O, `task::get()`/`wait()`, or locks held across
  work on it. Every object has one owning thread (UI or a worker); data crosses threads by value.
- **Nothing C++ crosses `SupCore.dll`**: C ABI only, every export catches everything, no ownership
  transfer, the callback never fires synchronously from `sup_core_post`.
- **Layers are enforced by the build**: `Data/` and `Shared/` compile without WinRT
  (`CompileAsWinRT=false`). Direct imports from phone DLLs outside the SDK live only in
  `Sup/Platform/` (spec §7.6) — WinRT from the SDK first, phone DLLs when WinRT falls short.
- **Every image is import-checked** (`check_imports.py` against `lib/phone/exports_index.tsv`):
  the phone's loader refuses an image with one missing import and says nothing.
- **x86 images say version 6.2** (`llvm-mingw-i686.cmake`): the emulator's loader refuses a
  package DLL marked 6.3 with 0xC000007B, though it is NT 6.3 itself.
- **WP8.1 is not Windows 10**: no `x:Bind`/`x:Phase`, no `KeepLastItemInView`. Check an API
  against `Windows Phone Kits\8.1\References\CommonConfiguration\Neutral\Windows.winmd` before
  relying on it.
- **Strings use WhatsApp's keys and format** (plural values are separator-first arrays,
  `|one|other`); Sup's own keys are prefixed `Sup`. Language switches live through `Loc.Key`, not
  `x:Uid`.
- **baileys-cpp changes go upstream** (`IarChep/BaileysCPP`, `master`), never as local patches.
- **Divergence from Sup is justified in a comment.** Ported files keep Sup's names so a diff with
  MeeGo stays readable.
- **Every header opens with a comment saying why it is shaped this way** (platform bug,
  invariant, what broke before). When behaviour changes, that comment changes with it.
- Code comments in English; docs in Russian.
