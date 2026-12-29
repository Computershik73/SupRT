<p align="center"><img src="Sup/Assets/Logo.scale-240.png" width="120" alt="Sup"></p>

# Sup for Windows Phone

A WhatsApp client for **Windows Phone 8.1** (and Windows 10 Mobile). It is a
linked device, like WhatsApp Web: the phone with WhatsApp stays the primary
one, and Sup signs in with a QR code or an eight-character code. Written in
pure **C++/CX + XAML** (WinRT), with no Qt and no C#. The logic is ported
from Sup for MeeGo Harmattan; the protocol is
[baileys-cpp](https://github.com/IarChep/baileys-cpp), a C++ port of
[Baileys](https://github.com/WhiskeySockets/Baileys).

> Sup is an unofficial client, not affiliated with WhatsApp or Meta.

## Features

- **Messaging**: text with emoji and formatting, replies (swipe a message),
  forwarding, starred messages, deleting, search in a chat, jumping to a day
  through a list of months, delivery and read receipts.
- **Attachments**: photos, videos, documents, voice notes (recorded and
  played), stickers (your own from any picture), contacts, a place on the map.
- **Groups**: creating them, participants, admins.
- **Calls**, one to one: voice and video; the screen turns off at the ear.
- **Statuses**: viewing them and posting your own photos and videos.
- **Profile**, contact and group info, a chat's media, a full-screen viewer
  with zoom.
- **Live tile** and a lock screen badge; pinning a chat to Start.
- **Background**: the `supd` service keeps the connection and shows
  notifications while the app is closed.
- **Themes**: same as the phone, dark, black, light. **Languages**: English,
  Russian, German, Spanish, Turkish and Czech, switched on the fly.

The look is "modern Metro": WhatsApp 2.16 for Windows Phone, carried forward
into modern Metro (`docs/superpowers/specs/2026-11-13-modern-metro-design.md`).

## Installing

The package is `Sup_<version>_arm.appxbundle`, signed with a self-signed
`CN=IarChep` certificate; it installs on a developer-unlocked phone (the 8.1
SDK's Windows Phone Application Deployment, or similar).

Calls need reserved capabilities (`ID_CAP_BUILTIN_SHUTDOWN`,
`ID_CAP_AUDIO_INTERNAL`, in `Sup/WindowsPhoneReservedAppInfo.xml`), so the
package installs only on a **capability-unlocked** phone; a stock phone and
the emulator refuse it.

## Building

You need:

- Visual Studio 2013 with the Windows Phone 8.1 SDK (MSBuild 12);
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (msvcrt, x86_64 host),
  by default in `C:\tools\llvm-mingw-20261006-msvcrt-x86_64`, otherwise set
  `LLVM_MINGW`;
- CMake and Ninja (by default from `C:\msys64\ucrt64\bin`);
- Python 3.

```sh
git clone --recursive https://github.com/Computershik73/SupRT.git
# or, in a clone you already have:
git submodule update --init --recursive --depth 1

MSBUILD="C:/Program Files (x86)/MSBuild/12.0/Bin/MSBuild.exe"
"$MSBUILD" Sup.sln -p:Configuration=Release -p:Platform=ARM   # the phone
"$MSBUILD" Sup.sln -p:Configuration=Debug -p:Platform=Win32   # the emulator

tests/build.cmd   # tests of the core and Data/ on the PC (googletest)
```

The first build compiles protobuf, zlib, mbedTLS, libwebp and baileys-cpp,
which takes minutes. The package is signed with `Sup/Sup_SigningKey.pfx` if
it is there (it is not in git), or with any other key:
`-p:SupSigningKey=<pfx>`.

## Layout

| Part | What it is |
|---|---|
| `Sup/` | the app: MSVC 2013, C++/CX + XAML - pages, models, platform services. `Sup/Data/` is plain C++11 with no WinRT, tested on the PC |
| `SupCore/` | the core (`SupCore.dll`): llvm-mingw, C++23 - baileys-cpp, the `sup.db` store (SQLite), messages, media, calls, tiles |
| `SupDaemon/` | `supd.exe` - a background NT service running the same core, linked to the app over a named pipe |
| `Shared/` | the protocol between the app and the core (frames over a tiny C ABI) |
| `tests/` | tests on the PC |
| `tools/` | resource generators (fonts, icons, shadows, emoji tables), driving the emulator |
| `docs/` | specs and plans (in Russian) |

More in [docs/superpowers/specs/2026-10-21-suprt-design.md](docs/superpowers/specs/2026-10-21-suprt-design.md)
and [CLAUDE.md](CLAUDE.md).
