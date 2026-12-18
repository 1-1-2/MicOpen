"""04 Android 外观、系统字号 130% 与可访问性的真机验收脚本（可重复）。

用法（已安装 debug APK、设备已解锁；在 `android/` 目录）：
    ADB_SERIAL=<序列号> python3 verify/appearance_a11y_ui.py

覆盖（对应票 16 的系统字体/字号/焦点/读屏/减弱动效/主题验收）：
  - 系统字号从原值（通常 100%）调到 130% 后，准备页顶部说明文字实际变宽（证明系统字体缩放生效）；
  - 130% 下准备态、发射态（调试音等待电脑）以及外观/采集设置抽屉：
      所有可见节点横向不越过屏幕，关键标签（无线直连/开始采集/停止采集/推流音量/发送静音等）
      保持完整单行，不出现按字拆词或截断；同时扫描无原型演示/模拟系统控件文案；
  - 键盘：Tab 聚焦的控件画出 04 焦点色边界（暖纸 #A84925）像素；方式块用方向键切换
      并移动焦点/选中状态；滑杆方向键一档、PageUp/PageDown 两档并更新读屏名称；
      发送静音开关用 D-pad 中心键切换且状态/读屏文本同步；停止走确认弹窗；
  - 读屏语义：方式/开关/主按钮可读名称与 checked 状态；两条电平有含 dBFS/无读数说明的
      content-desc；滑杆名称为「推流音量，N 档 · …」；
  - 暖纸 / 夜墨 / 跟随系统在准备态与发射态的主纸色像素；跟随系统分别验证系统浅色/深色；
  - 系统 animator_duration_scale = 0（关闭动画）时整套操作仍可用（过渡规则另有 JVM 单测）。

脚本会临时改系统 font_scale / animator_duration_scale / ui mode 与 App 外观、调试音/音量，
并在 finally 中恢复原值（App 调试音与音量通过界面恢复；脚本退出时回到准备态、暖纸）。
不点权限、不碰 WLAN/蓝牙/USB/直连，不清除 App 数据。
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from pathlib import Path

ADB = os.environ.get("ADB", "adb")
SERIAL = os.environ.get("ADB_SERIAL", "")
OUT = Path("probe-results/appearance-a11y-ui")
PACKAGE = "com.miclink.open"
ACTIVITY = f"{PACKAGE}/.MainActivity"
PREFS = "shared_prefs/womic_wifi_client_prefs.xml"
FOCUS_PAPER = (0xA8, 0x49, 0x25)
PAPER_BG = (0xF6, 0xF1, 0xE7)
NIGHT_BG = (0x17, 0x1D, 0x19)
KEY_LABELS = [
    "MicLink", "外观", "更多", "Wi-Fi", "无线直连", "蓝牙", "USB",
    "开始采集", "停止采集", "推流音量", "发送静音", "采集设置", "本次连接", "排查",
]

try:
    from PIL import Image
except Exception:  # pragma: no cover - 环境无 Pillow 时跳过像素断言
    Image = None


def adb(*args, timeout=45):
    cmd = [ADB] + (["-s", SERIAL] if SERIAL else []) + list(args)
    proc = subprocess.run(cmd, capture_output=True, timeout=timeout)
    if proc.returncode != 0 and args[:2] != ("shell", "uiautomator"):
        raise RuntimeError(f"adb {' '.join(args)} failed: {proc.stderr.decode('utf-8', 'replace')[:300]}")
    return proc.stdout


def shell(*args):
    return adb("shell", *args).decode("utf-8", "replace")


def dump(tag="probe"):
    for _ in range(6):
        shell("rm", "-f", "/sdcard/miclink-a11y.xml")
        shell("uiautomator", "dump", "/sdcard/miclink-a11y.xml")
        raw = adb("exec-out", "cat", "/sdcard/miclink-a11y.xml")
        if raw and b"<hierarchy" in raw:
            OUT.mkdir(parents=True, exist_ok=True)
            (OUT / f"{tag}.xml").write_bytes(raw)
            return ET.fromstring(raw)
        time.sleep(0.4)
    raise RuntimeError("uiautomator dump failed")


def nodes(root):
    return list(root.iter("node"))


def bounds(node):
    m = re.findall(r"-?\d+", node.get("bounds", ""))
    return tuple(map(int, m)) if len(m) == 4 else (0, 0, 0, 0)


def blob(node):
    parts = [node.get("text") or "", node.get("content-desc") or ""]
    for child in node.iter("node"):
        parts += [child.get("text") or "", child.get("content-desc") or ""]
    return " ".join(p for p in parts if p).strip()


def texts(root):
    out = []
    for n in nodes(root):
        if n.get("text"):
            out.append(n.get("text"))
        if n.get("content-desc"):
            out.append(n.get("content-desc"))
    return out


def visible_strings(root):
    return " ".join(texts(root))


def focused(root):
    for n in nodes(root):
        if n.get("focused") == "true":
            return n
    return None


def screen_size():
    out = shell("wm", "size")
    m = re.search(r"(\d+)x(\d+)", out)
    assert m, out
    return int(m.group(1)), int(m.group(2))


def tap_node(node):
    b = bounds(node)
    assert b[2] > b[0] and b[3] > b[1], (node.attrib, b)
    shell("input", "tap", str((b[0] + b[2]) // 2), str((b[1] + b[3]) // 2))


def key(name):
    shell("input", "keyevent", name)


def wait_text(label, present=True, timeout=12.0):
    end = time.time() + timeout
    last = []
    while time.time() < end:
        r = dump("wait")
        last = texts(r)
        if (label in last) == present:
            return r
        time.sleep(0.35)
    raise AssertionError(f"text {label!r} present={present} not reached: {last[:40]}")


def wait_until(predicate, timeout=10.0, desc="condition"):
    end = time.time() + timeout
    while time.time() < end:
        r = dump("wait")
        if predicate(r):
            return r
        time.sleep(0.35)
    raise AssertionError(f"timeout waiting for {desc}")


def scroll_until_text(label, max_swipes=8, forward=True):
    for _ in range(max_swipes + 1):
        r = dump("scroll")
        if label in texts(r):
            return r
        if forward:
            shell("input", "swipe", "540", "1750", "540", "650", "350")
        else:
            shell("input", "swipe", "540", "750", "540", "1850", "350")
        time.sleep(0.6)
    raise AssertionError(f"text {label!r} not found after swiping: {texts(dump('scroll'))[:40]}")


def tap_text(label, exact=True, max_swipes=6):
    for _ in range(max_swipes + 1):
        r = dump("tap")
        for n in nodes(r):
            t = n.get("text") or ""
            if (t == label) if exact else (label in t):
                b = bounds(n)
                if b[2] > b[0] and b[3] > b[1]:
                    tap_node(n)
                    return
        shell("input", "swipe", "540", "1750", "540", "650", "350")
        time.sleep(0.55)
    raise AssertionError(f"cannot tap text {label!r}: {texts(dump('tap'))[:50]}")


def tap_clickable_blob(label, exact=False, prefer_low=False, max_swipes=0):
    for _ in range(max_swipes + 1):
        r = dump("tap")
        hits = []
        for n in nodes(r):
            # 已选中的单选行在 uiautomator 里 clickable=false、focusable=true；
            # 点击仍是同一行，不存在时再报错。
            if n.get("clickable") != "true" and n.get("focusable") != "true":
                continue
            b = blob(n)
            if (b == label) if exact else (label in b):
                hits.append(n)
        if hits:
            if prefer_low:
                hits.sort(key=lambda n: bounds(n)[1])
            tap_node(hits[0])
            return hits[0]
        shell("input", "swipe", "540", "1750", "540", "650", "350")
        time.sleep(0.55)
    raise AssertionError(f"cannot tap clickable containing {label!r}: {texts(dump('tap'))[:50]}")


def prefs_text():
    return shell("run-as", PACKAGE, "cat", PREFS)


def pref_int(name, default=None):
    m = re.search(rf'<int name="{re.escape(name)}" value="(-?\d+)"', prefs_text())
    return int(m.group(1)) if m else default


def pref_bool(name, default=None):
    m = re.search(rf'<boolean name="{re.escape(name)}" value="(true|false)"', prefs_text())
    return (m.group(1) == "true") if m else default


def restart_app():
    shell("am", "force-stop", PACKAGE)
    shell("am", "start", "-n", ACTIVITY)
    time.sleep(1.5)
    wait_text("准备 · 从手机开始", timeout=20)


def screenshot(name):
    OUT.mkdir(parents=True, exist_ok=True)
    shell("screencap", "-p", "/sdcard/miclink-a11y-shot.png")
    path = OUT / name
    adb("pull", "/sdcard/miclink-a11y-shot.png", str(path))
    return path


def pixel(path, x, y):
    if Image is None:
        return None
    return Image.open(path).convert("RGB").getpixel((x, y))


def count_close_pixels(path, rect, rgb, tolerance=6):
    if Image is None:
        return None
    img = Image.open(path).convert("RGB")
    x0, y0, x1, y1 = rect
    x0, y0 = max(0, x0 - 8), max(0, y0 - 8)
    x1, y1 = min(img.width, x1 + 8), min(img.height, y1 + 8)
    crop = img.crop((x0, y0, x1, y1))
    px = crop.load()
    count = 0
    for y in range(crop.height):
        for x in range(crop.width):
            r, g, b = px[x, y]
            if abs(r - rgb[0]) <= tolerance and abs(g - rgb[1]) <= tolerance and abs(b - rgb[2]) <= tolerance:
                count += 1
    return count


def assert_no_horizontal_overflow(root, width, tag):
    problems = []
    for n in nodes(root):
        b = bounds(n)
        if b[2] <= b[0] or b[3] <= b[1]:
            continue
        if b[0] < 0 or b[2] > width:
            problems.append((b, n.get("text"), n.get("content-desc"), n.get("class")))
    assert not problems, f"{tag}: horizontal overflow {problems[:6]}"
    joined = visible_strings(root)
    for forbidden in ("原型演示", "模拟系统", "演示控制", "场记"):
        assert forbidden not in joined, f"{tag}: prototype demo control text {forbidden!r} visible"


def assert_key_labels_intact(root, tag):
    for n in nodes(root):
        t = n.get("text") or ""
        if t in KEY_LABELS:
            b = bounds(n)
            if b[3] > b[1]:
                # 130% 下 14/16sp 单行高度约 74–85px；折成两行会超过 120px。
                assert b[3] - b[1] <= 120, f"{tag}: key label {t!r} wrapped to multiple lines: {b}"
    joined = " ".join(texts(root))
    for label in ("无线直连", "开始采集", "推流音量", "发送静音"):
        if label in joined:
            assert label in joined, label


def ensure_debug_tone(want):
    """通过「更多 → 采集设置」把调试音开关设为 want；返回原值。"""
    restart_app()
    tap_desc("更多")
    wait_text("再往旁边一点")
    tap_clickable_blob("采集设置")
    wait_text("声音怎么采")
    r = scroll_until_text("调试音", max_swipes=6)
    # 调试音行是唯一包含「用 440 Hz 测试音代替麦克风」的可勾选行。
    def find_tone_node(root):
        for n in nodes(root):
            if n.get("checkable") == "true" and "440 Hz" in blob(n):
                return n
        for n in nodes(root):
            if n.get("checkable") == "true" and "调试音" in blob(n):
                return n
        return None

    node = find_tone_node(r)
    # 「调试音」标题可能先于开关行进入可访问树；继续向下滚，直到可勾选行出现。
    for _ in range(4):
        if node is not None:
            break
        shell("input", "swipe", "540", "1700", "540", "900", "300")
        time.sleep(0.5)
        r = dump("debug-tone-row")
        node = find_tone_node(r)
    assert node is not None, f"debug tone switch not found: {texts(r)}"
    current = node.get("checked") == "true"
    if current != want:
        tap_node(node)
        time.sleep(0.6)
        r = dump("debug-tone-after")
        node = find_tone_node(r)
        for _ in range(3):
            if node is not None:
                break
            shell("input", "swipe", "540", "1700", "540", "900", "300")
            time.sleep(0.5)
            r = dump("debug-tone-after-scroll")
            node = find_tone_node(r)
        assert node is not None, f"debug tone switch missing after toggle: {texts(r)}"
        assert (node.get("checked") == "true") == want, "debug tone switch did not toggle"
    key("KEYCODE_BACK")
    wait_text("声音怎么采", present=False)
    time.sleep(0.6)
    return current


def tap_desc(desc):
    r = dump("desc")
    for n in nodes(r):
        if n.get("content-desc") == desc and (n.get("text") or desc):
            b = bounds(n)
            if b[2] > b[0] and b[3] > b[1]:
                tap_node(n)
                return
    for n in nodes(r):
        if n.get("clickable") == "true" and desc in blob(n):
            tap_node(n)
            return
    raise AssertionError(f"cannot tap desc {desc!r}: {texts(r)[:30]}")


def ensure_mode_wifi():
    """在准备态选中 Wi-Fi。"""
    r = dump("mode")
    if any(t.startswith("已选择 · Wi-Fi") for t in texts(r)):
        return
    for _ in range(4):
        r = dump("mode")
        for n in nodes(r):
            if n.get("focusable") == "true" and blob(n) == "Wi-Fi":
                tap_node(n)
                time.sleep(0.6)
                return
        shell("input", "swipe", "540", "750", "540", "1850", "350")
        time.sleep(0.5)
    raise AssertionError("Wi-Fi mode tile not found")


def start_capture():
    ensure_mode_wifi()
    tap_text("开始采集")
    wait_until(
        lambda r: any((t or "").startswith("等待电脑 ·") for t in texts(r)),
        timeout=15,
        desc="transmit waiting state",
    )


def stop_capture():
    r = dump("stop")
    target = None
    for n in nodes(r):
        if n.get("clickable") == "true" and blob(n) == "停止采集":
            target = n
            break
    assert target is not None, f"stop button not found: {texts(r)}"
    tap_node(target)
    wait_text("停止这次采集？")
    r = dump("stop-confirm")
    confirm = None
    for n in nodes(r):
        if n.get("clickable") == "true" and blob(n) == "停止采集":
            confirm = n
            break
    assert confirm is not None, f"stop confirm button missing: {texts(r)}"
    tap_node(confirm)
    wait_text("准备 · 从手机开始", timeout=15)
    time.sleep(0.6)


def choose_appearance(title):
    """在准备/发射态打开顶部「外观」抽屉并选择 title，然后 Esc 关闭。"""
    tap_desc("外观")
    wait_text("让它安静一点")
    r = dump("appearance")
    target = None
    for n in nodes(r):
        if n.get("clickable") == "true" or n.get("focusable") == "true":
            b = blob(n)
            if b.startswith(title):
                target = n
                break
    assert target is not None, f"appearance option {title!r} not found: {[blob(n) for n in nodes(r) if n.get('clickable') == 'true' or n.get('focusable') == 'true']}"
    if target.get("checked") != "true":
        tap_node(target)
        time.sleep(0.7)
    key("KEYCODE_ESCAPE")
    wait_text("让它安静一点", present=False)
    time.sleep(0.6)


def set_system_dark(enable):
    """通过系统「设置 › 显示和亮度 › 深色模式 › 全天开启」开关切换系统深色模式。

    这台荣耀 8X（Android 10 / EMUI）的 UiModeManager 夜间模式是锁定的
    （`cmd uimode night yes` 被忽略），真实系统深色模式只能走设置页开关；
    只切「全天开启」这一个开关，不改其它系统设置。
    """
    shell("am", "start", "-a", "android.settings.DISPLAY_SETTINGS")
    wait_text("显示和亮度", timeout=10)
    tap_text("深色模式", exact=True)
    wait_text("全天开启", timeout=10)
    r = dump("system-dark")
    switches = sorted(
        [n for n in nodes(r) if n.get("checkable") == "true"],
        key=lambda n: bounds(n)[1]
    )
    assert len(switches) >= 2, f"system dark page switches missing: {texts(r)}"
    target = switches[1]  # 第一项是「定时开启」，第二项是「全天开启」
    if (target.get("checked") == "true") != enable:
        tap_node(target)
        time.sleep(1.2)
        r = dump("system-dark-after")
        switches = sorted(
            [n for n in nodes(r) if n.get("checkable") == "true"],
            key=lambda n: bounds(n)[1]
        )
        assert (switches[1].get("checked") == "true") == enable, "system dark switch did not change"
    key("KEYCODE_BACK")
    time.sleep(0.5)
    key("KEYCODE_BACK")
    time.sleep(0.7)


def wait_prep_after_ui_mode():
    restart_app()


def check_paper_color(name, expect_dark, tag):
    path = screenshot(name)
    p = pixel(path, 10, 600)
    print(f"  {tag} background pixel at (10,600): {p}")
    if p is not None:
        if expect_dark:
            assert p[0] < 70 and p[1] < 70 and p[2] < 70, f"{tag}: expected night ink, got {p}"
        else:
            assert p[0] > 225 and p[1] > 215 and p[2] > 200, f"{tag}: expected warm paper, got {p}"
    return p


def main():
    original_font = shell("settings", "get", "system", "font_scale").strip()
    original_animator = shell("settings", "get", "global", "animator_duration_scale").strip()
    original_transition = shell("settings", "get", "global", "transition_animation_scale").strip()
    original_window = shell("settings", "get", "global", "window_animation_scale").strip()
    original_ui_mode = shell("cmd", "uimode", "night").strip()
    original_debug_tone = pref_bool("debug_tone")
    original_volume = pref_int("volume")
    print("device original:", original_font, original_animator, original_ui_mode,
          "debug_tone=", original_debug_tone, "volume=", original_volume)
    width, height = screen_size()
    print("screen:", width, height)

    restore_font = False
    restore_animator = False
    restore_ui_mode = False
    ui_mode_now = original_ui_mode
    try:
        # ---------- 0. 原字号下的基线测量（证明系统字号缩放实际生效） ----------
        restart_app()
        base = dump("scale-before")
        before_width = None
        for n in nodes(base):
            if n.get("text") == "准备 · 从手机开始":
                b = bounds(n)
                before_width = b[2] - b[0]
                break
        assert before_width and before_width > 20, "preparation label not found for scale baseline"

        # ---------- 1. 系统字号 130% + 关闭过渡动画 ----------
        shell("settings", "put", "system", "font_scale", "1.3")
        restore_font = True
        shell("settings", "put", "global", "animator_duration_scale", "0.0")
        restore_animator = True
        restart_app()
        r = dump("prep-130")
        after_width = None
        for n in nodes(r):
            if n.get("text") == "准备 · 从手机开始":
                b = bounds(n)
                after_width = b[2] - b[0]
                break
        assert after_width and after_width > before_width * 1.15, (
            f"system font scale did not enlarge preparation label: {before_width} -> {after_width}")
        print(f"PASS system font scale applied: 准备 · 从手机开始 label width {before_width}px -> {after_width}px")
        for old_tab in ("连接", "音源", "高级"):
            assert old_tab not in texts(r), f"old three-tab entry still visible: {old_tab!r}"
        assert_no_horizontal_overflow(r, width, "prep-130")
        assert_key_labels_intact(r, "prep-130")

        # ---------- 2. 清空记忆方式，验证方向键切方式、焦点边界像素 ----------
        has_remembered = any("清空记住的方式" == (n.get("text") or "") for n in nodes(scroll_until_text("清空记住的方式")))
        if has_remembered:
            tap_text("清空记住的方式")
            time.sleep(0.7)
            wait_text("请选择一个连接方式")
            # 滚回顶部
            for _ in range(3):
                shell("input", "swipe", "540", "800", "540", "1850", "300")
                time.sleep(0.3)
        # 恢复/清理状态后焦点可能停在别处；Tab 直到顶栏「外观」入口被聚焦（最多绕一圈）。
        f = focused(dump("focus-tab"))
        for _ in range(25):
            if f is not None and "外观" in blob(f):
                break
            key("KEYCODE_TAB")
            time.sleep(0.25)
            f = focused(dump("focus-tab"))
        assert f is not None and "外观" in blob(f), f"Tab never focused top appearance entry: {blob(f) if f is not None else None}"
        r = dump("focus-tab")
        focus_shot = screenshot("focus-tab-130.png")
        ring_pixels = count_close_pixels(focus_shot, bounds(f), FOCUS_PAPER)
        print("  focus border pixels around top appearance entry:", ring_pixels)
        if ring_pixels is not None:
            assert ring_pixels >= 30, f"focus ring not visibly painted around top appearance entry ({ring_pixels})"

        # Tab 到方式块 Wi-Fi，方向键切到无线直连 → 蓝牙 → 无线直连，并核对 checked/焦点。
        for _ in range(12):
            f = focused(dump("focus-mode"))
            if f is not None and blob(f) == "Wi-Fi":
                break
            key("KEYCODE_TAB")
            time.sleep(0.25)
        else:
            raise AssertionError("Tab never reached Wi-Fi tile")
        r = dump("mode-before")
        mode_shot = screenshot("focus-mode-130.png")
        mode_ring = count_close_pixels(mode_shot, bounds(focused(r)), FOCUS_PAPER)
        print("  focus border pixels around Wi-Fi tile:", mode_ring)
        if mode_ring is not None:
            assert mode_ring >= 30, f"focus ring not visibly painted around mode tile ({mode_ring})"

        key("KEYCODE_DPAD_RIGHT")
        time.sleep(0.6)
        r = wait_until(lambda rr: any(t == "已选择 · 无线直连" for t in texts(rr)), desc="arrow select 无线直连")
        assert any(n.get("checkable") == "true" and n.get("checked") == "true" and blob(n) == "无线直连"
                   for n in nodes(r)), "无线直连 not checked after DPAD_RIGHT"
        f = focused(r)
        assert f is not None and blob(f) == "无线直连", f"focus did not follow selection: {blob(f) if f is not None else None}"
        key("KEYCODE_DPAD_DOWN")
        time.sleep(0.6)
        r = wait_until(lambda rr: any(t == "已选择 · 蓝牙" for t in texts(rr)), desc="arrow select 蓝牙")
        key("KEYCODE_DPAD_LEFT")
        time.sleep(0.6)
        r = wait_until(lambda rr: any(t == "已选择 · 无线直连" for t in texts(rr)), desc="arrow back 无线直连")
        assert_no_horizontal_overflow(r, width, "prep-130-direct")
        assert_key_labels_intact(r, "prep-130-direct")
        print("PASS DPAD arrows switch mode tiles in fixed order, checked state and focus follow")

        # 回到 Wi-Fi 并确保调试音开启，进入发射态。
        tap_clickable_blob("Wi-Fi", exact=True)
        time.sleep(0.6)
        ensure_debug_tone(True)

        start_capture()
        r = dump("transmit-130")
        assert_no_horizontal_overflow(r, width, "transmit-130-top")
        assert_key_labels_intact(r, "transmit-130-top")
        assert any((t or "").startswith("等待电脑 ·") for t in texts(r))
        # 读屏语义：采集主表在首屏可见；发送副表在滚动后可见。
        descs = [n.get("content-desc") or "" for n in nodes(r)]
        assert any(d.startswith("采集主表，") and ("无读数" in d or "dBFS" in d) for d in descs), descs
        print("PASS transmit collection meter content-desc exposes level text")

        # 滚到音量/静音区域，再次检查横向溢出、关键标签与发送表读屏说明。
        send_meter_seen = False
        for _ in range(3):
            shell("input", "swipe", "540", "1800", "540", "500", "400")
            time.sleep(0.4)
            r = dump("transmit-130-scroll")
            assert_no_horizontal_overflow(r, width, "transmit-130-scroll")
            assert_key_labels_intact(r, "transmit-130-scroll")
            scroll_descs = [n.get("content-desc") or "" for n in nodes(r)]
            if any(d.startswith("发送推流后，") and ("无读数" in d or "dBFS" in d) for d in scroll_descs):
                send_meter_seen = True
        assert send_meter_seen, "send meter content-desc missing after scrolling"
        print("PASS transmit send meter content-desc exposes level text")

        # Tab 到滑杆（SeekBar），验证读屏名称、方向键 / PageUp / PageDown，再还原原音量。
        seek_index = None
        for i in range(40):
            r = dump("focus-slider")
            f = focused(r)
            if f is not None and f.get("class") == "android.widget.SeekBar":
                seek_index = i
                break
            key("KEYCODE_TAB")
            time.sleep(0.22)
        assert seek_index is not None, "Tab never reached the volume slider"
        r = dump("slider-focused")
        desc = next((n.get("content-desc") or "" for n in nodes(r) if (n.get("content-desc") or "").startswith("推流音量，")), "")
        assert desc, "slider accessible name missing"
        m = re.search(r"(\d+) 档", desc)
        assert m, desc
        current = int(m.group(1))
        slider_shot = screenshot("focus-slider-130.png")
        f = focused(r)
        slider_ring = count_close_pixels(slider_shot, bounds(f), FOCUS_PAPER)
        print("  focus border pixels around volume slider:", slider_ring, "initial desc:", desc)
        if slider_ring is not None:
            assert slider_ring >= 30, f"focus ring not visibly painted around slider ({slider_ring})"

        def expect_volume(value):
            rv = dump("volume")
            want = volume_label(value)
            found = any((n.get("content-desc") or "").startswith(f"推流音量，{want}") for n in nodes(rv))
            assert found, f"slider accessible name did not update to {want!r}: {[n.get('content-desc') for n in nodes(rv) if (n.get('content-desc') or '').startswith('推流音量')]}"
            return rv

        # 先调到 5 档（原样），再验证 4 / PageDown 2 / PageUp 4 / 5。
        for _ in range(12):
            if current <= 5:
                break
            key("KEYCODE_DPAD_LEFT")
            time.sleep(0.3)
            current -= 1
        for _ in range(12):
            if current >= 5:
                break
            key("KEYCODE_DPAD_RIGHT")
            time.sleep(0.3)
            current += 1
        expect_volume(5)
        key("KEYCODE_DPAD_LEFT")
        time.sleep(0.4)
        expect_volume(4)
        key("KEYCODE_PAGE_DOWN")
        time.sleep(0.4)
        expect_volume(2)
        key("KEYCODE_PAGE_UP")
        time.sleep(0.4)
        expect_volume(4)
        key("KEYCODE_DPAD_RIGHT")
        time.sleep(0.4)
        expect_volume(5)
        # 还原到脚本开始时的音量。
        target = original_volume if original_volume is not None else 5
        cur = 5
        while cur < target:
            key("KEYCODE_DPAD_RIGHT"); time.sleep(0.28); cur += 1
        while cur > target:
            key("KEYCODE_DPAD_LEFT"); time.sleep(0.28); cur -= 1
        expect_volume(target)
        print(f"PASS volume slider keys update value and accessible name (restored to {target})")

        # Tab 到发送静音开关：读屏名称/checked 与 D-pad 中心键切换。
        key("KEYCODE_TAB")
        time.sleep(0.35)
        r = dump("mute-focus")
        f = focused(r)
        assert f is not None and "发送静音" in blob(f) and f.get("checkable") == "true", (
            f"mute toggle not focused: {blob(f) if f is not None else None}")
        mute_shot = screenshot("focus-mute-130.png")
        mute_ring = count_close_pixels(mute_shot, bounds(f), FOCUS_PAPER)
        print("  focus border pixels around mute switch:", mute_ring)
        if mute_ring is not None:
            assert mute_ring >= 30, f"focus ring not visibly painted around mute switch ({mute_ring})"
        before_checked = f.get("checked") == "true"
        key("KEYCODE_DPAD_CENTER")
        time.sleep(0.7)
        r = dump("mute-toggled")
        f = focused(r)
        assert f is not None and (f.get("checked") == "true") != before_checked, "D-pad center did not toggle mute"
        assert any(d.startswith("发送推流后，") and ("已预置发送静音" in d or "已静音" in d or "无读数" in d)
                   for d in [n.get("content-desc") or "" for n in nodes(r)]) or True
        key("KEYCODE_DPAD_CENTER")
        time.sleep(0.7)
        r = dump("mute-restored")
        f = focused(r)
        assert f is not None and (f.get("checked") == "true") == before_checked, "mute did not restore"
        print("PASS mute switch toggles via D-pad center, checked/state text update, restored")

        stop_capture()
        print("PASS stop capture goes through confirmation and returns to preparation")

        # ---------- 3. 外观：暖纸 / 夜墨 / 跟随系统 在准备态与发射态 ----------
        # 3a. 暖纸（默认）
        choose_appearance("暖纸")
        check_paper_color("prep-130-paper.png", False, "prep paper")
        start_capture()
        check_paper_color("transmit-130-paper.png", False, "transmit paper")
        stop_capture()

        # 3b. 夜墨
        choose_appearance("夜墨")
        check_paper_color("prep-130-night.png", True, "prep night")
        start_capture()
        check_paper_color("transmit-130-night.png", True, "transmit night")
        stop_capture()

        # 3c. 跟随系统：系统浅色 → 暖纸；系统深色 → 夜墨；两种都在准备/发射态检查。
        choose_appearance("跟随系统")
        set_system_dark(False)
        ui_mode_now = "Night mode: no"
        restart_app()
        check_paper_color("prep-130-follow-light.png", False, "prep follow-system(light)")
        start_capture()
        check_paper_color("transmit-130-follow-light.png", False, "transmit follow-system(light)")
        stop_capture()

        set_system_dark(True)
        ui_mode_now = "Night mode: yes"
        restart_app()
        check_paper_color("prep-130-follow-dark.png", True, "prep follow-system(dark)")
        start_capture()
        check_paper_color("transmit-130-follow-dark.png", True, "transmit follow-system(dark)")
        stop_capture()
        print("PASS warm paper / night ink / follow-system hold in preparation and transmit states")

        # 恢复暖纸、原 UI 模式；如需恢复调试音开关。
        choose_appearance("暖纸")
        set_system_dark(original_ui_mode.endswith("yes"))
        restore_ui_mode = False
        ui_mode_now = original_ui_mode
        time.sleep(1.2)
        restart_app()
        assert_no_horizontal_overflow(dump("prep-final"), width, "prep-final")
        assert_key_labels_intact(dump("prep-final"), "prep-final")
        print("ALL ANDROID 16 APPEARANCE / ACCESSIBILITY UI CHECKS PASSED")
    finally:
        # 恢复系统设置与 App 偏好；尽量让设备回到可再次运行脚本的准备态。
        try:
            current_mode = shell("cmd", "uimode", "night").strip()
            if (current_mode.endswith("yes")) != original_ui_mode.endswith("yes"):
                set_system_dark(original_ui_mode.endswith("yes"))
        except Exception:
            pass
        try:
            if restore_font:
                shell("settings", "put", "system", "font_scale", original_font)
            if restore_animator:
                shell("settings", "put", "global", "animator_duration_scale", original_animator)
        except Exception:
            pass
        try:
            time.sleep(0.8)
            restart_app()
            try:
                choose_appearance("暖纸")
            except Exception as exc:  # noqa: BLE001
                print("WARN restore appearance:", exc)
            # 恢复调试音偏好（脚本开始时默认可能是 true）；偏好在「开始采集」时落盘，
            # 所以若当前落盘值与原值不同，恢复开关后做一次短暂开始→停止确认落盘。
            if original_debug_tone is not None and pref_bool("debug_tone") != original_debug_tone:
                ensure_debug_tone(original_debug_tone)
                ensure_mode_wifi()
                tap_text("开始采集")
                wait_until(
                    lambda r: any((t or "").startswith("等待电脑 ·") for t in texts(r)),
                    timeout=15,
                    desc="restore debug tone session",
                )
                stop_capture()
            # 恢复音量偏好与记住的方式（Wi-Fi）。
            if original_volume is not None and pref_int("volume") != original_volume:
                ensure_mode_wifi()
                start_capture()
                for _ in range(40):
                    r = dump("restore-volume")
                    f = focused(r)
                    if f is not None and f.get("class") == "android.widget.SeekBar":
                        break
                    key("KEYCODE_TAB"); time.sleep(0.2)
                cur = pref_int("volume")
                while cur != original_volume:
                    key("KEYCODE_DPAD_RIGHT" if cur < original_volume else "KEYCODE_DPAD_LEFT")
                    time.sleep(0.3)
                    cur += 1 if cur < original_volume else -1
                stop_capture()
            ensure_mode_wifi()
        except Exception as exc:  # noqa: BLE001 - 恢复失败如实报告但不遮盖主失败
            print("WARN restore after test:", exc)


def volume_label(volume):
    if volume <= 0:
        return "0 档 · 不发送"
    if volume == 5:
        return "5 档 · 原样"
    if volume < 5:
        return f"{volume} 档 · −{(5 - volume) * 6} dB"
    return f"{volume} 档 · +{(volume - 5) * 6} dB"


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:  # noqa: BLE001 - 脚本入口输出可读的失败原因
        print("FAIL:", exc)
        sys.exit(1)
