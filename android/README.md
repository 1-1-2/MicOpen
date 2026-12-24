# Android 采集端

Android 端负责音频采集、Opus 编码和向 Windows 接收端发送音频，界面使用 Kotlin 与 Compose。当前支持四种连接方式（Wi-Fi、无线直连、蓝牙、USB）、音源与输入设备选择、推流音量、系统音效、链路调试音和运行日志。

## 构建

在仓库根目录准备 Opus 源码，再进入本目录构建：

```bash
bash .github/scripts/fetch-opus.sh
cd android
./gradlew :core:test :app:testDebugUnitTest :app:assembleDebug :app:assembleRelease
```

Windows 上准备 Opus 源码后使用 `gradlew.bat`。工具链版本见 [构建说明](../docs/BUILD.md)，逐步上手见 [从源码跑通](../docs/STEP-BY-STEP.md)。

## 模块

| 路径 | 职责 |
|---|---|
| `app/` | 采集前台服务、Compose 界面、JNI 与本地设置 |
| `core/` | 不依赖 Android 的帧编解码、包化及会话控制 |
| `verify/` | JNI 接线检查与协议闭环工具 |

## 使用说明

安装 APK 后打开应用，授予麦克风权限（附近 Wi-Fi、蓝牙等连接方式按系统提示授予对应权限）。界面先选连接方式，再点「开始采集」启动服务：

- **Wi-Fi**：手机显示局域网 IP 与控制端口（默认 `8125`），等待电脑连接。换方式前先停止服务。
- **无线直连**：应用作为组主（GO）建组并显示「等待电脑」页面，展示**实际组名、口令与实际建组频段**。应用优先请求在 **2.4GHz** 建组；若系统回退到与手机 Wi-Fi 相同的频段且处于 5GHz，页面会给出网卡频段匹配提示。电脑可通过 WPS 免口令加入，或用手机显示的组名和口令加入。
  - 电脑连上并开始推流后，手机会自动**停止组主周期性搜索发现**，减少周期性离信道扫描带来的音频卡顿；连接结束后恢复。
  - 若遇到组主/驱动状态异常，页面会给出可操作的恢复提示；极端残留时可回到准备页重新开始采集。
- **蓝牙 / USB**：蓝牙需在系统中与电脑配对并按提示授权；USB 使用本机回环经 ADB 转发，仅监听 `127.0.0.1`。

「调试音」会数字合成 **440 Hz** 测试音直接送入 Opus 编码链路，用来检查传输和电脑端接收解码，与 APK 的 debug/release 构建类型无关。测试链路时它能帮助区分“手机麦克风没收到声”还是“传输/电脑输出问题”。系统音效（降噪、回声消除、自动增益）以手机硬件和 ROM 实际支持为准，不可用项会如实提示；切换采集参数可能短暂中断音频。

## 运行日志

「排查」与运行日志区域提供进程内日志查看、长按节选与「复制」按钮：

- 日志包含服务状态、音频与传输错误、无线直连组网与配对结果，不采集音频内容或配对 PIN。
- 最多保留最近约 300 条、64 Ki 字符，进程退出后不保留；「暂停」期间复制的是当前固定快照，清除会同时清空后台缓冲与暂停显示。

## 签名与 Release 构建

Android 包位于 `app/build/outputs/apk/debug/` 与 `app/build/outputs/apk/release/`。release 开启 R8 代码压缩和资源裁剪（`shrinkResources`），`debuggable=false`。

未提供签名环境时 `assembleRelease` 生成**未签名 APK，不能直接安装**。本机可通过以下环境变量配置分发签名：

- `MICLINK_ANDROID_KEYSTORE`（密钥库文件路径）
- `MICLINK_ANDROID_STORE_PASSWORD`
- `MICLINK_ANDROID_KEY_ALIAS`
- `MICLINK_ANDROID_KEY_PASSWORD`

CI 测试构建显式使用 `-PmiclinkTestSigning=true` 的测试签名，不持有正式分发私钥；调试签名和测试签名均不能替代正式分发身份。多设备覆盖安装请保持同一签名证书。

## 离线验证

```bash
python3 android/verify/integration/pc_client.py --self-test
```

协议字段见 [通信协议](../docs/protocol/womic-wifi-protocol-v1.md)，联调工具用法见 [联调说明](verify/integration/README.md)。
