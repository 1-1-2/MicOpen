"""Exercise the 04 troubleshooting sheet at normal and enlarged font sizes; no radio claim."""
from pathlib import Path
import re
import subprocess
import time
import xml.etree.ElementTree as ET

OUT = Path('probe-results/ui-screenshots')
OUT.mkdir(parents=True, exist_ok=True)


def adb(*args):
    return subprocess.check_output(['adb', *args], timeout=30)


def read_ui():
    adb('shell', 'uiautomator', 'dump', '/sdcard/miclink-log-ui.xml')
    raw = adb('exec-out', 'cat', '/sdcard/miclink-log-ui.xml')
    return ET.fromstring(raw)


def dump(name):
    root = read_ui()
    raw = adb('exec-out', 'cat', '/sdcard/miclink-log-ui.xml')
    (OUT / (name + '.xml')).write_bytes(raw)
    return root


def bounds(node):
    return tuple(map(int, re.findall(r'\d+', node.get('bounds', ''))))


def find(root, text):
    for node in root.iter('node'):
        value = node.get('text') or ''
        desc = node.get('content-desc') or ''
        if value == text or desc == text:
            box = bounds(node)
            if len(box) == 4 and box[2] > box[0] and box[3] > box[1]:
                return node
    return None


def tap_label(label):
    for _ in range(5):
        root = read_ui()
        node = find(root, label)
        if node is not None:
            left, top, right, bottom = bounds(node)
            adb('shell', 'input', 'tap', str((left + right) // 2), str((top + bottom) // 2))
            time.sleep(1.0)
            return
        time.sleep(0.5)
    raise AssertionError('control missing: ' + label)


def open_troubleshooting():
    tap_label('更多')
    for _ in range(3):
        root = read_ui()
        node = find(root, '排查')
        if node is not None:
            left, top, right, bottom = bounds(node)
            adb('shell', 'input', 'tap', str((left + right) // 2), str((top + bottom) // 2))
            time.sleep(1.0)
            return
        # The More sheet is scrollable if a larger font pushes rows below the fold.
        adb('shell', 'input', 'swipe', '540', '1900', '540', '1200', '250')
        time.sleep(0.5)
    raise AssertionError('troubleshooting row missing in More sheet')


old_scale = adb('shell', 'settings', 'get', 'system', 'font_scale').decode().strip()
try:
    for scale in ('1.0', '1.3'):
        adb('shell', 'settings', 'put', 'system', 'font_scale', scale)
        time.sleep(2)
        open_troubleshooting()
        name = '06-logs-font-' + scale.replace('.', '-')
        root = dump(name)
        assert find(root, '发生的事情，都在这里') is not None, 'troubleshooting heading missing: ' + scale
        assert find(root, '关闭排查') is not None, 'troubleshooting close control missing: ' + scale
        buttons = [find(root, text) for text in ('暂停更新', '复制当前快照', '清空')]
        assert all(n is not None for n in buttons), ('troubleshooting controls missing', scale)
        boxes = [bounds(n) for n in buttons]
        # One horizontal row: all buttons overlap vertically and don't overlap each other.
        assert max(b[1] for b in boxes) < min(b[3] for b in boxes), ('log controls wrapped', scale, boxes)
        assert all(boxes[i][2] <= boxes[i + 1][0] for i in range(2)), ('log header overlaps', scale, boxes)
        (OUT / (name + '.png')).write_bytes(adb('exec-out', 'screencap', '-p'))
        print('PASS troubleshooting sheet controls fit at font scale ' + scale)
        tap_label('关闭排查')
finally:
    if old_scale == 'null':
        adb('shell', 'settings', 'delete', 'system', 'font_scale')
    else:
        adb('shell', 'settings', 'put', 'system', 'font_scale', old_scale)
    time.sleep(1)
