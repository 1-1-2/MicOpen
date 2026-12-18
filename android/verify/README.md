# Android 验证入口

| 层级 | 入口 | 能验证的内容 |
|---|---|---|
| JVM 协议模块 | `cd android && ./gradlew :core:test` | 帧、包化、会话与看门狗行为 |
| JNI 接线 | `bash android/verify/jni_smoketest/run.sh` | JNI 符号、参数及错误路径；使用替身 Opus |
| 工具离线自测 | `python3 android/verify/integration/pc_client.py --self-test` | 包解析与断言工具 |
| 真实 app 闭环 | [联调工具](integration/README.md) | TCP 会话、UDP 媒体、停止和重连 |
| APK 与界面 | `ci.yml`（verify-android） | 构建、模拟器与 UI 控件 |
| 04 辅助抽屉设备冒烟 | `ADB_SERIAL=<序列号> python3 verify/aux_sheets_ui.py` | 已安装 debug APK 的真机/模拟器：更多 / 外观 / 帮助 / 采集设置抽屉的键盘 Tab 循环、Esc / 空白处 / 返回关闭、关闭后焦点回到触发入口，暖纸 / 夜墨立即生效并跨重启保留；不点「开始采集」，不碰网络设置 |
| 04 外观 / 系统字号 / 可访问性真机验收 | `ADB_SERIAL=<序列号> python3 verify/appearance_a11y_ui.py` | 已安装 debug APK 的真机（360dp 竖屏）：临时把系统字号调到 130%、动画缩放 0，验证顶栏文字实际放大、准备/发射态无横向溢出、关键标签不拆词/不截断、焦点边界像素、方向键方式切换、滑杆/开关键盘操作与读屏语义、停止确认；再验证暖纸/夜墨/跟随系统在准备与发射态的纸色（跟随系统含系统深色），结束后恢复系统字号/动画/深色设置与 App 偏好。不改网络设置、不碰 WLAN/蓝牙/USB/直连 |

命令以仓库根目录为起点。JNI 替身测试不能证明真实编码质量；模拟器不能替代物理手机的麦克风、系统音效和后台保活验证。已执行结果见[验证报告](../../docs/verification/windows-e2e-report.md)。
