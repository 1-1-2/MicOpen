"""Windows 04 键盘、焦点与读屏（MSAA）验收测试。

启动真实的 womic.exe（无网络连接、无麦克风、无驱动安装），通过公开的
MSAA IAccessible 边界与真实窗口消息验证：
  - Tab 能到达全部可操作控件，禁用控件被跳过，焦点不丢；
  - 焦点状态、名称、角色、值、开关/单选状态、只读/受保护状态可被读屏读取；
  - 滑杆方向键 / PageUp / PageDown，开关 Space，单选 Space，Esc 关闭抽屉并
    把焦点还给触发它的入口；
  - 口令在隐藏时不通过无障碍值泄露，明文显示后才可读；
  - 状态与接力句有可读名称，且不会把「已连接」当成「已经收到声音」。

运行（需桌面会话，DPI-aware）：
    python test_accessibility.py ..\\build\\womic.exe
脚本会自己把进程设为 DPI-aware，并使用探针目录里的隔离偏好文件，不读写用户偏好。
"""
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import struct
import subprocess
import sys
import time
import zlib

u = c.windll.user32
g = c.windll.gdi32
oleacc = c.windll.oleacc
oleaut = c.windll.oleaut32

# 在 125% 桌面上按 96-DPI 逻辑像素测量；显式声明后 GetWindowRect 才是真实像素。
try:
    c.windll.shcore.SetProcessDpiAwareness(2)
except Exception:
    u.SetProcessDPIAware()
# AccessibleObjectFromWindow 需要先初始化 COM（STA），否则自定义 WM_GETOBJECT
# 提供者无法被反序列化，oleacc 会退回标准窗口对象。
c.windll.ole32.CoInitializeEx(None, 2)

u.FindWindowW.argtypes = [w.LPCWSTR, w.LPCWSTR]
u.FindWindowW.restype = w.HWND
u.GetDlgItem.argtypes = [w.HWND, c.c_int]
u.GetDlgItem.restype = w.HWND
u.SendMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
u.SendMessageW.restype = c.c_ssize_t
u.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
u.PostMessageW.restype = w.BOOL
u.SetWindowTextW.argtypes = [w.HWND, w.LPCWSTR]
u.SetWindowTextW.restype = w.BOOL
u.GetWindowTextW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
u.GetWindowTextW.restype = c.c_int
u.IsWindowVisible.argtypes = [w.HWND]
u.IsWindowVisible.restype = w.BOOL
u.GetWindowRect.argtypes = [w.HWND, c.POINTER(w.RECT)]
u.GetWindowRect.restype = w.BOOL
u.GetClientRect.argtypes = [w.HWND, c.POINTER(w.RECT)]
u.GetClientRect.restype = w.BOOL
u.SetWindowPos.argtypes = [w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT]
u.SetWindowPos.restype = w.BOOL
u.SetForegroundWindow.argtypes = [w.HWND]
u.SetForegroundWindow.restype = w.BOOL
u.SetFocus.argtypes = [w.HWND]
u.SetFocus.restype = w.HWND
u.AttachThreadInput.argtypes = [w.DWORD, w.DWORD, w.BOOL]
u.AttachThreadInput.restype = w.BOOL
u.GetDC.argtypes = [w.HWND]
u.GetDC.restype = w.HDC
u.ReleaseDC.argtypes = [w.HWND, w.HDC]
u.PrintWindow.argtypes = [w.HWND, w.HDC, w.UINT]
u.PrintWindow.restype = w.BOOL
g.CreateCompatibleDC.argtypes = [w.HDC]
g.CreateCompatibleDC.restype = w.HDC
g.CreateCompatibleBitmap.argtypes = [w.HDC, c.c_int, c.c_int]
g.CreateCompatibleBitmap.restype = w.HBITMAP
g.SelectObject.argtypes = [w.HDC, w.HGDIOBJ]
g.SelectObject.restype = w.HGDIOBJ
g.DeleteObject.argtypes = [w.HGDIOBJ]
g.DeleteDC.argtypes = [w.HDC]


class BitmapInfoHeader(c.Structure):
    _fields_ = [('size', w.DWORD), ('width', w.LONG), ('height', w.LONG),
                ('planes', w.WORD), ('bits', w.WORD), ('compression', w.DWORD),
                ('image_size', w.DWORD), ('xppm', w.LONG), ('yppm', w.LONG),
                ('used', w.DWORD), ('important', w.DWORD)]


class BitmapInfo(c.Structure):
    _fields_ = [('header', BitmapInfoHeader), ('colors', w.DWORD * 3)]


g.GetDIBits.argtypes = [w.HDC, w.HBITMAP, w.UINT, w.UINT, c.c_void_p,
                        c.POINTER(BitmapInfo), w.UINT]
g.GetDIBits.restype = c.c_int


def capture_window(hwnd, name):
    """Same no-CDN PNG capture as test_ui.py; returns (w, h, RGBA bytes)."""
    rect = w.RECT()
    assert u.GetWindowRect(hwnd, c.byref(rect)), 'GetWindowRect failed'
    width, height = rect.right - rect.left, rect.bottom - rect.top
    screen = u.GetDC(None)
    dc = g.CreateCompatibleDC(screen)
    bmp = g.CreateCompatibleBitmap(screen, width, height)
    old = g.SelectObject(dc, bmp)
    try:
        assert u.PrintWindow(hwnd, dc, 2), 'PrintWindow failed: ' + name
        g.SelectObject(dc, old)
        info = BitmapInfo()
        info.header.size = c.sizeof(BitmapInfoHeader)
        info.header.width, info.header.height = width, -height
        info.header.planes, info.header.bits = 1, 32
        pixels = (c.c_ubyte * (width * height * 4))()
        assert g.GetDIBits(dc, bmp, 0, height, pixels, c.byref(info), 0) == height
        bgra = bytes(pixels)
        rgba = bytearray(len(bgra))
        rgba[0::4], rgba[1::4], rgba[2::4] = bgra[2::4], bgra[1::4], bgra[0::4]
        rgba[3::4] = b'\xff' * (width * height)
        stride = width * 4
        scan = b''.join(b'\x00' + rgba[y * stride:(y + 1) * stride] for y in range(height))

        def chunk(kind, data):
            return (struct.pack('>I', len(data)) + kind + data
                    + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff))

        png = (b'\x89PNG\r\n\x1a\n'
               + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0))
               + chunk(b'IDAT', zlib.compress(scan, 6)) + chunk(b'IEND', b''))
        out = Path('probe-results/screenshots')
        out.mkdir(parents=True, exist_ok=True)
        (out / name).write_bytes(png)
        return width, height, bytes(rgba)
    finally:
        g.DeleteObject(bmp)
        g.DeleteDC(dc)
        u.ReleaseDC(None, screen)


# ---------------------------------------------------------------- MSAA 客户端
class GUID(c.Structure):
    _fields_ = [('Data1', w.DWORD), ('Data2', w.WORD), ('Data3', w.WORD),
                ('Data4', c.c_ubyte * 8)]


IID_IAccessible = GUID(0x618736e0, 0x3c3d, 0x11cf,
                       (c.c_ubyte * 8)(0x81, 0x0c, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71))
CHILDID_SELF = 0
OBJID_CLIENT = 0xFFFFFFFC
SELFLAG_TAKEFOCUS = 1
VT_I4 = 3
VT_EMPTY = 0

ROLE_SYSTEM_ALERT = 0x8
ROLE_SYSTEM_LINK = 0x1e
ROLE_SYSTEM_STATICTEXT = 0x29
ROLE_SYSTEM_TEXT = 0x2a
ROLE_SYSTEM_PUSHBUTTON = 0x2b
ROLE_SYSTEM_CHECKBUTTON = 0x2c
ROLE_SYSTEM_RADIOBUTTON = 0x2d
ROLE_SYSTEM_COMBOBOX = 0x2e
ROLE_SYSTEM_SLIDER = 0x33

STATE_SYSTEM_UNAVAILABLE = 0x1
STATE_SYSTEM_FOCUSED = 0x4
STATE_SYSTEM_CHECKED = 0x10
STATE_SYSTEM_READONLY = 0x40
STATE_SYSTEM_EXPANDED = 0x200
STATE_SYSTEM_COLLAPSED = 0x400
STATE_SYSTEM_FOCUSABLE = 0x100000
STATE_SYSTEM_PROTECTED = 0x20000000


class VARIANT(c.Structure):
    _fields_ = [('vt', w.WORD), ('wReserved1', w.WORD), ('wReserved2', w.WORD),
                ('wReserved3', w.WORD), ('data', c.c_byte * 16)]


def var_i4(value):
    v = VARIANT()
    v.vt = VT_I4
    c.c_long.from_buffer(v, 8).value = value
    return v


def variant_i4(v):
    assert v.vt == VT_I4, 'expected VT_I4, got vt=%d' % v.vt
    return c.c_long.from_buffer(v, 8).value


oleacc.AccessibleObjectFromWindow.argtypes = [w.HWND, w.DWORD, c.c_void_p,
                                             c.POINTER(c.c_void_p)]
oleacc.AccessibleObjectFromWindow.restype = c.c_long
oleaut.SysFreeString.argtypes = [c.c_void_p]
oleaut.SysFreeString.restype = None


class Accessible:
    def __init__(self, hwnd):
        self.hwnd = hwnd
        p = c.c_void_p()
        hr = oleacc.AccessibleObjectFromWindow(
            hwnd, w.DWORD(OBJID_CLIENT), c.cast(c.byref(IID_IAccessible), c.c_void_p),
            c.byref(p))
        if hr != 0 or not p.value:
            raise AssertionError('AccessibleObjectFromWindow failed hr=0x%08X' % (hr & 0xffffffff))
        self.ptr = p.value
        vtable = c.cast(self.ptr, c.POINTER(c.POINTER(c.c_void_p))).contents
        self.vt = vtable

    def fn(self, index, restype, *argtypes):
        proto = c.WINFUNCTYPE(restype, c.c_void_p, *argtypes)
        return proto(c.cast(self.vt, c.POINTER(c.c_void_p))[index])

    def count(self):
        n = c.c_long()
        hr = self.fn(8, c.c_long, c.POINTER(c.c_long))(self.ptr, c.byref(n))
        assert hr == 0, 'get_accChildCount hr=0x%08X' % (hr & 0xffffffff)
        return n.value

    def _bstr(self, index, child_id):
        out = c.c_void_p()
        v = var_i4(child_id)
        hr = self.fn(index, c.c_long, VARIANT, c.POINTER(c.c_void_p))(
            self.ptr, v, c.byref(out))
        if hr != 0 or not out.value:
            return None
        try:
            return c.wstring_at(out.value)
        finally:
            oleaut.SysFreeString(out)

    def name(self, child_id):
        return self._bstr(10, child_id)

    def value(self, child_id):
        return self._bstr(11, child_id)

    def description(self, child_id):
        return self._bstr(12, child_id)

    def default_action(self, child_id):
        return self._bstr(20, child_id)

    def _lval(self, index, child_id):
        v = VARIANT()
        hr = self.fn(index, c.c_long, VARIANT, c.POINTER(VARIANT))(
            self.ptr, var_i4(child_id), c.byref(v))
        assert hr == 0, 'IAccessible call %d hr=0x%08X' % (index, hr & 0xffffffff)
        return variant_i4(v)

    def role(self, child_id):
        return self._lval(13, child_id)

    def state(self, child_id):
        return self._lval(14, child_id)

    def focus(self):
        v = VARIANT()
        hr = self.fn(18, c.c_long, c.POINTER(VARIANT))(self.ptr, c.byref(v))
        if hr != 0 or v.vt != VT_I4:
            return 0
        return variant_i4(v)

    def location(self, child_id):
        left, top, width, height = c.c_long(), c.c_long(), c.c_long(), c.c_long()
        hr = self.fn(22, c.c_long, c.POINTER(c.c_long), c.POINTER(c.c_long),
                     c.POINTER(c.c_long), c.POINTER(c.c_long), VARIANT)(
            self.ptr, c.byref(left), c.byref(top), c.byref(width), c.byref(height),
            var_i4(child_id))
        if hr != 0:
            return None
        return left.value, top.value, width.value, height.value

    def select_focus(self, child_id):
        hr = self.fn(21, c.c_long, c.c_long, VARIANT)(
            self.ptr, SELFLAG_TAKEFOCUS, var_i4(child_id))
        assert hr == 0, 'accSelect hr=0x%08X' % (hr & 0xffffffff)

    def do_default_action(self, child_id):
        hr = self.fn(25, c.c_long, VARIANT)(self.ptr, var_i4(child_id))
        assert hr == 0, 'accDoDefaultAction hr=0x%08X' % (hr & 0xffffffff)

    def release(self):
        self.fn(2, w.ULONG)(self.ptr)


def snapshot(acc):
    items = []
    for cid in range(1, acc.count() + 1):
        items.append({
            'id': cid,
            'name': acc.name(cid) or '',
            'value': acc.value(cid) or '',
            'desc': acc.description(cid) or '',
            'action': acc.default_action(cid) or '',
            'role': acc.role(cid),
            'state': acc.state(cid),
            'rect': acc.location(cid),
        })
    return items


def find(items, name, role=None):
    hits = [it for it in items if it['name'] == name
            and (role is None or it['role'] == role)]
    assert len(hits) == 1, 'expected exactly one accessible child named %r, got %r' % (
        name, [(h['name'], hex(h['role'])) for h in items])
    return hits[0]


def focused_name(acc):
    cid = acc.focus()
    if not cid:
        return None
    return acc.name(cid)


def key(hwnd, vk, wait=.12):
    u.SendMessageW(hwnd, 0x0100, vk, 0)  # WM_KEYDOWN
    time.sleep(wait)


def click(hwnd, x, y):
    pos = (y << 16) | (x & 0xffff)
    u.SendMessageW(hwnd, 0x0201, 1, pos)  # WM_LBUTTONDOWN
    u.SendMessageW(hwnd, 0x0202, 0, pos)  # WM_LBUTTONUP


def main():
    exe = Path(sys.argv[1]).resolve()
    out_dir = Path('probe-results').resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    prefs = out_dir / 'prefs-accessibility.txt'
    if prefs.exists():
        prefs.unlink()
    env = dict(os.environ, MICLINK_DPI='96', MICLINK_PREFS_PATH=str(prefs))
    p = subprocess.Popen([str(exe)], cwd=str(exe.parent), env=env)
    acc = None
    try:
        hwnd = None
        for _ in range(150):
            hwnd = u.FindWindowW('WomicLinkWnd', None)
            if hwnd and u.IsWindowVisible(hwnd):
                break
            if p.poll() is not None:
                raise RuntimeError('app exited before main window appeared')
            time.sleep(.1)
        assert hwnd and u.IsWindowVisible(hwnd), 'main window missing'
        time.sleep(1.0)
        u.SetWindowPos(hwnd, None, 0, 0, 1060, 900, 0x0016)  # NOACTIVATE, fixed logical size
        time.sleep(.4)
        u.SetForegroundWindow(hwnd)
        time.sleep(.2)

        acc = Accessible(hwnd)
        items = snapshot(acc)
        assert acc.count() >= 25, 'expected a rich accessibility tree, got %d' % acc.count()
        names = {it['name'] for it in items}
        # 驱动按钮与卸载/重检链接随驱动状态变化（ui_model.c g_driver_copy），按当前实际状态断言。
        present_driver_actions = [x for x in ['安装驱动', '打开声音设置', '重新检查', '重新安装驱动']
                                  if x in names]
        assert len(present_driver_actions) == 1, (present_driver_actions, sorted(names))
        driver_action = present_driver_actions[0]
        for expected in ['设置', '外观 · 日间', 'Wi-Fi', '无线直连', '蓝牙', 'USB',
                         '手机地址', '更多连接设置', '连接手机', '本地增益', '扩展增益',
                         '本地静音', '命令行说明书',
                         '本机监听', '监听音量', '输出设备', '打开监听实验室',
                         '排查', '复制诊断', driver_action]:
            assert expected in names, 'missing accessible control %r (have %r)' % (
                expected, sorted(names))
        print('PASS MSAA exposes names for the main controls')

        # 角色、状态、值
        host = find(items, '手机地址', ROLE_SYSTEM_TEXT)
        assert host['value'] == '192.168.1.100', host
        assert not (host['state'] & STATE_SYSTEM_READONLY), host
        assert host['state'] & STATE_SYSTEM_FOCUSABLE, host
        for method in ['Wi-Fi', '无线直连', '蓝牙', 'USB']:
            it = find(items, method, ROLE_SYSTEM_RADIOBUTTON)
            assert it['state'] & STATE_SYSTEM_FOCUSABLE, it
            assert bool(it['state'] & STATE_SYSTEM_CHECKED) == (method == 'Wi-Fi'), it
        gain = find(items, '本地增益', ROLE_SYSTEM_SLIDER)
        assert gain['value'] == '100% · 0.0 dB', gain
        ext = find(items, '扩展增益', ROLE_SYSTEM_CHECKBUTTON)
        assert not (ext['state'] & STATE_SYSTEM_CHECKED), ext
        mute = find(items, '本地静音', ROLE_SYSTEM_CHECKBUTTON)
        assert mute['state'] & STATE_SYSTEM_UNAVAILABLE, mute
        mon = find(items, '本机监听', ROLE_SYSTEM_CHECKBUTTON)
        assert not (mon['state'] & STATE_SYSTEM_CHECKED), mon
        vol = find(items, '监听音量', ROLE_SYSTEM_SLIDER)
        assert vol['value'] == '70%', vol
        dev = find(items, '输出设备', ROLE_SYSTEM_COMBOBOX)
        assert dev['value'], dev
        relay = [it for it in items if it['role'] == ROLE_SYSTEM_STATICTEXT
                 and it['name'].startswith('当前状态')]
        assert len(relay) == 1, [it['name'] for it in items if it['role'] == ROLE_SYSTEM_STATICTEXT]
        assert '手机先开始，电脑再连接' in relay[0]['name'], relay[0]['name']
        assert '等手机先开始' in relay[0]['name'], relay[0]['name']
        assert '开始采集' in relay[0]['name'], relay[0]['name']
        print('PASS MSAA roles, values and states match the visible 04 controls')

        # 口令字段的隐藏/显示状态
        key(hwnd, 0x09)  # Tab starts keyboard focus navigation
        f1 = focused_name(acc)
        assert f1 == '设置', ('first Tab focus', f1)
        baseline = capture_window(hwnd, 'a11y-baseline.png')
        key(hwnd, 0x09)
        f2 = focused_name(acc)
        assert f2 == '外观 · 日间', ('second Tab focus', f2)
        after = capture_window(hwnd, 'a11y-focus-theme.png')
        # 焦点框必须真的画出来（主题按钮周围有像素变化）。
        theme = find(snapshot(acc), '外观 · 日间', ROLE_SYSTEM_PUSHBUTTON)
        left, top, width, height = theme['rect']
        mx = u.GetWindowRect
        wr = w.RECT()
        mx(hwnd, c.byref(wr))
        x0, y0 = left - wr.left - 4, top - wr.top - 4
        changed = 0
        for yy in range(max(0, y0), min(baseline[1], y0 + height + 8)):
            for xx in range(max(0, x0), min(baseline[0], x0 + width + 8)):
                off = (yy * baseline[0] + xx) * 4
                if baseline[2][off:off + 3] != after[2][off:off + 3]:
                    changed += 1
        assert changed >= 20, ('focus ring not visibly painted', changed)
        print('PASS Tab moves focus with visible focus ring (changed pixels=%d)' % changed)

        # Tab 循环：所有可用控件都能到达，禁用控件被跳过，最后回到第一个。
        visited = [f1, f2]
        for _ in range(60):
            key(hwnd, 0x09, .05)
            cur = focused_name(acc)
            assert cur, 'Tab lost focus at step %d' % len(visited)
            if cur == visited[0] and len(visited) > 5:
                break
            visited.append(cur)
        else:
            raise AssertionError('Tab cycle did not wrap: %r' % visited)
        tab_expected = ['设置', '外观 · 日间', '最小化', '最大化', '关闭',
                        'Wi-Fi', '无线直连', '蓝牙', 'USB', '手机地址', '更多连接设置',
                        '连接手机', '本地增益', '扩展增益', driver_action, '命令行说明书',
                        '本机监听', '监听音量', '输出设备',
                        '打开监听实验室', '排查', '复制诊断']
        if '重新检查' in names and driver_action != '重新检查':
            tab_expected.append('重新检查')
        if '卸载驱动' in names:
            tab_expected.append('卸载驱动')
        for expected in tab_expected:
            assert expected in visited, ('not reachable by Tab', expected, visited)
        assert '本地静音' not in visited, 'disabled mute must not be a Tab stop'
        print('PASS Tab reaches every enabled control and skips disabled ones (%d stops)' % len(visited))

        # 滑杆：方向键、PageUp/PageDown。
        def focus_named(name):
            s = snapshot(acc)
            it = [x for x in s if x['name'] == name][0]
            acc.select_focus(it['id'])
            time.sleep(.1)
            assert focused_name(acc) == name, ('accSelect focus', name, focused_name(acc))

        def type_into(field_name, cid, text):
            focus_named(field_name)
            edit = u.GetDlgItem(hwnd, cid)
            # 跨线程输入队列附加后 SetFocus 才能真正把系统焦点放到 EDIT 上，
            # 随后派发的 WM_CHAR 才是真实键盘输入（不是直接改模型）。
            kernel = c.windll.kernel32
            pid = w.DWORD()
            app_tid = u.GetWindowThreadProcessId(hwnd, c.byref(pid))
            our_tid = kernel.GetCurrentThreadId()
            u.AttachThreadInput.argtypes = [w.DWORD, w.DWORD, w.BOOL]
            u.AttachThreadInput(our_tid, app_tid, True)
            u.SetFocus(edit)
            u.AttachThreadInput(our_tid, app_tid, False)
            time.sleep(.05)
            u.SendMessageW(edit, 0x00B1, 0, -1)   # EM_SETSEL all
            u.SendMessageW(edit, 0x0303, 0, 0)    # WM_CLEAR
            time.sleep(.05)
            for ch in text:
                u.SendMessageW(edit, 0x0102, ord(ch), 1)  # WM_CHAR
            time.sleep(.35)

        # 原生 EDIT 中的 Tab 必须由消息循环交回同一焦点模型（编辑框默认吞掉 Tab）。
        focus_named('手机地址')
        u.PostMessageW(u.GetDlgItem(hwnd, 100), 0x0100, 0x09, 0)
        time.sleep(.25)
        assert focused_name(acc) == '更多连接设置', \
            ('Tab from native edit did not advance', focused_name(acc))
        print('PASS Tab from native EDIT advances to 更多连接设置 via message loop')

        focus_named('本地增益')
        v0 = acc.value(acc.focus())
        assert v0 == '100% · 0.0 dB', v0
        key(hwnd, 0x27)  # VK_RIGHT
        v1 = acc.value(acc.focus())
        assert v1 != v0 and '+' in v1, ('gain right', v0, v1)
        assert '120%' in v1 and '1.6 dB' in v1, ('gain right value', v1)
        key(hwnd, 0x25)  # VK_LEFT
        assert acc.value(acc.focus()) == v0, ('gain left back', acc.value(acc.focus()))
        key(hwnd, 0x21)  # VK_PRIOR (PageUp)
        v2 = acc.value(acc.focus())
        assert '200%' in v2 and '6.0 dB' in v2, ('gain PageUp', v2)
        key(hwnd, 0x22)  # VK_NEXT (PageDown)
        assert acc.value(acc.focus()) != v2, 'gain PageDown did not move'
        key(hwnd, 0x24)  # VK_HOME -> minimum
        assert '-60.0 dB' in acc.value(acc.focus()), ('gain Home', acc.value(acc.focus()))
        key(hwnd, 0x23)  # VK_END -> maximum
        assert '200%' in acc.value(acc.focus()) and '6.0 dB' in acc.value(acc.focus()), \
            ('gain End', acc.value(acc.focus()))
        focus_named('监听音量')
        assert acc.value(acc.focus()) == '70%'
        key(hwnd, 0x27); assert acc.value(acc.focus()) == '75%', acc.value(acc.focus())
        key(hwnd, 0x25); assert acc.value(acc.focus()) == '70%'
        key(hwnd, 0x22); assert acc.value(acc.focus()) == '60%'
        key(hwnd, 0x21); assert acc.value(acc.focus()) == '70%'
        key(hwnd, 0x24); assert acc.value(acc.focus()) == '0%'
        key(hwnd, 0x23); assert acc.value(acc.focus()) == '100%'
        key(hwnd, 0x24)  # restore 0? set back to 70 via PageUp x7 not needed; use mouse-free Left/Right? 0->100 no.
        print('PASS sliders respond to arrow / PageUp / PageDown / Home / End and report value changes')

        # 开关 Space 切换 + 状态
        focus_named('扩展增益')
        key(hwnd, 0x20)
        it = find(snapshot(acc), '扩展增益', ROLE_SYSTEM_CHECKBUTTON)
        assert it['state'] & STATE_SYSTEM_CHECKED, ('ext on', it)
        key(hwnd, 0x20)
        it = find(snapshot(acc), '扩展增益', ROLE_SYSTEM_CHECKBUTTON)
        assert not (it['state'] & STATE_SYSTEM_CHECKED), ('ext off', it)
        # 读屏默认动作（accDoDefaultAction）走同一条激活路径。
        acc.do_default_action(it['id'])
        time.sleep(.2)
        it = find(snapshot(acc), '扩展增益', ROLE_SYSTEM_CHECKBUTTON)
        assert it['state'] & STATE_SYSTEM_CHECKED, ('MSAA default action did not toggle', it)
        acc.do_default_action(it['id'])
        time.sleep(.2)
        it = find(snapshot(acc), '扩展增益', ROLE_SYSTEM_CHECKBUTTON)
        assert not (it['state'] & STATE_SYSTEM_CHECKED), ('MSAA default action off', it)

        # 方式单选 + 直连 WPS 首选折叠与口令的隐藏/显示
        focus_named('无线直连')
        key(hwnd, 0x20)
        s = snapshot(acc)
        names = [x['name'] for x in s]
        assert 'WPS 配对（免口令）' in names, names
        assert '使用组名与口令加入（备用）' in names, names
        assert '加入手机无线直连组' in names, names
        assert '手机地址' not in names, names
        assert '组名' not in names and '口令' not in names and '显示' not in names, names
        manual = find(s, '使用组名与口令加入（备用）', ROLE_SYSTEM_PUSHBUTTON)
        assert manual['state'] & STATE_SYSTEM_COLLAPSED, manual
        acc.do_default_action(manual['id'])
        time.sleep(.3)
        s = snapshot(acc)
        names = [x['name'] for x in s]
        assert '收起口令加入' in names, names
        assert '组名' in names and '口令' in names and '显示' in names, names
        ssid = find(s, '组名', ROLE_SYSTEM_TEXT)
        pwd = find(s, '口令', ROLE_SYSTEM_TEXT)
        assert pwd['state'] & STATE_SYSTEM_PROTECTED, pwd
        assert not (pwd['value'] and 'Fake' in pwd['value']), pwd
        type_into('组名', 103, 'DIRECT-TEST')
        type_into('口令', 104, 'Fake-Pass-123')
        s = snapshot(acc)
        pwd = find(s, '口令', ROLE_SYSTEM_TEXT)
        assert 'Fake-Pass-123' not in pwd['value'], ('hidden pass leaked to accessible value', pwd)
        assert pwd['desc'] and '口令' in pwd['desc'] or pwd['value'], pwd
        focus_named('显示')
        key(hwnd, 0x20)
        s = snapshot(acc)
        pwd = find(s, '口令', ROLE_SYSTEM_TEXT)
        assert not (pwd['state'] & STATE_SYSTEM_PROTECTED), ('revealed pass still protected', pwd)
        assert pwd['value'] == 'Fake-Pass-123', ('revealed pass value', pwd['value'])
        assert '隐藏' in [x['name'] for x in s], [x['name'] for x in s]
        focus_named('隐藏')
        key(hwnd, 0x20)
        s = snapshot(acc)
        pwd = find(s, '口令', ROLE_SYSTEM_TEXT)
        assert pwd['state'] & STATE_SYSTEM_PROTECTED and 'Fake-Pass-123' not in pwd['value'], pwd
        focus_named('Wi-Fi')
        key(hwnd, 0x20)
        s = snapshot(acc)
        assert '手机地址' in [x['name'] for x in s]
        print('PASS Space toggles switches/radios; direct passphrase is protected until revealed')

        # Esc 关闭设置抽屉 + 焦点回到入口；抽屉内焦点循环
        focus_named('设置')
        key(hwnd, 0x0D)
        s = snapshot(acc)
        names = [x['name'] for x in s]
        assert '会话中断后自动重连' in names and '启动时自动连接上次设备' in names, names
        assert '手机地址' not in names and '复制诊断' not in names, names
        assert focused_name(acc) == '关闭', ('settings initial focus', focused_name(acc))
        seen = []
        for _ in range(12):
            key(hwnd, 0x09, .05)
            cur = focused_name(acc)
            assert cur in names, ('settings focus escaped drawer', cur, names)
            if cur in seen:
                break
            seen.append(cur)
        assert set(seen) >= {'关闭', '会话中断后自动重连', '启动时自动连接上次设备'}, seen
        key(hwnd, 0x1B)  # Esc
        s = snapshot(acc)
        names = [x['name'] for x in s]
        assert '手机地址' in names and '会话中断后自动重连' not in names, names
        assert focused_name(acc) == '设置', ('Esc focus restore', focused_name(acc))
        print('PASS Settings drawer traps Tab, Esc closes and restores focus to 设置')

        # 排查抽屉
        focus_named('排查')
        key(hwnd, 0x0D)
        s = snapshot(acc)
        names = [x['name'] for x in s]
        for expected in ['暂停更新', '复制当前记录', '清空', '关闭']:
            assert expected in names, ('diag control missing', expected, names)
        assert '手机地址' not in names
        assert focused_name(acc) == '关闭', ('diag initial focus', focused_name(acc))
        key(hwnd, 0x09)
        assert focused_name(acc) in names, focused_name(acc)
        key(hwnd, 0x1B)
        assert '手机地址' in [x['name'] for x in snapshot(acc)]
        assert focused_name(acc) == '排查', ('diag Esc focus restore', focused_name(acc))
        print('PASS Troubleshooting drawer keyboard/focus and Esc restore')

        # 读屏可读的诚实接力状态：未连接时不能出现已收到声音。
        relay = [it for it in snapshot(acc) if it['role'] == ROLE_SYSTEM_STATICTEXT
                 and it['name'].startswith('当前状态')][0]
        assert '声音正在写入虚拟麦克风' not in relay['name'], relay['name']
        assert '还没收到声音' not in relay['name'] or '等手机先开始' in relay['name'], relay
        print('PASS relay accessible name keeps idle separate from receiving')
        print('ALL ACCESSIBILITY CHECKS PASSED')
    finally:
        if acc is not None:
            try:
                acc.release()
            except Exception:
                pass
        main = u.FindWindowW('WomicLinkWnd', None)
        if main:
            u.PostMessageW(main, 0x10, 0, 0)
        try:
            p.wait(timeout=5)
        except subprocess.TimeoutExpired:
            p.terminate()
            p.wait(timeout=5)


if __name__ == '__main__':
    main()
