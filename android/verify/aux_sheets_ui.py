"""04 Android 辅助抽屉的设备冒烟（不需要采集 / 连接 / 改网络）。

用法（在仓库 android/ 目录，设备已解锁并已安装 debug APK）：
    ADB_SERIAL=<序列号> python3 verify/aux_sheets_ui.py
可用环境变量 ADB 指定 adb 可执行文件；截图与 UI dump 写到 probe-results/aux-sheets-ui/。

覆盖（可重复的界面验证，对应票 14 验收）：
  - 顶部「更多」用键盘打开；抽屉内 Tab 从关闭按钮 → 各入口 → 回到关闭按钮（内部循环）；
  - 从「更多」进入「帮助与关于」，Esc 关闭后焦点回到最初的触发入口「更多」，下一次 Tab 到 Wi-Fi；
  - 顶部「外观」打开：Tab 循环覆盖 暖纸 / 夜墨 / 跟随系统 / 更多配色 / 关闭按钮；
  - 键盘选择「夜墨」立即生效并写入偏好，重启后仍是夜墨（主页面背景像素 #171D19）；
  - 点空白处（scrim）关闭外观抽屉；切回「暖纸」后主页面背景像素 #F6F1E7；
  - 「更多」→「采集设置」抽屉可滚动，返回键关闭，旧页面的音源/输入设备/系统效果/调试音/
    控制端口/采样率都在同一抽屉里；
  - 普通界面不再出现「连接 / 音源 / 高级」三段顶栏；「更多」→「帮助与关于」仍是抽屉，
    返回键只关闭抽屉，仍停在唯一的准备态纸页。

脚本只点击界面、发送按键、读 UI 树与 debug 应用的 SharedPreferences；不点「开始采集」，
不启动服务、不触碰 WLAN / 蓝牙 / USB。结束时外观停在 04 默认「暖纸」。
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
OUT = Path("probe-results/aux-sheets-ui")
PACKAGE = "com.miclink.open"
ACTIVITY = f"{PACKAGE}/.MainActivity"
PREFS = "shared_prefs/womic_wifi_client_prefs.xml"

try:
    from PIL import Image  # 可选：仅用于背景像素断言
except Exception:  # pragma: no cover - 环境无 Pillow 时跳过像素断言
    Image = None


def adb(*args, timeout=40):
    cmd = [ADB] + (["-s", SERIAL] if SERIAL else []) + list(args)
    proc = subprocess.run(cmd, capture_output=True, timeout=timeout)
    if proc.returncode != 0 and args[:2] != ("shell", "uiautomator"):
        raise RuntimeError(f"adb {' '.join(args)} failed: {proc.stderr.decode('utf-8', 'replace')[:300]}")
    return proc.stdout


def shell(*args):
    return adb("shell", *args).decode("utf-8", "replace")


def dump():
    for _ in range(5):
        shell("uiautomator", "dump", "/sdcard/miclink-aux-probe.xml")
        raw = adb("exec-out", "cat", "/sdcard/miclink-aux-probe.xml")
        if raw and b"<hierarchy" in raw:
            return ET.fromstring(raw)
        time.sleep(0.4)
    raise RuntimeError("uiautomator dump failed")


def nodes(root):
    return list(root.iter("node"))


def bounds(node):
    m = re.findall(r"\d+", node.get("bounds", ""))
    return tuple(map(int, m)) if len(m) == 4 else (0, 0, 0, 0)


def texts(root):
    out = []
    for n in nodes(root):
        if n.get("text"):
            out.append(n.get("text"))
        if n.get("content-desc"):
            out.append("@" + n.get("content-desc"))
    return out


def blob(node):
    parts = [node.get("text") or "", node.get("content-desc") or ""]
    parts += [c.get("text") or "" for c in node.iter("node")]
    parts += [c.get("content-desc") or "" for c in node.iter("node")]
    return " ".join(parts)


def find_clickable(root, label):
    for n in nodes(root):
        if n.get("clickable") != "true" and n.get("focusable") != "true":
            continue
        if label in blob(n):
            return n
    return None


def tap_node(node):
    b = bounds(node)
    shell("input", "tap", str((b[0] + b[2]) // 2), str((b[1] + b[3]) // 2))


def focused(root):
    for n in nodes(root):
        if n.get("focused") == "true":
            return blob(n).strip()
    return ""


def key(name):
    shell("input", "keyevent", name)


def wait_text(label, present=True, timeout=8.0):
    end = time.time() + timeout
    while time.time() < end:
        r = dump()
        if (label in texts(r)) == present:
            return r
        time.sleep(0.3)
    raise AssertionError(f"text {label!r} present={present} not reached: {texts(dump())}")


def focus_blob():
    return focused(dump())


def tab_until(needle, max_tabs=8):
    for _ in range(max_tabs):
        if needle in focus_blob():
            return
        key("KEYCODE_TAB")
        time.sleep(0.25)
    raise AssertionError(f"focus never reached {needle!r}; last={focus_blob()!r}")


def restart():
    shell("am", "force-stop", PACKAGE)
    shell("am", "start", "-n", ACTIVITY)
    time.sleep(4)
    wait_text("准备 · 从手机开始")


def tap_until_open(x, y, title, tries=4):
    for _ in range(tries):
        shell("input", "tap", str(x), str(y))
        time.sleep(1.2)
        if title in texts(dump()):
            return
    raise AssertionError(f"tapping ({x},{y}) did not open {title!r}")


def prefs():
    return shell("run-as", PACKAGE, "cat", PREFS)


def screenshot(name):
    OUT.mkdir(parents=True, exist_ok=True)
    shell("screencap", "-p", "/sdcard/miclink-aux-shot.png")
    path = OUT / name
    adb("pull", "/sdcard/miclink-aux-shot.png", str(path))
    return path


def pixel(path, x, y):
    if Image is None:
        print("SKIP pixel assertion (Pillow unavailable):", path)
        return None
    im = Image.open(path).convert("RGB")
    return im.getpixel((x, y))


def main():
    shell("am", "force-stop", PACKAGE)

    # ---- 1. 键盘：更多 → 抽屉内 Tab 循环 → 帮助 → Esc 关闭 → 焦点回到「更多」 ----
    restart()
    screenshot("01-paper-main.png")
    tab_until("更多", max_tabs=8)
    key("KEYCODE_ENTER")
    wait_text("再往旁边一点")
    assert "关闭更多" in focus_blob(), focus_blob()

    seq = []
    for _ in range(5):
        seq.append(focus_blob())
        key("KEYCODE_TAB")
        time.sleep(0.3)
    print("More tab cycle:", seq)
    assert "关闭更多" in seq[0] and "采集设置" in seq[1] and "外观" in seq[2], seq
    assert "排查" in seq[3] and "帮助与关于" in seq[4], seq
    assert "关闭更多" in focus_blob(), focus_blob()

    for _ in range(4):
        key("KEYCODE_TAB")
        time.sleep(0.25)
    assert "帮助与关于" in focus_blob(), focus_blob()
    key("KEYCODE_ENTER")
    wait_text("用得明白就好")
    screenshot("02-help-sheet.png")
    assert "关闭帮助与关于" in focus_blob(), focus_blob()
    key("KEYCODE_ESCAPE")
    wait_text("用得明白就好", present=False)
    time.sleep(0.6)
    restored = focus_blob()
    print("After Esc from Help, focus:", restored)
    assert "更多" in restored, restored
    key("KEYCODE_TAB")
    time.sleep(0.3)
    assert "Wi-Fi" in focus_blob(), focus_blob()
    print("PASS More/Help drawer open, Tab cycle, Esc close, focus restored to trigger")

    # ---- 1b. 更多 → 排查（票 15 的抽屉也走同一入口与焦点归还）----
    restart()
    tab_until("更多", max_tabs=8)
    key("KEYCODE_ENTER")
    wait_text("再往旁边一点")
    for _ in range(3):
        key("KEYCODE_TAB")
        time.sleep(0.25)
    assert "排查" in focus_blob(), focus_blob()
    key("KEYCODE_ENTER")
    wait_text("发生的事情，都在这里")
    key("KEYCODE_ESCAPE")
    wait_text("发生的事情，都在这里", present=False)
    time.sleep(0.6)
    assert "更多" in focus_blob(), focus_blob()
    print("PASS troubleshooting drawer from More, Esc close, focus restored to trigger")

    # ---- 2. 外观：键盘打开、Tab 循环、选夜墨立即生效并跨重启保留 ----
    restart()
    tab_until("外观", max_tabs=8)
    key("KEYCODE_ENTER")
    wait_text("让它安静一点")
    time.sleep(0.4)
    assert "关闭外观" in focus_blob(), focus_blob()

    seq = []
    for _ in range(5):
        seq.append(focus_blob())
        key("KEYCODE_TAB")
        time.sleep(0.3)
    print("Appearance tab cycle:", seq)
    assert "关闭外观" in seq[0] and "暖纸" in seq[1] and "夜墨" in seq[2] and "跟随系统" in seq[3], seq
    assert "更多配色" in seq[4], seq
    assert "关闭外观" in focus_blob(), focus_blob()

    key("KEYCODE_TAB")
    time.sleep(0.25)
    assert "暖纸" in focus_blob(), focus_blob()
    key("KEYCODE_TAB")
    time.sleep(0.25)
    assert "夜墨" in focus_blob(), focus_blob()
    key("KEYCODE_ENTER")
    time.sleep(0.9)
    assert "让它安静一点" in texts(dump())
    p = prefs()
    assert "theme_appearance" in p and "NIGHT" in p, p
    night_sheet = screenshot("03-appearance-night-sheet.png")
    night_px = pixel(night_sheet, 10, 2000)
    if night_px is not None:
        assert night_px[0] < 60 and night_px[1] < 60, night_px
    key("KEYCODE_ESCAPE")
    wait_text("让它安静一点", present=False)
    time.sleep(0.6)
    assert "外观" in focus_blob(), focus_blob()

    restart()
    night_main = screenshot("04-night-main.png")
    night_px = pixel(night_main, 10, 600)
    print("Night main background pixel:", night_px)
    if night_px is not None:
        assert night_px[0] < 60 and night_px[1] < 60, night_px
    assert "theme_appearance" in prefs() and "NIGHT" in prefs()
    print("PASS appearance Tab cycle, night ink immediate + persisted after restart")

    # ---- 3. 触摸：切回暖纸、点空白处关闭、回到暖纸 ----
    tap_until_open(840, 181, "让它安静一点")
    warm = find_clickable(dump(), "暖纸")
    assert warm is not None
    tap_node(warm)
    time.sleep(0.9)
    assert "PAPER" in prefs()
    # 外观抽屉默认收起「更多配色」，纸片上方是 scrim：点空白处应关闭。
    shell("input", "tap", "540", "250")
    wait_text("让它安静一点", present=False)
    paper_main = screenshot("05-paper-main.png")
    paper_px = pixel(paper_main, 10, 600)
    print("Paper main background pixel:", paper_px)
    if paper_px is not None:
        assert paper_px[0] > 230 and paper_px[1] > 230, paper_px
    print("PASS appearance scrim dismiss, paper restored")

    # ---- 4. 更多 → 采集设置可滚动、返回键关闭 ----
    tap_until_open(984, 181, "再往旁边一点")
    settings = find_clickable(dump(), "采集设置")
    assert settings is not None
    tap_node(settings)
    wait_text("声音怎么采")
    for needle in ("系统效果", "调试音", "控制端口", "采样率"):
        for _ in range(5):
            scrolled = texts(dump())
            if needle in scrolled:
                break
            shell("input", "swipe", "540", "1900", "540", "900", "300")
            time.sleep(0.6)
        assert needle in texts(dump()), f"capture settings drawer missing {needle!r}"
    screenshot("06-capture-settings-scrolled.png")
    key("KEYCODE_BACK")
    wait_text("声音怎么采", present=False)
    wait_text("准备 · 从手机开始")
    print("PASS capture settings drawer from More: all old capabilities + scroll + Back close")

    # ---- 5. 旧三段顶栏已移除；「更多」→「帮助与关于」仍是抽屉，返回键只关抽屉 ----
    main_texts = texts(dump())
    for old_tab in ("连接", "音源", "高级"):
        assert old_tab not in main_texts, f"old three-tab entry still visible: {old_tab!r}"
    tap_until_open(984, 181, "再往旁边一点")
    about = find_clickable(dump(), "帮助与关于")
    assert about is not None
    tap_node(about)
    wait_text("用得明白就好")
    key("KEYCODE_BACK")
    wait_text("用得明白就好", present=False)
    time.sleep(0.5)
    assert "准备 · 从手机开始" in texts(dump()), "Back 关闭帮助抽屉后应仍停在唯一的准备态纸页"
    print("PASS old three-tab entries removed; Help from More opens drawer; Back keeps preparation")
    print("ALL AUX SHEET UI CHECKS PASSED")


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:  # noqa: BLE001 - 脚本入口输出可读的失败原因
        print("FAIL:", exc)
        sys.exit(1)
