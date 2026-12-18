"""Windows 04 窗口适配、DPI 与可读性（真实窗口 + MSAA 几何 + 截图）。

在 96-DPI 逻辑坐标下验证：
  - 1024×768：三栏、接入主操作、主表/本地静音、驱动状态、监听开关/音量和
    输出设备同时位于可视区内，无横向溢出；
  - 1440×900：三栏舒展，所有关键控制仍在窗口内；
  - 1024×768 夜间外观同样成立；
  - 125% DPI（MICLINK_DPI=120，物理 1280×960 = 逻辑 1024×768）尺寸与字体整体缩放；
  - 900×640 最小窗口下关键控件可通过键盘滚动到可视区。
截图写入 probe-results/screenshots/（无凭据、无本地私有路径）。
"""
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import subprocess
import sys
import time

import test_accessibility as A

u = A.u

u.ClientToScreen.argtypes = [w.HWND, c.POINTER(w.POINT)]
u.ClientToScreen.restype = w.BOOL


def launch(exe, prefs_name, size, dpi=96):
    prefs = Path('probe-results') / prefs_name
    prefs.parent.mkdir(parents=True, exist_ok=True)
    if prefs.exists():
        prefs.unlink()
    env = dict(os.environ, MICLINK_PREFS_PATH=str(prefs.resolve()))
    if dpi is not None:
        env['MICLINK_DPI'] = str(dpi)
    else:
        env.pop('MICLINK_DPI', None)
    p = subprocess.Popen([str(exe)], cwd=str(exe.parent), env=env)
    hwnd = None
    for _ in range(150):
        hwnd = u.FindWindowW('WomicLinkWnd', None)
        if hwnd and u.IsWindowVisible(hwnd):
            break
        if p.poll() is not None:
            raise RuntimeError('app exited before main window appeared')
        time.sleep(.1)
    assert hwnd and u.IsWindowVisible(hwnd), 'main window missing'
    time.sleep(.9)
    u.SetWindowPos(hwnd, None, 0, 0, size[0], size[1], 0x0016)
    time.sleep(.5)
    return p, hwnd


def close(p, hwnd):
    if hwnd:
        u.PostMessageW(hwnd, 0x10, 0, 0)
    try:
        p.wait(timeout=5)
    except subprocess.TimeoutExpired:
        p.terminate()
        p.wait(timeout=5)


def rel(hwnd, rect):
    origin = w.POINT(0, 0)
    assert u.ClientToScreen(hwnd, c.byref(origin))
    left, top, width, height = rect
    return [left - origin.x, top - origin.y, left - origin.x + width, top - origin.y + height]


def assert_inside(hwnd, item, W, H, why):
    if item['rect'] is None:
        raise AssertionError('%s: missing rect for %r' % (why, item['name']))
    x0, y0, x1, y1 = rel(hwnd, item['rect'])
    assert x0 >= 0 and y0 >= 0 and x1 <= W and y1 <= H, \
        ('%s: %r outside %dx%d: %r' % (why, item['name'], W, H, [x0, y0, x1, y1]))
    assert x1 - x0 > 0 and y1 - y0 > 0, ('empty rect', item)


KEY_CONTROLS = ['连接手机', '本地增益', '本地静音', '打开声音设置', '本机监听',
                '监听音量', '输出设备', '打开监听实验室', '排查', '复制诊断']


def main():
    exe = Path(sys.argv[1]).resolve()

    # 1024×768 日间
    p, hwnd = launch(exe, 'prefs-layout-1024.txt', (1024, 768), 96)
    acc = None
    try:
        acc = A.Accessible(hwnd)
        items = A.snapshot(acc)
        for name in KEY_CONTROLS:
            assert_inside(hwnd, A.find(items, name), 1024, 768, '1024x768 day')
        conn = rel(hwnd, A.find(items, '连接手机')['rect'])
        gain = rel(hwnd, A.find(items, '本地增益')['rect'])
        mon = rel(hwnd, A.find(items, '监听音量')['rect'])
        assert conn[2] <= gain[0] and gain[2] <= mon[0], ('column overlap', conn, gain, mon)
        A.capture_window(hwnd, 'layout-1024x768-day.png')
        print('PASS 1024x768 day: access/channel/output visible and ordered')

        # 夜间：用无障碍默认动作切换，不依赖鼠标坐标。
        hdr = w.RECT()
        u.GetWindowRect(hwnd, c.byref(hdr))
        theme = A.find(items, '外观 · 日间', A.ROLE_SYSTEM_PUSHBUTTON)
        acc.do_default_action(theme['id'])
        time.sleep(.35)
        items = A.snapshot(acc)
        assert '外观 · 夜间' in [x['name'] for x in items], 'theme did not switch to night'
        for name in KEY_CONTROLS:
            assert_inside(hwnd, A.find(items, name), 1024, 768, '1024x768 night')
        A.capture_window(hwnd, 'layout-1024x768-night.png')
        print('PASS 1024x768 night: same controls remain visible')
    finally:
        if acc:
            acc.release()
        close(p, hwnd)

    # 1440×900 日间
    p, hwnd = launch(exe, 'prefs-layout-1440.txt', (1440, 900), 96)
    acc = None
    try:
        acc = A.Accessible(hwnd)
        time.sleep(.3)
        items = A.snapshot(acc)
        for name in KEY_CONTROLS:
            assert_inside(hwnd, A.find(items, name), 1440, 900, '1440x900 day')
        A.capture_window(hwnd, 'layout-1440x900-day.png')
        print('PASS 1440x900 day: key controls visible')
    finally:
        if acc:
            acc.release()
        close(p, hwnd)

    # 125% DPI（逻辑 1024×768，物理 1280×960）
    p, hwnd = launch(exe, 'prefs-layout-125.txt', (1280, 960), 120)
    acc = None
    try:
        acc = A.Accessible(hwnd)
        items = A.snapshot(acc)
        for name in KEY_CONTROLS:
            assert_inside(hwnd, A.find(items, name), 1280, 960, '125% DPI')
        c1 = rel(hwnd, A.find(items, '连接手机')['rect'])
        c2 = rel(hwnd, A.find(items, '本地增益')['rect'])
        c3 = rel(hwnd, A.find(items, '监听音量')['rect'])
        assert c1[2] <= c2[0] and c2[2] <= c3[0], ('125% column overlap', c1, c2, c3)
        h1 = c1[3] - c1[1]
        assert 50 <= h1 <= 56, ('button height not scaled by DPI', h1)
        A.capture_window(hwnd, 'layout-1024x768-125pct-day.png')
        print('PASS 125%% DPI: layout scales (connect button height=%d physical px)' % h1)
    finally:
        if acc:
            acc.release()
        close(p, hwnd)

    # 最小窗口 900×640：关键控件通过焦点滚动进入可视区。
    p, hwnd = launch(exe, 'prefs-layout-min.txt', (900, 640), 96)
    acc = None
    try:
        acc = A.Accessible(hwnd)
        items = A.snapshot(acc)
        target = A.find(items, '打开监听实验室')
        acc.select_focus(target['id'])
        time.sleep(.4)
        items = A.snapshot(acc)
        target = A.find(items, '打开监听实验室')
        assert_inside(hwnd, target, 900, 640, '900x640 after keyboard reveal')
        A.capture_window(hwnd, 'layout-900x640-revealed.png')
        print('PASS 900x640: keyboard focus scrolls the output column into view')
    finally:
        if acc:
            acc.release()
        close(p, hwnd)

    print('ALL LAYOUT/DPI CHECKS PASSED')


if __name__ == '__main__':
    main()
