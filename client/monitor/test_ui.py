"""Native Windows control smoke test; no credentials, microphone or captured audio."""
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import subprocess
import sys
import time
import struct
import zlib

u = c.windll.user32
u.SetProcessDPIAware()
u.FindWindowW.argtypes = [w.LPCWSTR, w.LPCWSTR]
u.FindWindowW.restype = w.HWND
u.GetDlgItem.argtypes = [w.HWND, c.c_int]
u.GetDlgItem.restype = w.HWND
u.SendMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
u.SendMessageW.restype = c.c_ssize_t
u.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
u.PostMessageW.restype = w.BOOL
u.IsWindowVisible.argtypes = [w.HWND]
u.IsWindowVisible.restype = w.BOOL
u.IsWindowEnabled.argtypes = [w.HWND]
u.IsWindowEnabled.restype = w.BOOL
u.GetWindowRect.argtypes = [w.HWND, c.POINTER(w.RECT)]
u.GetWindowRect.restype = w.BOOL
u.WindowFromPoint.argtypes = [w.POINT]
u.WindowFromPoint.restype = w.HWND
u.SetForegroundWindow.argtypes = [w.HWND]
u.GetWindowLongW.argtypes = [w.HWND, c.c_int]
u.GetWindowLongW.restype = c.c_long
u.GetClientRect.argtypes = [w.HWND, c.POINTER(w.RECT)]
u.GetClientRect.restype = w.BOOL
u.GetWindowTextW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
u.GetWindowTextW.restype = c.c_int
u.SetWindowTextW.argtypes = [w.HWND, w.LPCWSTR]
u.SetWindowTextW.restype = w.BOOL

class BitmapInfoHeader(c.Structure):
    _fields_ = [('size', w.DWORD), ('width', w.LONG), ('height', w.LONG),
                ('planes', w.WORD), ('bits', w.WORD), ('compression', w.DWORD),
                ('image_size', w.DWORD), ('xppm', w.LONG), ('yppm', w.LONG),
                ('used', w.DWORD), ('important', w.DWORD)]

class BitmapInfo(c.Structure):
    _fields_ = [('header', BitmapInfoHeader), ('colors', w.DWORD * 3)]

g = c.windll.gdi32
u.GetDC.argtypes = [w.HWND]; u.GetDC.restype = w.HDC
u.ReleaseDC.argtypes = [w.HWND, w.HDC]
u.PrintWindow.argtypes = [w.HWND, w.HDC, w.UINT]; u.PrintWindow.restype = w.BOOL
g.CreateCompatibleDC.argtypes = [w.HDC]; g.CreateCompatibleDC.restype = w.HDC
g.CreateCompatibleBitmap.argtypes = [w.HDC, c.c_int, c.c_int]; g.CreateCompatibleBitmap.restype = w.HBITMAP
g.SelectObject.argtypes = [w.HDC, w.HGDIOBJ]; g.SelectObject.restype = w.HGDIOBJ
g.DeleteObject.argtypes = [w.HGDIOBJ]
g.DeleteDC.argtypes = [w.HDC]
g.GetDIBits.argtypes = [w.HDC, w.HBITMAP, w.UINT, w.UINT, c.c_void_p, c.POINTER(BitmapInfo), w.UINT]
g.GetDIBits.restype = c.c_int

def capture_window(hwnd, name):
    rect = w.RECT()
    if not u.GetWindowRect(hwnd, c.byref(rect)):
        raise RuntimeError('GetWindowRect failed: ' + name)
    width, height = rect.right - rect.left, rect.bottom - rect.top
    if width <= 0 or height <= 0 or width * height > 16000000:
        raise RuntimeError('invalid screenshot dimensions: ' + name)
    screen = u.GetDC(None)
    dc = g.CreateCompatibleDC(screen)
    bmp = g.CreateCompatibleBitmap(screen, width, height)
    if not screen or not dc or not bmp:
        raise RuntimeError('cannot allocate screenshot bitmap: ' + name)
    old = g.SelectObject(dc, bmp)
    try:
        if not u.PrintWindow(hwnd, dc, 2):
            raise RuntimeError('PrintWindow failed: ' + name)
        g.SelectObject(dc, old)
        info = BitmapInfo()
        info.header.size = c.sizeof(BitmapInfoHeader)
        info.header.width, info.header.height = width, -height
        info.header.planes, info.header.bits = 1, 32
        pixels = (c.c_ubyte * (width * height * 4))()
        if g.GetDIBits(dc, bmp, 0, height, pixels, c.byref(info), 0) != height:
            raise RuntimeError('GetDIBits failed: ' + name)
        bgra = bytes(pixels)
        if len(set(bgra[::max(4, len(bgra) // 4096)])) < 2:
            raise RuntimeError('screenshot appears blank: ' + name)
        rgba = bytearray(len(bgra))
        rgba[0::4], rgba[1::4], rgba[2::4] = bgra[2::4], bgra[1::4], bgra[0::4]
        rgba[3::4] = b'\xff' * (width * height)
        stride = width * 4
        scanlines = b''.join(b'\x00' + rgba[y * stride:(y + 1) * stride] for y in range(height))
        def chunk(kind, data):
            return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)
        png = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0)) +
               chunk(b'IDAT', zlib.compress(scanlines, 6)) + chunk(b'IEND', b''))
        out = Path('probe-results/screenshots'); out.mkdir(parents=True, exist_ok=True)
        (out / name).write_bytes(png)
        print(f'PASS screenshot {name}: {width}x{height}')
        return width, height, rgba
    finally:
        g.DeleteObject(bmp); g.DeleteDC(dc); u.ReleaseDC(None, screen)

# Minimal MSAA client so custom-drawn buttons can be activated through their
# published control contract (ui_a11y.c) instead of guessed pixel positions.
# AccessibleObjectFromWindow 需要先初始化 COM（STA），否则带 VARIANT 参数的 IAccessible 方法封送失败。
c.windll.ole32.CoInitializeEx.argtypes = [c.c_void_p, w.DWORD]
c.windll.ole32.CoInitializeEx.restype = c.c_long
c.windll.ole32.CoInitializeEx(None, 2)  # COINIT_APARTMENTTHREADED
oleacc = c.windll.oleacc
oleaut = c.windll.oleaut32

class _Guid(c.Structure):
    _fields_ = [('Data1', w.DWORD), ('Data2', w.WORD), ('Data3', w.WORD),
                ('Data4', c.c_ubyte * 8)]

class _Variant(c.Structure):
    _fields_ = [('vt', w.WORD), ('wReserved1', w.WORD), ('wReserved2', w.WORD),
                ('wReserved3', w.WORD), ('data', c.c_byte * 16)]

IID_IACCESSIBLE = _Guid(0x618736e0, 0x3c3d, 0x11cf,
                        (c.c_ubyte * 8)(0x81, 0x0c, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71))
oleacc.AccessibleObjectFromWindow.argtypes = [w.HWND, w.DWORD, c.c_void_p, c.POINTER(c.c_void_p)]
oleacc.AccessibleObjectFromWindow.restype = c.c_long
oleaut.SysFreeString.argtypes = [c.c_void_p]
oleaut.SysFreeString.restype = None

# Live MSAA trees change length asynchronously (toast expiry, adapter refresh),
# so child indices shift between cross-process COM calls. All readers below treat
# E_INVALIDARG as a transient snapshot mismatch and retry consistent passes.
class _Accessible:
    def __init__(self, hwnd):
        p = c.c_void_p()
        hr = oleacc.AccessibleObjectFromWindow(
            hwnd, w.DWORD(0xFFFFFFFC), c.cast(c.byref(IID_IACCESSIBLE), c.c_void_p), c.byref(p))
        if hr != 0 or not p.value:
            raise RuntimeError('AccessibleObjectFromWindow failed hr=0x%08X' % (hr & 0xffffffff))
        self.ptr = p.value
        self.vt = c.cast(self.ptr, c.POINTER(c.POINTER(c.c_void_p))).contents

    def _fn(self, index, restype, *argtypes):
        return c.WINFUNCTYPE(restype, c.c_void_p, *argtypes)(self.vt[index])

    # Win32 SUCCEEDED(hr) means hr >= 0: S_FALSE (1) is success (empty BSTR), not failure.
    def try_count(self):
        n = c.c_long()
        hr = self._fn(8, c.c_long, c.POINTER(c.c_long))(self.ptr, c.byref(n))
        return n.value if hr >= 0 and n.value >= 0 else None

    def try_name(self, cid):
        out = c.c_void_p()
        v = _Variant(); v.vt = 3
        c.c_long.from_buffer(v, 8).value = cid
        hr = self._fn(10, c.c_long, _Variant, c.POINTER(c.c_void_p))(self.ptr, v, c.byref(out))
        if hr < 0:
            return None
        if not out.value:
            return ''
        try:
            return c.wstring_at(out.value)
        finally:
            oleaut.SysFreeString(out)

    def try_state(self, cid):
        v = _Variant()
        arg = _Variant(); arg.vt = 3
        c.c_long.from_buffer(arg, 8).value = cid
        hr = self._fn(14, c.c_long, _Variant, c.POINTER(_Variant))(self.ptr, arg, c.byref(v))
        if hr < 0 or v.vt != 3:
            return None
        return c.c_long.from_buffer(v, 8).value

    def try_action(self, cid):
        v = _Variant(); v.vt = 3
        c.c_long.from_buffer(v, 8).value = cid
        hr = self._fn(25, c.c_long, _Variant)(self.ptr, v)
        return hr >= 0

    def release(self):
        self._fn(2, w.ULONG)(self.ptr)

def scan_names(acc, limit=100):
    # MSAA simple children here are a contiguous array items[cid-1] (ui_a11y.c child_item);
    # the first E_INVALIDARG marks the live end. Do not gate on a separate count() call,
    # which can race with toast expiry or adapter updates between calls.
    out = []
    for cid in range(1, limit + 1):
        nm = acc.try_name(cid)
        if nm is None:
            break
        out.append(nm)
    return out

def msaa_names_once(hwnd):
    acc = _Accessible(hwnd)
    try:
        return scan_names(acc)
    finally:
        acc.release()

def invoke_accessible_child(hwnd, name):
    acc = _Accessible(hwnd)
    try:
        for _ in range(40):
            names = scan_names(acc)
            if name in names:
                cid = names.index(name) + 1
                if acc.try_name(cid) == name and acc.try_action(cid):
                    return
            time.sleep(.08)
    finally:
        acc.release()
    raise AssertionError('accessible child %r could not be invoked; msaa=%r' % (name, msaa_names_once(hwnd)))

def accessible_child_state(hwnd, name):
    acc = _Accessible(hwnd)
    try:
        for _ in range(40):
            names = scan_names(acc)
            if name in names:
                cid = names.index(name) + 1
                st = acc.try_state(cid)
                if st is not None and acc.try_name(cid) == name:
                    return st
            time.sleep(.06)
    finally:
        acc.release()
    raise AssertionError('accessible state for %r unavailable; msaa=%r' % (name, msaa_names_once(hwnd)))

def ensure_drawers_closed(hwnd):
    # Main-window '设置' button is only exposed when no drawer is open (ui_a11y.c).
    for _ in range(25):
        acc = _Accessible(hwnd)
        ok = False
        try:
            names = scan_names(acc)
            if '设置' in names:
                return
            if '关闭' in names:
                cid = names.index('关闭') + 1
                if acc.try_name(cid) == '关闭':
                    ok = acc.try_action(cid)
        finally:
            acc.release()
        if not ok:
            u.SendMessageW(hwnd, 0x0100, 0x1B, 0)  # WM_KEYDOWN VK_ESCAPE fallback
        time.sleep(.15)
    raise AssertionError('drawer did not close; msaa=%r' % msaa_names_once(hwnd))

def switch_method_accessible(hwnd, method_name):
    # Radio re-select is idempotent in ui_on_click (main.c only switches when nt != transport).
    ensure_drawers_closed(hwnd)
    for _ in range(40):
        need_drawer_close = False
        acc = _Accessible(hwnd)
        try:
            names = scan_names(acc)
            if '设置' not in names:
                need_drawer_close = True
            elif method_name in names:
                cid = names.index(method_name) + 1
                st = acc.try_state(cid)
                if st is not None and (st & 0x10) and acc.try_name(cid) == method_name:
                    return
                if acc.try_name(cid) == method_name:
                    acc.try_action(cid)
        finally:
            acc.release()
        if need_drawer_close:
            ensure_drawers_closed(hwnd)
        time.sleep(.12)
    raise AssertionError('method %r not selected; msaa=%r' % (method_name, msaa_names_once(hwnd)))

exe = Path(sys.argv[1]).resolve()
# The CLI uses the same gain mapping as the slider and its snap points.
for args, upper in [(['--gain-table'], '6.0'), (['--gain-table', '--gain-ext'], '14.0')]:
    result = subprocess.run([str(exe), *args], cwd=exe.parent, capture_output=True, timeout=15)
    output = result.stdout.decode('utf-8', errors='replace')
    assert result.returncode == 0 and 'monotonic=YES' in output and f'db(pos=1000)={upper}' in output, output
print('PASS normal/extended gain mapping, endpoints and monotonicity')
prefs_path = Path('probe-results/prefs-ui.txt').resolve()
prefs_path.parent.mkdir(parents=True, exist_ok=True)
if prefs_path.exists():
    prefs_path.unlink()
env = dict(os.environ, MICLINK_SHOW_MONITOR='1', MICLINK_PREFS_PATH=str(prefs_path))
p = subprocess.Popen([str(exe)], cwd=exe.parent, env=env)
try:
    panel = None
    for _ in range(100):
        panel = u.FindWindowW('MicLinkMonitorTest', None)
        # CreateWindow may expose a handle before ShowWindow; wait for the tested state.
        if panel and u.IsWindowVisible(panel):
            break
        if p.poll() is not None:
            raise RuntimeError('GUI exited before monitor panel appeared')
        time.sleep(.1)
    assert panel and u.IsWindowVisible(panel), 'monitor panel missing'
    time.sleep(.8)
    capture_window(panel, 'gui-monitor.png')
    assert u.SendMessageW(u.GetDlgItem(panel, 702), 0x146, 0, 0) >= 1, 'default device option'
    assert u.SendMessageW(u.GetDlgItem(panel, 706), 0x146, 0, 0) == 40, 'delay options'
    volume = u.GetDlgItem(panel, 709)
    assert u.SendMessageW(volume, 0x401, 0, 0) == 0 and u.SendMessageW(volume, 0x402, 0, 0) == 100, \
        'monitor volume range is 0..100'
    vol_label = u.GetDlgItem(panel, 710)
    label_buf = c.create_unicode_buffer(64)
    u.GetWindowTextW(vol_label, label_buf, len(label_buf))
    assert label_buf.value == '70%', ('default monitor volume', label_buf.value)
    off_radio, ring_radio, aec_radio = (u.GetDlgItem(panel, cid) for cid in (703, 704, 705))
    reset = u.GetDlgItem(panel, 707)
    delay = u.GetDlgItem(panel, 706)
    assert u.SendMessageW(off_radio, 0xF0, 0, 0) == 1, '原声 selected by default'
    assert not u.IsWindowEnabled(delay), 'delay is only editable with AEC selected'
    assert not u.IsWindowEnabled(reset), 'reset is disabled without an available processing module'
    # Opening clears the clipped region so the dropped list is fully usable.
    dev = u.GetDlgItem(panel, 702)
    u.SendMessageW(dev, 0x14F, 1, 0)  # CB_SHOWDROPDOWN TRUE
    time.sleep(.2)
    assert u.SendMessageW(dev, 0x157, 0, 0) == 1, 'device dropdown did not open'
    u.SendMessageW(dev, 0x14F, 0, 0)
    time.sleep(.2)
    assert u.SendMessageW(dev, 0x157, 0, 0) == 0, 'device dropdown did not close'
    # Volume trackbar shares the monitor worker state and updates the label.
    u.SendMessageW(volume, 0x405, 1, 35)  # TBM_SETPOS
    u.SendMessageW(panel, 0x114, 0, volume)  # WM_HSCROLL from the trackbar
    time.sleep(.1)
    u.GetWindowTextW(vol_label, label_buf, len(label_buf))
    assert label_buf.value == '35%', ('monitor volume label', label_buf.value)
    # A processing option that is unavailable stays disabled; an available one
    # becomes effective and only AEC enables its delay control.
    ring_ok = bool(u.IsWindowEnabled(ring_radio))
    aec_ok = bool(u.IsWindowEnabled(aec_radio))
    if ring_ok:
        u.SendMessageW(ring_radio, 0xF5, 0, 0); time.sleep(.25)
        assert u.SendMessageW(ring_radio, 0xF0, 0, 0) == 1 \
            and u.SendMessageW(off_radio, 0xF0, 0, 0) == 0, 'Ring Out selection failed'
        assert u.IsWindowEnabled(reset), 'reset must work for an available module'
        assert not u.IsWindowEnabled(delay), 'delay only belongs to AEC'
    if aec_ok:
        u.SendMessageW(aec_radio, 0xF5, 0, 0); time.sleep(.25)
        assert u.SendMessageW(aec_radio, 0xF0, 0, 0) == 1, 'AEC selection failed'
        assert u.IsWindowEnabled(delay), 'delay must be editable while AEC is selected'
    # Closed comboboxes are clipped to their visible row: with an available module
    # selected (reset enabled) the reset button must be the window under its centre.
    if ring_ok or aec_ok:
        u.SetForegroundWindow(panel)
        r = w.RECT()
        assert u.GetWindowRect(reset, c.byref(r))
        point = w.POINT((r.left + r.right) // 2, (r.top + r.bottom) // 2)
        assert u.WindowFromPoint(point) == reset, 'reset button obscured by another control'
    # A reset click must hit its own control and never change the delay.
    u.SendMessageW(delay, 0x14E, 16, 0)  # CB_SETCURSEL: 170 ms
    u.SendMessageW(panel, 0x111, 706 | (1 << 16), delay)  # CBN_SELCHANGE
    before = u.SendMessageW(delay, 0x147, 0, 0)  # CB_GETCURSEL
    assert before == 16, 'delay selection failed'
    if ring_ok or aec_ok:
        for _ in range(3):
            u.SendMessageW(reset, 0xF5, 0, 0)
            assert u.SendMessageW(delay, 0x147, 0, 0) == before, 'reset changed delay'
    # Enable, reset and refresh controls stay callable and never crash the GUI.
    for cid in [701, 701, 707, 708]:
        u.SendMessageW(u.GetDlgItem(panel, cid), 0xF5, 0, 0)  # BM_CLICK
        time.sleep(.05)
    time.sleep(.5)
    assert p.poll() is None, 'GUI crashed after control changes'
    u.SendMessageW(panel, 0x10, 0, 0)
    assert not u.IsWindowVisible(panel), 'close must hide panel'
    main = u.FindWindowW('WomicLinkWnd', None)
    assert main, 'main window missing'
    main_dev = u.GetDlgItem(main, 110)
    assert main_dev and u.SendMessageW(main_dev, 0x146, 0, 0) >= 1, \
        'main-column monitor device selector missing'
    # Switch theme while an edit has content and a selection. The window geometry
    # below uses the CI runner's normal 96-DPI desktop.
    field = u.GetDlgItem(main, 100)
    assert field and u.SetWindowTextW(field, '192.168.7.42')
    u.SendMessageW(field, 0x00B1, 3, 7)  # EM_SETSEL
    client = w.RECT()
    assert u.GetClientRect(main, c.byref(client))
    for x in (client.right - 258, client.right - 194):
        position = (24 << 16) | x
        u.SendMessageW(main, 0x201, 1, position)  # WM_LBUTTONDOWN
        u.SendMessageW(main, 0x202, 0, position)  # WM_LBUTTONUP
    value = c.create_unicode_buffer(64)
    u.GetWindowTextW(field, value, len(value))
    assert value.value == '192.168.7.42', 'theme switch changed input text'
    assert u.SendMessageW(field, 0x00B0, 0, 0) == (7 << 16 | 3), 'theme switch changed selection'
    # Compare actual rendered pixels. HDC values cannot be sent between the
    # Python test process and the client process for a color query.
    for label, x in [('light', client.right - 258), ('dark', client.right - 194)]:
        position = (24 << 16) | x
        u.SendMessageW(main, 0x201, 1, position)
        u.SendMessageW(main, 0x202, 0, position)
        main_rect, field_rect = w.RECT(), w.RECT()
        assert u.GetWindowRect(main, c.byref(main_rect))
        assert u.GetWindowRect(field, c.byref(field_rect))
        backgrounds = []
        for readonly in [False, True]:
            u.SendMessageW(field, 0x00CF, int(readonly), 0)  # EM_SETREADONLY
            time.sleep(.2)
            width, height, pixels = capture_window(main, f'gui-{"readonly" if readonly else "editable"}-{label}.png')
            px = field_rect.left - main_rect.left + 2
            py = field_rect.top - main_rect.top + 2
            assert 0 <= px < width and 0 <= py < height
            offset = (py * width + px) * 4
            backgrounds.append(tuple(pixels[offset:offset+3]))
        assert backgrounds[0] == backgrounds[1], ('read-only address lost theme', label, backgrounds)
        if label == 'dark': assert backgrounds[1] != (255,255,255), 'dark field became white'
        u.SendMessageW(field, 0x00CF, 0, 0)
    print('PASS main address read-only/editable surface matches in both themes')
    # Exercise the 04 bottom session-bar 排查 drawer with real UI events.
    # Geometry below is for the 96-DPI CI desktop at 1060x900.
    # No network connection or test-only messages are injected into the process.
    u.SetWindowPos.argtypes = [w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT]
    assert u.SetWindowPos(main, None, 0, 0, 1060, 900, 0x0016)  # NOMOVE|NOZORDER|NOACTIVATE
    def click(x, y):
        position = (y << 16) | x
        u.SendMessageW(main, 0x201, 1, position)
        u.SendMessageW(main, 0x202, 0, position)
    def click_diag():
        cr = w.RECT()
        assert u.GetClientRect(main, c.byref(cr))
        # Footer 排查 button: right padding 20 + 92 copy-diag + 14 gap + half of 56 px box.
        click(cr.right - 154, cr.bottom - 17)
    def click_copy_diag():
        cr = w.RECT()
        assert u.GetClientRect(main, c.byref(cr))
        # Footer 复制诊断 button: right padding 20 + half of its 92 px box.
        click(cr.right - 66, cr.bottom - 17)
    u.OpenClipboard.argtypes = [w.HWND]; u.OpenClipboard.restype = w.BOOL
    u.GetClipboardData.argtypes = [w.UINT]; u.GetClipboardData.restype = w.HANDLE
    kernel = c.windll.kernel32
    kernel.GlobalLock.argtypes = [w.HGLOBAL]; kernel.GlobalLock.restype = c.c_void_p
    kernel.GlobalUnlock.argtypes = [w.HGLOBAL]
    def clipboard():
        for _ in range(50):
            if u.OpenClipboard(None): break
            time.sleep(.02)
        else: raise AssertionError('clipboard unavailable')
        try:
            handle = u.GetClipboardData(13)
            assert handle, 'Unicode clipboard missing'
            pointer = kernel.GlobalLock(handle)
            assert pointer
            try: return c.wstring_at(pointer)
            finally: kernel.GlobalUnlock(handle)
        finally: u.CloseClipboard()
    # Switching between Wi-Fi and 无线直连 is a real UI action that records one
    # event; alternating keeps every click effective.
    for _ in range(30):
        click(147, 216)  # 无线直连
        click(74, 216)   # Wi-Fi
    time.sleep(.2)
    # 复制诊断 is always available from the footer, even before opening 排查.
    click_copy_diag()
    time.sleep(.2)
    diag_text = clipboard()
    assert 'MicLink Open · 诊断摘要' in diag_text, diag_text[:200]
    assert '版本：MicLink 1.0.0' in diag_text, diag_text[:300]
    assert '连接方式：Wi-Fi' in diag_text, diag_text[:300]
    assert '最近事件（最新在前' in diag_text, diag_text[:400]
    assert '已切换连接方式' in diag_text, diag_text[:400]
    capture_window(main, 'gui-diag-copied.png')
    click_diag()  # 排查 (footer session bar)
    time.sleep(.2)
    first = capture_window(main, 'gui-logs-live.png')
    main_rect = w.RECT(); assert u.GetWindowRect(main, c.byref(main_rect))
    wheel_point = ((main_rect.top + 544) << 16) | ((main_rect.left + 700) & 0xffff)
    u.SendMessageW(main, 0x020A, ((-120 & 0xffff) << 16), wheel_point)
    time.sleep(.2)
    scrolled = capture_window(main, 'gui-logs-scrolled.png')
    def region(bitmap, left, top, right, bottom):
        width, _, pixels = bitmap
        return b''.join(pixels[(y * width + left) * 4:(y * width + right) * 4] for y in range(top, bottom))
    assert region(first, 420, 250, 1020, 840) != region(scrolled, 420, 250, 1020, 840), 'log wheel did not reveal older rows'
    assert region(first, 404, 158, 1044, 240) == region(scrolled, 404, 158, 1044, 240), 'log wheel moved drawer header'
    # Clipboard must follow the paused snapshot, even after the live ring wraps.
    click(544, 218)  # 暂停更新
    click(646, 218)  # 复制当前记录 (frozen snapshot, including rows outside viewport).
    frozen = clipboard()
    assert len(frozen.splitlines()) >= 30
    for _ in range(220):
        click(646, 218)  # each copy records a real event while the display stays paused
    click(646, 218)
    assert clipboard() == frozen, 'paused log changed when live ring wrapped'
    capture_window(main, 'gui-logs-paused.png')
    click(456, 218)  # 清空 while paused must also clear the frozen display.
    # The disabled empty copy button leaves the previous clipboard untouched.
    click(646, 218)
    assert clipboard() == frozen, 'disabled empty copy replaced clipboard'
    capture_window(main, 'gui-logs-cleared.png')
    click(1007, 178)  # Close drawer to use the method tabs again.
    click(147, 216)   # Switch to 无线直连: records one event while paused display is empty.
    click_diag()  # Reopen 排查.
    click(544, 218)   # 继续更新.
    click(646, 218)   # 复制当前记录: only post-clear events may remain.
    resumed = clipboard()
    assert len(resumed.splitlines()) == 1 and '已切换连接方式' in resumed, ('clear/resume lost events or restored old logs', resumed)
    # A busy clipboard must report failure explicitly and never claim success.
    assert u.OpenClipboard(None)
    click(646, 218)  # app cannot open the clipboard while the test holds it
    u.CloseClipboard()
    time.sleep(.1)
    click(646, 218)  # copy now succeeds and includes the recorded failure event
    after_failure = clipboard()
    assert '复制失败：剪贴板被其他程序占用' in after_failure, after_failure
    click(646, 218)
    assert '已复制当前' in clipboard(), 'successful copy did not record explicit feedback'
    # 复制诊断 works from the footer while the drawer is open and while reading is paused;
    # it always carries the live scene and live events.
    click(544, 218)  # pause again
    click_copy_diag()
    time.sleep(.2)
    paused_diag = clipboard()
    assert 'MicLink Open · 诊断摘要' in paused_diag and '复制失败：剪贴板被其他程序占用' in paused_diag, paused_diag[:400]
    click(544, 218)  # resume
    click(1007, 178)  # Close drawer; leave the UI back on Wi-Fi.
    click(74, 216)
    assert p.poll() is None
    print('PASS log independent wheel scrolling, pause across ring wrap, copy snapshot, clear and continued recording')
    # 无线直连: WPS 免口令首选；组名/口令表单默认折叠在「使用组名与口令加入（备用）」之后。
    # 切换方式走无障碍单选按钮并正向验证选中态，避免抽屉未关闭时“不可见”断言假性通过。
    switch_method_accessible(main, '无线直连')
    ssid = u.GetDlgItem(main, 103)
    passwd = u.GetDlgItem(main, 104)
    host = u.GetDlgItem(main, 100)
    assert ssid and passwd and not u.IsWindowVisible(ssid) and not u.IsWindowVisible(passwd), \
        'direct form inputs must stay hidden by default under WPS-first join'
    assert not (accessible_child_state(main, '使用组名与口令加入（备用）') & 0x200), \
        'manual fallback button must report collapsed state by default'
    for _ in range(30):
        direct_names = msaa_names_once(main)
        if 'WPS 配对（免口令）' in direct_names and '使用组名与口令加入（备用）' in direct_names:
            break
        time.sleep(.05)
    assert 'WPS 配对（免口令）' in direct_names and '手机地址' not in direct_names, \
        ('direct WPS-first controls missing or Wi-Fi field leaked', direct_names)
    assert host and not u.IsWindowVisible(host), 'Wi-Fi address field must hide on 无线直连'
    invoke_accessible_child(main, '使用组名与口令加入（备用）')
    time.sleep(.3)
    assert u.IsWindowVisible(ssid) and u.IsWindowVisible(passwd), \
        'direct form inputs missing after expanding manual fallback'
    assert accessible_child_state(main, '收起口令加入') & 0x200, \
        'manual fallback button must report expanded state after invoking'
    assert u.SetWindowTextW(ssid, 'DIRECT-4X-bbbb')
    assert u.SetWindowTextW(passwd, 'testpass123')
    assert u.SendMessageW(passwd, 0x00D2, 0, 0) != 0, 'direct passphrase must start masked'
    invoke_accessible_child(main, '显示')  # 显示
    assert u.SendMessageW(passwd, 0x00D2, 0, 0) == 0, 'display toggle did not reveal the passphrase'
    invoke_accessible_child(main, '隐藏')  # 隐藏
    assert u.SendMessageW(passwd, 0x00D2, 0, 0) != 0, 'display toggle did not hide the passphrase again'
    value = c.create_unicode_buffer(64)
    u.GetWindowTextW(passwd, value, len(value))
    assert value.value == 'testpass123', 'passphrase toggle changed the input value'
    capture_window(main, 'gui-direct-form.png')
    # Invalid short passphrase: Enter/attempt leaves the form in place and never touches WLAN.
    assert u.SetWindowTextW(passwd, 'short')
    u.SendMessageW(main, 0x0100, 0x0D, 0)  # WM_KEYDOWN VK_RETURN
    time.sleep(.2)
    assert p.poll() is None, 'invalid direct form attempt crashed the GUI'
    capture_window(main, 'gui-direct-invalid.png')
    switch_method_accessible(main, 'Wi-Fi')  # back to Wi-Fi
    time.sleep(.2)
    assert u.IsWindowVisible(host), 'Wi-Fi address field did not return after leaving 无线直连'
    # 复制诊断 must not carry the passphrase typed into the direct-join form.
    click_copy_diag()
    time.sleep(.2)
    diag_after_direct = clipboard()
    assert 'MicLink Open · 诊断摘要' in diag_after_direct and '连接方式：Wi-Fi' in diag_after_direct, diag_after_direct[:300]
    assert 'testpass123' not in diag_after_direct, 'diagnostic copy leaked the direct passphrase'
    assert 'short' not in diag_after_direct, 'diagnostic copy leaked a previously typed passphrase'
    capture_window(main, 'gui-diag-no-secret.png')
    print('PASS direct join form visibility, masked passphrase toggle, invalid submit and return to Wi-Fi')
    # 04 Bluetooth / USB access: only the current method's fields are shown.
    # This test never pairs, connects or authorizes a real device.
    bt_edit = u.GetDlgItem(main, 105)
    assert bt_edit and not u.IsWindowVisible(bt_edit), 'manual Bluetooth field must start hidden'
    switch_method_accessible(main, '蓝牙')
    time.sleep(.4)
    assert not u.IsWindowVisible(host), 'Wi-Fi address field stayed visible on Bluetooth'
    assert not u.IsWindowVisible(bt_edit), 'manual Bluetooth field must stay under 更多连接设置'
    capture_window(main, 'gui-bt-access.png')
    switch_method_accessible(main, 'USB')
    time.sleep(.5)
    assert not u.IsWindowVisible(host), 'Wi-Fi address field stayed visible on USB'
    capture_window(main, 'gui-usb-access.png')
    time.sleep(.5)
    assert p.poll() is None, 'GUI exited after probing USB conditions'
    switch_method_accessible(main, 'Wi-Fi')  # back to Wi-Fi
    time.sleep(.2)
    assert u.IsWindowVisible(host), 'Wi-Fi address field did not return after leaving USB'
    print('PASS Bluetooth/USB access shows only current-method fields and returns to Wi-Fi')
    u.PostMessageW(main, 0x8003, 0, 0)  # WM_APP + 3
    help_window = None
    for _ in range(50):
        help_window = u.FindWindowW('MicLinkHelpClass', None)
        if help_window:
            break
        time.sleep(.1)
    assert help_window, 'help window missing'
    time.sleep(.5)
    capture_window(help_window, 'gui-help.png')
    assert u.GetWindowLongW(help_window, -16) & 0x00C00000 == 0, 'native title bar still enabled'
    u.SendMessageW(help_window, 0x10, 0, 0)
    print('PASS monitor switch, volume, device, module, delay/reset, clipping and frameless help')
finally:
    main = u.FindWindowW('WomicLinkWnd', None)
    if main:
        u.PostMessageW(main, 0x10, 0, 0)
    try:
        p.wait(timeout=5)
    except subprocess.TimeoutExpired:
        p.terminate()
        p.wait(timeout=5)
