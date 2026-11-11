"""Drives the Windows Phone 8.1 emulator (XDE) from the command line: build,
deploy, look at the screen, touch it, press its buttons.

Everything here was found the hard way while running Sup on the emulators
(the probes S1-S4, the main page, the chat); the rules it follows:

- Coordinates are the phone screen's, as `shot` saves it: (0, 0) is the
  top left of the phone's screen, whatever the window's position, skin or
  zoom. The screen is XDE's largest phone-shaped child window; when none is
  found, the skinless WVGA layout (480x800 at 26,78 in the window) is assumed.
- The desktop is read with BitBlt from the screen after the window is brought
  to the front: PrintWindow of XDE gives a white picture.
- A tap or a hold is the mouse (SetCursorPos + mouse_event down/up); a long
  mouse press is the phone's Holding on the main page. Inside a ListView over
  a ScrollViewer (the chat's message list) XDE holds a synthesized press back
  until the release - mouse_event, SendInput and InjectTouchInput alike, with
  or without moves (2026-10-24: PointerPoint timestamps of press and release
  equal) - so a hold there needs a person's hand on the emulator (a real mouse
  press arrives at once) or a phone.
- Mouse MOVES never reach the phone (neither SetCursorPos nor mouse_event
  MOVE while a button is down): drags, flicks and scrolls are real touch
  input (InjectTouchInput), with a 1 px jitter while held still - XDE passes
  a contact on only as it moves. The pressure stays <= 1024.
- Keys reach XDE only once a click inside its window made it the foreground
  window: F1 Back (held ~1.5 s: the task switcher), F2 Start, F3 Search,
  PageUp / PageDown turn the PC keyboard on / off (then `type` writes text).
- A burst of frames is taken in one process (a pipe that closes early kills
  the frames before they are saved) while the action runs on a thread.
- Builds are Win32 Debug, AppxBundle=Never: a plain .appx that AppDeployCmd
  installs - afresh each time with its Dependencies (VCLibs Debug, missing on
  a fresh emulator): /update fails here with 0x81030137. AppDeployCmd is
  called with a list of arguments, never through Git Bash (MSYS rewrites /install as a path). Its output is in the console's
  OEM code page and it sets no exit code on errors.

Run it as `python -I tools/emu.py <command> ...`; `--device N` (or the
SUP_EMU_DEVICE variable) picks the emulator, as `emu.py devices` numbers them
(2 = WVGA 4", 4 = 720p, 6 = 1080p 6"). `deploy` installs afresh and puts the
signed-in Sup saved by `tools/emu-data.py save` back (see CLAUDE.md).

    emu.py build                         # Sup.sln Win32 Debug -> the .appx
    emu.py deploy [--clean [--no-launch]]  # fresh install + the saved sign-in, launched
    emu.py launch
    emu.py shot out.png                  # the phone's screen
    emu.py tap 240 400
    emu.py hold 240 400 [--ms 1500] [--touch]
    emu.py swipe 240 700 240 200 [--ms 300] [--hold-start MS] [--hold-end MS]
    emu.py flick up|down|left|right      # a fast swipe across the middle
    emu.py back [--hold]                 # F1; --hold: the task switcher
    emu.py key start|search|pgup|pgdn|enter|...
    emu.py type "hello"                  # after `key pgup`: the PC keyboard
    emu.py wait [--still 800] [--timeout 20]   # until the screen stops changing
    emu.py burst --frames 40 --every 50 [--tap X Y | --swipe X Y X2 Y2 | --back]
    emu.py screen                        # where the phone's screen is
"""

import argparse
import ctypes
import os
import re
import struct
import subprocess
import sys
import threading
import time
import zlib
from ctypes import wintypes

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SDK = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                   "Microsoft SDKs", "Windows Phone", "v8.1", "Tools")
DEPLOY = os.path.join(SDK, "AppDeploy", "AppDeployCmd.exe")
MSBUILD = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                       "MSBuild", "12.0", "Bin", "MSBuild.exe")


def package_path():
    """The .appx `build` makes: its name carries the manifest's version."""
    with open(os.path.join(ROOT, "Sup", "Package.appxmanifest"), encoding="utf-8") as f:
        version = re.search(r'<Identity\s[^>]*\sVersion="([0-9.]+)"', f.read()).group(1)
    return os.path.join(ROOT, "AppPackages", "Sup", "Sup_%s_Win32_Debug_Test" % version,
                        "Sup_%s_Win32_Debug.appx" % version)


# The skinless WVGA window, when no child window looks like the screen.
FALLBACK_OFFSET = (26, 78, 480, 800)


# ---- pure parts (tools/test_emu.py) -------------------------------------------------

def write_png(path, width, height, bgra):
    """Writes top-down 32-bit BGRA pixels (GetDIBits' order) as an 8-bit RGB PNG."""
    rgb = bytearray(width * height * 3)
    rgb[0::3] = bgra[2::4]
    rgb[1::3] = bgra[1::4]
    rgb[2::3] = bgra[0::4]
    stride = width * 3
    raw = b"".join(b"\x00" + bytes(rgb[y * stride:(y + 1) * stride]) for y in range(height))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(raw, 6)))
        f.write(chunk(b"IEND", b""))


# Width / height of the 8.1 emulators' screens: WVGA and WXGA 3:5, 720p and 1080p 9:16.
SCREEN_SHAPES = (480.0 / 800, 720.0 / 1280, 1080.0 / 1920)


def pick_screen(rects):
    """The largest phone-shaped (portrait, a known aspect within 2 %) rectangle
    of at least 120x200 among (left, top, right, bottom); None if there is none."""
    best, area = None, 0
    for r in rects:
        w, h = r[2] - r[0], r[3] - r[1]
        if w < 120 or h < 200:
            continue
        if not any(abs(float(w) / h - s) <= 0.02 * s for s in SCREEN_SHAPES):
            continue
        if w * h > area:
            best, area = tuple(r), w * h
    return best


def to_desktop(screen, x, y):
    """A point of the phone's screen (as `shot` saves it) on the desktop."""
    w, h = screen[2] - screen[0], screen[3] - screen[1]
    if not (0 <= x < w and 0 <= y < h):
        sys.exit("(%d, %d) is off the phone's %dx%d screen" % (x, y, w, h))
    return screen[0] + int(x), screen[1] + int(y)


def path(x, y, x2, y2, steps):
    """The points of a straight move from (x, y), the start excluded, the end included."""
    steps = max(1, steps)
    return [(int(round(x + (x2 - x) * i / float(steps))), int(round(y + (y2 - y) * i / float(steps))))
            for i in range(1, steps + 1)]


# ---- Win32 ----------------------------------------------------------------------------

if sys.platform == "win32":
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

    WNDENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user32.EnumWindows.argtypes = [WNDENUMPROC, wintypes.LPARAM]
    user32.EnumChildWindows.argtypes = [wintypes.HWND, WNDENUMPROC, wintypes.LPARAM]
    user32.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
    user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user32.IsWindowVisible.argtypes = [wintypes.HWND]
    user32.SetForegroundWindow.argtypes = [wintypes.HWND]
    user32.GetForegroundWindow.restype = wintypes.HWND
    user32.GetDC.argtypes = [wintypes.HWND]
    user32.GetDC.restype = wintypes.HDC
    user32.ReleaseDC.argtypes = [wintypes.HWND, wintypes.HDC]
    user32.mouse_event.argtypes = [wintypes.DWORD, wintypes.DWORD, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
    user32.keybd_event.argtypes = [wintypes.BYTE, wintypes.BYTE, wintypes.DWORD, ctypes.c_void_p]
    user32.VkKeyScanW.argtypes = [wintypes.WCHAR]
    user32.VkKeyScanW.restype = ctypes.c_short
    gdi32.CreateCompatibleDC.argtypes = [wintypes.HDC]
    gdi32.CreateCompatibleDC.restype = wintypes.HDC
    gdi32.CreateCompatibleBitmap.argtypes = [wintypes.HDC, ctypes.c_int, ctypes.c_int]
    gdi32.CreateCompatibleBitmap.restype = wintypes.HBITMAP
    gdi32.SelectObject.argtypes = [wintypes.HDC, wintypes.HGDIOBJ]
    gdi32.SelectObject.restype = wintypes.HGDIOBJ
    gdi32.BitBlt.argtypes = [wintypes.HDC, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                             wintypes.HDC, ctypes.c_int, ctypes.c_int, wintypes.DWORD]
    gdi32.StretchBlt.argtypes = [wintypes.HDC, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                                 wintypes.HDC, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wintypes.DWORD]
    gdi32.GetDIBits.argtypes = [wintypes.HDC, wintypes.HBITMAP, wintypes.UINT, wintypes.UINT,
                                ctypes.c_void_p, ctypes.c_void_p, wintypes.UINT]
    gdi32.SetDIBits.argtypes = [wintypes.HDC, wintypes.HBITMAP, wintypes.UINT, wintypes.UINT,
                                ctypes.c_void_p, ctypes.c_void_p, wintypes.UINT]
    gdi32.SetStretchBltMode.argtypes = [wintypes.HDC, ctypes.c_int]
    gdi32.DeleteObject.argtypes = [wintypes.HGDIOBJ]
    gdi32.DeleteDC.argtypes = [wintypes.HDC]
    gdi32.TextOutW.argtypes = [wintypes.HDC, ctypes.c_int, ctypes.c_int, wintypes.LPCWSTR, ctypes.c_int]
    gdi32.SetTextColor.argtypes = [wintypes.HDC, wintypes.DWORD]
    gdi32.SetBkColor.argtypes = [wintypes.HDC, wintypes.DWORD]
    kernel32.OpenProcess.restype = wintypes.HANDLE
    kernel32.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR,
                                                    ctypes.POINTER(wintypes.DWORD)]
    kernel32.CloseHandle.argtypes = [wintypes.HANDLE]

    # Physical pixels everywhere: the desktop may be scaled.
    try:
        user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))  # per monitor v2
    except (AttributeError, OSError):
        user32.SetProcessDPIAware()

    class BITMAPINFOHEADER(ctypes.Structure):
        _fields_ = [("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG), ("biHeight", wintypes.LONG),
                    ("biPlanes", wintypes.WORD), ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
                    ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", wintypes.LONG),
                    ("biYPelsPerMeter", wintypes.LONG), ("biClrUsed", wintypes.DWORD),
                    ("biClrImportant", wintypes.DWORD)]

    class POINTER_INFO(ctypes.Structure):
        _fields_ = [("pointerType", ctypes.c_uint32), ("pointerId", ctypes.c_uint32), ("frameId", ctypes.c_uint32),
                    ("pointerFlags", ctypes.c_uint32), ("sourceDevice", wintypes.HANDLE),
                    ("hwndTarget", wintypes.HWND), ("ptPixelLocation", wintypes.POINT),
                    ("ptHimetricLocation", wintypes.POINT), ("ptPixelLocationRaw", wintypes.POINT),
                    ("ptHimetricLocationRaw", wintypes.POINT), ("dwTime", wintypes.DWORD),
                    ("historyCount", ctypes.c_uint32), ("InputData", ctypes.c_int32),
                    ("dwKeyStates", wintypes.DWORD), ("PerformanceCount", ctypes.c_uint64),
                    ("ButtonChangeType", ctypes.c_int)]

    class POINTER_TOUCH_INFO(ctypes.Structure):
        _fields_ = [("pointerInfo", POINTER_INFO), ("touchFlags", ctypes.c_uint32), ("touchMask", ctypes.c_uint32),
                    ("rcContact", wintypes.RECT), ("rcContactRaw", wintypes.RECT),
                    ("orientation", ctypes.c_uint32), ("pressure", ctypes.c_uint32)]

    user32.InjectTouchInput.argtypes = [ctypes.c_uint32, ctypes.POINTER(POINTER_TOUCH_INFO)]

MOUSE_DOWN, MOUSE_UP = 0x0002, 0x0004
KEY_UP = 0x0002
TOUCH_DOWN = 0x10000 | 0x2 | 0x4    # POINTER_FLAG_DOWN | INRANGE | INCONTACT
TOUCH_UPDATE = 0x20000 | 0x2 | 0x4  # POINTER_FLAG_UPDATE | INRANGE | INCONTACT
TOUCH_UP = 0x40000                  # POINTER_FLAG_UP
KEYS = {"back": 0x70, "start": 0x71, "search": 0x72, "pgup": 0x21, "pgdn": 0x22, "enter": 0x0D,
        "esc": 0x1B, "tab": 0x09, "bksp": 0x08, "up": 0x26, "down": 0x28, "left": 0x25, "right": 0x27,
        "f1": 0x70, "f2": 0x71, "f3": 0x72, "f6": 0x75, "f7": 0x76, "f9": 0x78, "f10": 0x79}


def _rect(hwnd):
    r = wintypes.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    return (r.left, r.top, r.right, r.bottom)


def _title(hwnd):
    buf = ctypes.create_unicode_buffer(256)
    user32.GetWindowTextW(hwnd, buf, 256)
    return buf.value


def _image(pid):
    h = kernel32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not h:
        return ""
    try:
        buf = ctypes.create_unicode_buffer(520)
        n = wintypes.DWORD(520)
        return buf.value if kernel32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(n)) else ""
    finally:
        kernel32.CloseHandle(h)


def emulator_windows():
    """[(hwnd, title)] of the XDE windows on the desktop, largest first."""
    found = []

    def each(hwnd, _):
        if user32.IsWindowVisible(hwnd):
            pid = wintypes.DWORD()
            user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
            if os.path.basename(_image(pid.value)).lower() == "xde.exe":
                r = _rect(hwnd)
                found.append(((r[2] - r[0]) * (r[3] - r[1]), hwnd, _title(hwnd)))
        return True

    user32.EnumWindows(WNDENUMPROC(each), 0)
    return [(h, t) for _, h, t in sorted(found, key=lambda f: -f[0])]


def device_names():
    """{index: name} of AppDeployCmd /EnumerateDevices (0 is the phone)."""
    out = run([DEPLOY, "/EnumerateDevices"], check=False)
    names = {}
    for line in out.splitlines():
        m = re.match(r"\s*(\d+)\s+(.+?)\s*$", line)
        if m:
            names[int(m.group(1))] = m.group(2)
    return names


class Emulator:
    """One XDE window and the phone's screen inside it."""

    def __init__(self, device):
        windows = emulator_windows()
        if not windows:
            sys.exit("no emulator is running (emu.py deploy starts one)")
        self.hwnd = None
        if device is not None and len(windows) > 1:
            name = device_names().get(device, "")
            for h, t in windows:
                if name and t.startswith(name):
                    self.hwnd = h
            if self.hwnd is None:
                sys.exit("no emulator window titled %r among %s" % (name, [t for _, t in windows]))
        if self.hwnd is None:
            self.hwnd = windows[0][0]
        self.screen = self._find_screen()

    def _find_screen(self):
        rects = []

        def each(hwnd, _):
            if user32.IsWindowVisible(hwnd):
                rects.append(_rect(hwnd))
            return True

        user32.EnumChildWindows(self.hwnd, WNDENUMPROC(each), 0)
        found = pick_screen(rects)
        if found:
            return found
        l, t = _rect(self.hwnd)[:2]
        x, y, w, h = FALLBACK_OFFSET
        return (l + x, t + y, l + x + w, t + y + h)

    @property
    def size(self):
        return self.screen[2] - self.screen[0], self.screen[3] - self.screen[1]

    def front(self):
        user32.SetForegroundWindow(self.hwnd)
        time.sleep(0.15)

    def focus(self):
        """Keys reach the phone only after a click in XDE's window: one on its frame
        above the screen (the status bar when there is no frame there)."""
        self.front()
        win = _rect(self.hwnd)
        x, y = (self.screen[0] + self.screen[2]) // 2, self.screen[1] - 12
        if y < win[1] + 4:
            y = self.screen[1] + 4
        user32.SetCursorPos(x, y)
        user32.mouse_event(MOUSE_DOWN, 0, 0, 0, None)
        user32.mouse_event(MOUSE_UP, 0, 0, 0, None)
        time.sleep(0.2)

    # -- seeing

    def grab(self):
        """(width, height, BGRA top-down bytes) of the phone's screen now."""
        w, h = self.size
        screen_dc = user32.GetDC(None)
        mem = gdi32.CreateCompatibleDC(screen_dc)
        bmp = gdi32.CreateCompatibleBitmap(screen_dc, w, h)
        old = gdi32.SelectObject(mem, bmp)
        gdi32.BitBlt(mem, 0, 0, w, h, screen_dc, self.screen[0], self.screen[1], 0x00CC0020)  # SRCCOPY
        gdi32.SelectObject(mem, old)
        data = _bits(mem, bmp, w, h)
        gdi32.DeleteObject(bmp)
        gdi32.DeleteDC(mem)
        user32.ReleaseDC(None, screen_dc)
        return w, h, data

    def shot(self, out):
        self.front()
        time.sleep(0.25)
        w, h, data = self.grab()
        write_png(out, w, h, data)
        return out

    # -- touching

    def tap(self, x, y, ms=60):
        dx, dy = to_desktop(self.screen, x, y)
        self.front()
        user32.SetCursorPos(dx, dy)
        user32.mouse_event(MOUSE_DOWN, 0, 0, 0, None)
        time.sleep(ms / 1000.0)
        user32.mouse_event(MOUSE_UP, 0, 0, 0, None)

    def touch(self, points, hold_start_ms=0, hold_end_ms=0, step_ms=10):
        """One finger down on points[0], along the rest, up on the last."""
        pts = [to_desktop(self.screen, x, y) for x, y in points]
        self.front()
        if not user32.InitializeTouchInjection(1, 3):  # TOUCH_FEEDBACK_NONE
            sys.exit("InitializeTouchInjection: error %d" % ctypes.get_last_error())

        def send(p, flags):
            c = POINTER_TOUCH_INFO()
            c.pointerInfo.pointerType = 2  # PT_TOUCH
            c.pointerInfo.pointerFlags = flags
            c.pointerInfo.ptPixelLocation.x, c.pointerInfo.ptPixelLocation.y = p
            c.touchMask = 0x1 | 0x2 | 0x4  # CONTACTAREA | ORIENTATION | PRESSURE
            c.orientation, c.pressure = 90, 512
            c.rcContact.left, c.rcContact.right = p[0] - 2, p[0] + 2
            c.rcContact.top, c.rcContact.bottom = p[1] - 2, p[1] + 2
            if not user32.InjectTouchInput(1, ctypes.byref(c)):
                sys.exit("InjectTouchInput: error %d" % ctypes.get_last_error())

        def still(p, ms):
            # XDE passes a contact on as it moves: a 1 px jitter, back on p at the end
            # (an UP elsewhere than the last update is refused, error 87).
            n = int(ms / 16)
            for i in range(n):
                time.sleep(0.016)
                send((p[0] + (i % 2 if i < n - 1 else 0), p[1]), TOUCH_UPDATE)

        send(pts[0], TOUCH_DOWN)
        still(pts[0], hold_start_ms)
        for p in pts[1:]:
            time.sleep(step_ms / 1000.0)
            send(p, TOUCH_UPDATE)
        still(pts[-1], hold_end_ms)
        send(pts[-1], TOUCH_UP)

    def swipe(self, x, y, x2, y2, ms=300, hold_start_ms=0, hold_end_ms=0):
        self.touch([(x, y)] + path(x, y, x2, y2, max(2, ms // 10)), hold_start_ms, hold_end_ms)

    # -- keys

    def key(self, vk, hold_ms=0):
        self.focus()
        scan = user32.MapVirtualKeyW(vk, 0) & 0xFF
        user32.keybd_event(vk, scan, 0, None)
        for _ in range(int(hold_ms / 100)):  # a held key repeats
            time.sleep(0.1)
            user32.keybd_event(vk, scan, 0, None)
        time.sleep(0.06)
        user32.keybd_event(vk, scan, KEY_UP, None)

    def type(self, text):
        self.focus()
        for ch in text:
            code = user32.VkKeyScanW(ch)
            if code == -1:
                sys.exit("%r has no key on this keyboard layout" % ch)
            vk, shift = code & 0xFF, (code >> 8) & 1
            if shift:
                user32.keybd_event(0x10, 0x2A, 0, None)
            user32.keybd_event(vk, user32.MapVirtualKeyW(vk, 0) & 0xFF, 0, None)
            user32.keybd_event(vk, user32.MapVirtualKeyW(vk, 0) & 0xFF, KEY_UP, None)
            if shift:
                user32.keybd_event(0x10, 0x2A, KEY_UP, None)
            time.sleep(0.03)


def _bits(dc, bmp, w, h):
    info = BITMAPINFOHEADER()
    info.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    info.biWidth, info.biHeight = w, -h  # top-down
    info.biPlanes, info.biBitCount = 1, 32
    buf = ctypes.create_string_buffer(w * h * 4)
    gdi32.GetDIBits(dc, bmp, 0, h, buf, ctypes.byref(info), 0)
    return buf.raw


def contact_sheet(frames, out, cols=8, scale=4):
    """frames: [(ms, w, h, bgra)] -> one PNG, 1/scale each, labelled "<n> <ms>ms"."""
    w, h = frames[0][1], frames[0][2]
    tw, th, label = w // scale, h // scale, 14
    rows = (len(frames) + cols - 1) // cols
    sw, sh = cols * tw, rows * (th + label)
    screen_dc = user32.GetDC(None)
    sheet_dc = gdi32.CreateCompatibleDC(screen_dc)
    sheet = gdi32.CreateCompatibleBitmap(screen_dc, sw, sh)
    gdi32.SelectObject(sheet_dc, sheet)
    gdi32.SetStretchBltMode(sheet_dc, 4)  # HALFTONE
    gdi32.SetTextColor(sheet_dc, 0xFFFFFF)
    gdi32.SetBkColor(sheet_dc, 0x404040)
    frame_dc = gdi32.CreateCompatibleDC(screen_dc)
    info = BITMAPINFOHEADER()
    info.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    info.biWidth, info.biHeight, info.biPlanes, info.biBitCount = w, -h, 1, 32
    for i, (ms, _, _, data) in enumerate(frames):
        x, y = (i % cols) * tw, (i // cols) * (th + label)
        bmp = gdi32.CreateCompatibleBitmap(screen_dc, w, h)
        gdi32.SetDIBits(frame_dc, bmp, 0, h, data, ctypes.byref(info), 0)
        old = gdi32.SelectObject(frame_dc, bmp)
        gdi32.StretchBlt(sheet_dc, x, y + label, tw, th, frame_dc, 0, 0, w, h, 0x00CC0020)
        gdi32.SelectObject(frame_dc, old)
        gdi32.DeleteObject(bmp)
        text = "%d %dms" % (i, ms)
        gdi32.TextOutW(sheet_dc, x + 2, y, text, len(text))
    write_png(out, sw, sh, _bits(sheet_dc, sheet, sw, sh))
    gdi32.DeleteDC(frame_dc)
    gdi32.DeleteObject(sheet)
    gdi32.DeleteDC(sheet_dc)
    user32.ReleaseDC(None, screen_dc)


# ---- tools ------------------------------------------------------------------------------

def run(args, check=True):
    """Runs a tool and returns its output, read in the console's OEM code page
    (the SDK tools); with check, a failure - an exit code or a line starting with
    an error word, since AppDeployCmd sets no exit code - ends the script."""
    p = subprocess.run(args, capture_output=True)
    out = (p.stdout + p.stderr).decode("cp866", "replace")
    if check and (p.returncode != 0 or re.search(r"^\s*(Ошибка|Error)\b", out, re.M | re.I)):
        sys.exit("%s failed:\n%s" % (os.path.basename(args[0]), out.strip()))
    return out


def product_id():
    with open(os.path.join(ROOT, "Sup", "Package.appxmanifest"), encoding="utf-8") as f:
        return re.search(r'PhoneProductId="([0-9a-fA-F-]+)"', f.read()).group(1)


def cmd_build(a):
    log = os.path.join(ROOT, "Debug", "emu-build.log")
    os.makedirs(os.path.dirname(log), exist_ok=True)
    with open(log, "wb") as f:
        p = subprocess.run([MSBUILD, os.path.join(ROOT, "Sup.sln"), "-p:Configuration=Debug",
                            "-p:Platform=Win32", "-p:AppxBundle=Never", "-m", "-v:m", "-nologo"],
                           stdout=f, stderr=subprocess.STDOUT)
    text = open(log, "rb").read().decode("cp866", "replace")
    errors = [l for l in text.splitlines() if " error " in l]
    for l in errors[:20]:
        print(l.strip())
    print("build %s (%d errors), log: %s" % ("ok" if p.returncode == 0 else "FAILED", len(errors), log))
    if p.returncode != 0:
        sys.exit(1)


def install_dependencies(a):
    """The package's Dependencies/x86 (VCLibs Debug): a fresh emulator lacks them and
    AppDeployCmd then refuses Sup ("did not pass dependency checks"). Installing one
    already there fails harmlessly."""
    deps = os.path.join(os.path.dirname(a.package), "Dependencies", "x86")
    for name in sorted(os.listdir(deps)) if os.path.isdir(deps) else []:
        run([DEPLOY, "/install", os.path.join(deps, name), "/targetdevice:%d" % a.device], check=False)


def cmd_deploy(a):
    """A fresh install - AppDeployCmd /update fails on these emulators (0x81030137)
    - and, unless --clean, the saved sign-in put back (tools/emu-data.py)."""
    install_dependencies(a)
    saved = os.path.join(os.environ.get("LOCALAPPDATA", ""), "SupRT", "emu-data")
    if not a.clean and os.path.isdir(saved):
        args = [sys.executable, "-I", os.path.join(ROOT, "tools", "emu-data.py"), "restore",
                "--device", str(a.device), "--install", a.package]
        p = subprocess.run(args, capture_output=True)
        print((p.stdout + p.stderr).decode("utf-8", "replace").strip().splitlines()[-1:])
        if p.returncode != 0:
            sys.exit(1)
        return  # restore launches it
    run([DEPLOY, "/uninstall", product_id(), "/targetdevice:%d" % a.device], check=False)
    print(run([DEPLOY, "/install", a.package, "/targetdevice:%d" % a.device]).strip())
    if not a.no_launch:
        cmd_launch(a)


def cmd_launch(a):
    print(run([DEPLOY, "/launch", product_id(), "/targetdevice:%d" % a.device]).strip())


def cmd_devices(a):
    for i, name in sorted(device_names().items()):
        print("%d  %s" % (i, name))
    for h, t in emulator_windows():
        print("running: %s" % t)


def cmd_screen(a):
    e = Emulator(a.device)
    print("window %r at %s, screen %dx%d at %s" % (_title(e.hwnd), _rect(e.hwnd)[:2], e.size[0], e.size[1],
                                                  e.screen[:2]))


def cmd_shot(a):
    print(Emulator(a.device).shot(os.path.abspath(a.out)))


def cmd_tap(a):
    Emulator(a.device).tap(a.x, a.y)


def cmd_hold(a):
    e = Emulator(a.device)
    if a.touch:
        e.touch([(a.x, a.y)], hold_start_ms=a.ms)
    else:
        e.tap(a.x, a.y, ms=a.ms)


def cmd_swipe(a):
    Emulator(a.device).swipe(a.x, a.y, a.x2, a.y2, a.ms, a.hold_start, a.hold_end)


def cmd_flick(a):
    e = Emulator(a.device)
    w, h = e.size
    cx, cy = w // 2, h // 2
    dx, dy = {"up": (0, -h * 3 // 8), "down": (0, h * 3 // 8),
              "left": (-w * 3 // 8, 0), "right": (w * 3 // 8, 0)}[a.direction]
    e.swipe(cx - dx // 2, cy - dy // 2, cx + dx // 2, cy + dy // 2, a.ms)


def cmd_back(a):
    Emulator(a.device).key(KEYS["back"], 1500 if a.hold else 0)


def cmd_key(a):
    name = a.name.lower()
    if name not in KEYS:
        sys.exit("keys: " + ", ".join(sorted(KEYS)))
    Emulator(a.device).key(KEYS[name], a.ms)


def cmd_type(a):
    Emulator(a.device).type(a.text)


def cmd_wait(a):
    e = Emulator(a.device)
    e.front()
    start = time.time()
    last, since = None, time.time()
    while time.time() - start < a.timeout:
        sig = zlib.crc32(e.grab()[2])
        if sig != last:
            last, since = sig, time.time()
        elif (time.time() - since) * 1000 >= a.still:
            print("still after %.1f s" % (time.time() - start))
            return
        time.sleep(0.1)
    sys.exit("the screen kept changing for %d s" % a.timeout)


def cmd_burst(a):
    e = Emulator(a.device)
    e.front()
    action = None
    if a.tap:
        action = lambda: e.tap(a.tap[0], a.tap[1])  # noqa: E731
    elif a.swipe:
        action = lambda: e.swipe(*a.swipe, ms=a.swipe_ms)  # noqa: E731
    elif a.back:
        action = lambda: e.key(KEYS["back"])  # noqa: E731
    elif a.launch:
        action = lambda: run([DEPLOY, "/launch", product_id(), "/targetdevice:%d" % a.device])  # noqa: E731
    frames = []
    clock = time.time()
    worker = threading.Thread(target=action) if action else None
    if worker:
        time.sleep(a.lead / 1000.0)
        frames.append((int((time.time() - clock) * 1000),) + e.grab())
        worker.start()
    while len(frames) < a.frames:
        frames.append((int((time.time() - clock) * 1000),) + e.grab())
        time.sleep(a.every / 1000.0)
    if worker:
        worker.join()
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    for i, (_, w, h, data) in enumerate(frames):
        write_png(os.path.join(out, "%s%02d.png" % (a.prefix, i)), w, h, data)
    sheet = os.path.join(out, "%s-sheet.png" % a.prefix)
    contact_sheet(frames, sheet)
    changes = [i for i in range(1, len(frames)) if frames[i][3] != frames[i - 1][3]]
    print("%d frames, changes at %s\n%s" % (len(frames), changes, sheet))


def main(argv=None):
    sys.stdout.reconfigure(errors="replace")
    env_device = os.environ.get("SUP_EMU_DEVICE")
    top = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    top.add_argument("--device", type=int, default=int(env_device) if env_device else 2)
    sub = top.add_subparsers(dest="command", required=True)

    def add(name, fn, **kw):
        p = sub.add_parser(name, **kw)
        p.set_defaults(fn=fn)
        return p

    add("build", cmd_build, help="Sup.sln Win32 Debug, a plain .appx")
    p = add("deploy", cmd_deploy, help="fresh install with the saved sign-in, launched")
    p.add_argument("--package", default=package_path())
    p.add_argument("--clean", action="store_true", help="without the saved sign-in")
    p.add_argument("--no-launch", action="store_true", help="with --clean")
    add("launch", cmd_launch)
    add("devices", cmd_devices)
    add("screen", cmd_screen)
    p = add("shot", cmd_shot)
    p.add_argument("out")
    p = add("tap", cmd_tap)
    p.add_argument("x", type=int)
    p.add_argument("y", type=int)
    p = add("hold", cmd_hold)
    p.add_argument("x", type=int)
    p.add_argument("y", type=int)
    p.add_argument("--ms", type=int, default=1500)
    p.add_argument("--touch", action="store_true", help="a touch held still instead of the mouse")
    p = add("swipe", cmd_swipe)
    for n in ("x", "y", "x2", "y2"):
        p.add_argument(n, type=int)
    p.add_argument("--ms", type=int, default=300)
    p.add_argument("--hold-start", type=int, default=0)
    p.add_argument("--hold-end", type=int, default=0)
    p = add("flick", cmd_flick)
    p.add_argument("direction", choices=("up", "down", "left", "right"), help="the way the finger goes")
    p.add_argument("--ms", type=int, default=80)
    p = add("back", cmd_back)
    p.add_argument("--hold", action="store_true")
    p = add("key", cmd_key)
    p.add_argument("name")
    p.add_argument("--ms", type=int, default=0)
    p = add("type", cmd_type)
    p.add_argument("text")
    p = add("wait", cmd_wait)
    p.add_argument("--still", type=int, default=800)
    p.add_argument("--timeout", type=int, default=20)
    p = add("burst", cmd_burst)
    p.add_argument("--frames", type=int, default=40)
    p.add_argument("--every", type=int, default=50)
    p.add_argument("--out", default=".")
    p.add_argument("--prefix", default="b")
    p.add_argument("--lead", type=int, default=100, help="ms before the action")
    g = p.add_mutually_exclusive_group()
    g.add_argument("--tap", type=int, nargs=2)
    g.add_argument("--swipe", type=int, nargs=4)
    g.add_argument("--back", action="store_true")
    g.add_argument("--launch", action="store_true")
    p.add_argument("--swipe-ms", type=int, default=300)
    a = top.parse_args(argv)
    a.fn(a)


if __name__ == "__main__":
    main()
