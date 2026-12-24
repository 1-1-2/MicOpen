<div align="center">

# 🎙️ MicLink Open

**把 Android 手机变成 Windows 电脑的无线麦克风。**

手机收音，电脑开麦；四种接法，听得明白，也查得明白。

**简体中文** · [English](README.en.md)

</div>

MicLink Open 是一套独立维护的开源客户端：Android 端负责收音和 Opus 编码，Windows 端负责接收、解码并写入电脑上的 **WO Mic 虚拟麦克风**。本项目与 WO Mic 官方无隶属关系，虚拟声卡驱动仍由 WO Mic 提供方维护并按其自身条款授权。

```text
Android 手机（MicLink 采集端）
  ├─ Wi-Fi / 手机热点（局域网 IP）
  ├─ 无线直连（Wi-Fi Direct，手机建组、电脑加入，支持 WPS 免口令）
  ├─ 蓝牙（系统配对后走 RFCOMM）
  └─ USB 数据线（ADB 转发）
        ▼
Windows 电脑（womic.exe）
  ├─ 解码 / 平滑抖动缓冲 → WO Mic 虚拟麦克风（供会议、录音软件使用）
  └─ 本机监听旁路（默认关闭，可独立选输出设备、音量与啸叫/AEC 处理）
```

## 它能做什么、不能做什么

- **四种连接方式**：Wi-Fi（含手机热点）、无线直连、蓝牙、USB，两端统一使用同一套会话状态与控制协议。
- **免口令无线直连**：支持 WPS 免口令配对，也可以用手机页面显示的组名和口令手动加入。
- **声音可调、可听、可查**：本地增益、本地静音、输入电平与丢包统计；本机监听旁路与虚拟麦彼此独立；Windows 一键复制诊断摘要，Android 进程内运行日志可复制。
- **边界说明**：USB / 蓝牙使用 MicLink 自有流式扩展，需配套使用本项目两端；电脑建组让手机加入的方向受 Windows 系统配对机制限制，不作为日常主推方式；SpeexDSP AEC 为实验性模块，效果取决于设备和房间。

## 🚀 三步开始用

### 1. 在电脑上准备好 WO Mic 驱动

本客户端通过 WO Mic 虚拟声卡把声音交给 Windows 的会议和录音软件，电脑上需要先安装兼容的驱动（已验证基线为 2022 版 `2.1.0.0`）。公开源码仓库不携带第三方商业驱动文件，你可以选择下面任一种方式获取并安装：

- **方式一：用官方安装程序安装（普通用户推荐）**
  从 [WO Mic 官方页面](https://wolicheng.com/womic/) 下载 Windows 官方客户端安装程序，按官方向导安装其中的虚拟麦克风驱动。若安装向导提示重启，按提示完成。安装好后直接运行 `womic.exe`，不需要再运行驱动管理工具。
- **方式二：自备驱动文件放到指定目录后安装**
  如果你已经从官方渠道取得了驱动三件套（`.inf`、`.sys`、`.cat`；x64 对应 `womic_1.*`，32 位对应 `womic.*`，ARM64 对应 `womic_2.*`，三者须同版本配套），把它们放到 **客户端所在目录下的 `driver/` 文件夹**（也可放在你自选的目录），然后在管理员终端运行：

  ```text
  womic-drvinst.exe /driver-pack "<驱动目录>" /install
  ```

  也可以用主程序转发安装（会自动申请一次 UAC 管理员授权）：

  ```text
  womic.exe --driver-pack "<驱动目录>" --install-driver
  ```

  如果使用的 `womic-drvinst.exe` 构建时已内嵌驱动包，直接以管理员身份运行 `womic-drvinst.exe /install`（或无参双击后按菜单选 `1` 安装）即可。公开源码干净检出构建出的安装器默认是空包，空包模式下请用 `/driver-pack` 指定自备驱动目录。

### 2. 在手机安装 MicLink 采集端

Android 要求 **Android 8.0（API 26）及以上**。安装 APK 后打开应用，授予麦克风权限（使用附近 Wi-Fi、蓝牙等连接方式时按系统提示授予对应权限）。

### 3. 选一种方式连起来

连接通用顺序：**手机先选方式并启动等待 → 电脑再连接**。更换方式前先在手机停止服务。

| 连接方式 | 手机端操作 | Windows 端操作 |
|---|---|---|
| 📶 **Wi-Fi / 手机热点** | 手机与电脑连同一路由器，或电脑连接手机热点；在应用选择「Wi-Fi」，点「开始采集」，记下页面显示的 IP 和端口（默认 `8125`）。 | 顶部选「Wi-Fi」，填手机 IP 和端口，点「连接」。 |
| 📡 **无线直连（WPS 免口令，推荐）** | 选择「无线直连」，点「开始采集」，手机建组后停在「等待电脑」页面。 | 顶部选「无线直连」，点 **「WPS 配对（免口令）」**，在窗口中点选你的手机，并在手机上点「连接」确认。 |
| 📡 **无线直连（口令备用）** | 保持在「等待电脑」页面，查看组名、口令和频段提示。 | 顶部选「无线直连」，展开「使用组名与口令加入（备用）」，填组名、口令并选对加入用的无线网卡后点加入。 |
| 🔵 **蓝牙** | 先在系统蓝牙设置中与电脑配对，应用内选「蓝牙」并启动，按需授予附近设备权限。 | 顶部选「蓝牙」，选择已配对的手机连接。 |
| 🔌 **USB** | 开启 USB 调试并连接电脑，授权这台电脑的调试请求；应用内选「USB」并启动。 | 电脑准备好 Google Platform-Tools 的 `adb.exe`（在 `PATH` 中，或与 `womic.exe` 同目录），顶部选「USB」连接。 |

> [!TIP]
> **无线直连小贴士**：无线直连使用 **2.4GHz 网卡** 加入最稳妥（电脑需有一块支持 Wi-Fi Direct 的 2.4GHz 无线网卡，手机热点/家用 Wi-Fi 仍可照常联网）。手机页面会显示实际建组频段并给出匹配提示；电脑连上推流后，手机会自动停止组主周期性发现，减少周期性离信道卡顿。

连接成功后，在 Windows 的会议软件、录音机或 OBS 里把麦克风选成 **WO Mic**，就能收到手机声音了。

## 🎚️ 使用与调节说明

- **本地静音与增益**：Windows 的「本地静音」会同时拦住虚拟麦输出和本机监听（手机仍在发送，界面电平照常显示）；本地增益同时作用于两路。
- **缓冲档位**：可选 `26 / 60 / 120 ms`，默认 **120 ms**（更抗网络突发，手机在 Wi-Fi 下语音更稳）。接收端先用本机抖动队列吸收网络突发，再按平滑节奏写入驱动；`26` 低延迟档驱动环容量按最小安全值约 43ms 设置，端到端延迟差异有限。
- **本机监听**：主界面「本机监听」开关或「打开监听实验室」可开启，默认跟随 Windows 默认输出设备（也可指定耳机/音箱；指定设备失效时不会偷偷改播其他扬声器），支持独立监听音量、原声切换、Ring Out 自动啸叫抑制与 SpeexDSP AEC（实验）。监听处理只作用于本地副本，不会写回虚拟麦；监听供流独立于虚拟麦是否被其它软件拉取，但本地静音和本地增益同样生效。
- **排障与日志**：遇到问题先打开主界面「排查」或「复制诊断」，或查看 [故障排查指南](docs/TROUBLESHOOTING.md)。驱动满缓冲且暂无软件拉流时出现的状态提示如何解读，也在指南里说明。

## 📦 产物目录与脚本角色

| 目录 / 文件 | 角色 |
|---|---|
| `android/` | Android 采集端（Kotlin / Compose、Opus JNI、单元测试与联调验证脚本） |
| `client/` | Windows 接收端（原生 C/C++ GUI、Opus 解码、驱动与监听管理、`miclink-direct.dll` 直连适配器） |
| `client/direct/` | Windows Wi-Fi Direct 模块源码与测试（C++/WinRT） |
| `client/monitor/` | 监听模块说明、测试组合许可与宿主/DSP 测试 |
| `client/tools/` | 客户端构建、驱动打包、PE 契约检查与架构回归验证脚本 |
| `docs/` | 使用指南、构建说明、排障指南、协议/驱动技术规格与开发过程文档 |
| `site/` | 项目介绍网页与界面示意截图（截图中的地址与设备名为演示数据） |
| `tools/` | 仓库辅助工具（如受限网络下的 Git Data API 推送工具） |
| `.github/` | CI 构建、测试与验证工作流及脚本 |

## 📚 文档导航

| 你想做的事 | 从这里读 |
|---|---|
| 完整使用说明与四种连接准备 | [连接与使用指南](docs/TRANSPORTS.md) · [无线直连说明](docs/WIFI-DIRECT.md) |
| 遇到问题怎么查 | [故障排查指南](docs/TROUBLESHOOTING.md) · [Windows 接收端](client/README.md) |
| 监听实验室与啸叫抑制/AEC | [监听实验室说明](client/monitor/README.md) |
| 手机采集、音效与日志 | [Android 采集端](android/README.md) |
| 自己编译两端、配置签名与自备驱动 | [构建说明](docs/BUILD.md) · [从源码跑通](docs/STEP-BY-STEP.md) |
| 看懂通信与驱动接口 | [通信协议](docs/protocol/womic-wifi-protocol-v1.md) · [驱动白皮书](docs/protocol/driver-whitepaper.md) |
| 文档总地图与开发/验收过程记录 | [工程文档地图](docs/README.md) · [交互与行为基线](docs/development/UI-UX-INTERACTION-BASELINE.md) |

## 🛠️ 自行构建（简版）

- **Android**：JDK 17、Android SDK `37.0`、NDK、CMake `3.22.1`；先运行 `bash .github/scripts/fetch-opus.sh` 准备 Opus 源码，再在 `android/` 执行 `./gradlew :core:test :app:testDebugUnitTest :app:assembleDebug :app:assembleRelease`（Windows 用 `gradlew.bat`）。
- **Windows x64**：标准交叉构建使用 Linux / WSL2 的 MinGW-w64 POSIX 工具链（`bash client/tools/build_opus.sh && bash client/build.sh && bash client/monitor/build.sh`）；Windows 本地也支持便携 Zig 验证构建（`powershell -ExecutionPolicy Bypass -File client/tools/verify_architecture.ps1`）和 Visual Studio 构建无线直连模块（`client/direct/build.ps1`）。

完整工具链版本、驱动内嵌参数、便携工具链与签名变量说明见 [构建说明](docs/BUILD.md)。

> [!IMPORTANT]
> **关于 Windows SmartScreen 提示**
> 未购买商业代码签名证书的 Windows 可执行文件可能触发「Windows 已保护你的电脑」信誉提示。信誉提示不等于确认恶意软件，开源也不是安全保证。请核对下载来源与 SHA-256 校验文件，按需审查源码或自行构建；本项目不要求关闭 Windows 安全防护。

## 🤝 致谢与许可

感谢 **WO Mic / Wolicheng Tech**（虚拟麦克风驱动）、**Xiph.Org Opus 与 SpeexDSP**、**Dusk Audio Ring Out**（啸叫检测与陷波核心）。

MicLink Open 自有代码以 [MIT](LICENSE) 授权；第三方组件保留各自许可。**包含 Ring Out 的监听组合按 GPL-3.0-or-later 分发**，再分发 Windows 包时请保留对应的许可、SpeexDSP 源码与本项目对应源码归档，要求见 [组合许可](client/monitor/TEST-LICENSE.md) 与 [第三方说明](NOTICE.md)。WO Mic 驱动为独立的第三方商业软件，构建与安装工具支持使用自备官方驱动，不代表获得其再分发授权。
