# Windows 接收端

`womic.exe` 接收 Android 端发送的音频，解码并平滑后写入电脑上的 WO Mic 虚拟麦克风。界面提供四种连接方式（Wi-Fi、无线直连、蓝牙、USB）、输入增益、本地静音、本机监听、自动重连、驱动状态查询和「复制诊断」排查功能。

驱动管理工具 `womic-drvinst.exe` 与应用分别构建，放在同一目录即可由主程序自动调用。监听输出设备选择、音量与啸叫抑制/AEC 的详细说明见 [监听实验室](monitor/README.md)。

## 使用与驱动准备

### 驱动获取方式

Windows 端依赖 WO Mic 虚拟声卡驱动（验证基线为 2022 版 `2.1.0.0`）。公开源码仓库不包含第三方驱动二进制，你可以任选一种方式准备驱动：

1. **用官方安装程序安装（推荐）**：从 [WO Mic 官网](https://wolicheng.com/womic/) 下载官方 Windows 客户端安装程序，按向导安装虚拟声卡驱动（必要时按提示重启）。已用官方安装器装好驱动的电脑直接运行 `womic.exe` 即可。
2. **自备驱动放到指定目录后用安装器安装**：将从官方渠道取得的同版本、同架构三件套（`.inf`、`.sys`、`.cat`，例如 x64 的 `womic_1.inf` / `womic_1.sys` / `womic_1.cat`）放到 **`womic.exe` 同目录下的 `driver/` 子文件夹**（或任意自选路径），在管理员终端执行：

   ```text
   womic-drvinst.exe /driver-pack "<驱动目录>" /install
   ```

   也可通过主程序转发（自动申请一次 UAC 提权）：

   ```text
   womic.exe --driver-pack "<驱动目录>" --install-driver
   ```

   - 若安装器本身在构建时已内嵌驱动包，直接管理员运行 `womic-drvinst.exe /install` 即可（无参运行进入交互菜单，选 `1` 安装、`2` 卸载）。
   - 公开源码干净检出构建出的安装器是空包（内置驱动数为 0），必须配合 `/driver-pack` 或先用 `pack_driver.py` 打包自备驱动目录再构建。构建期目录参数和环境变量说明见 [构建说明](../docs/BUILD.md#自备驱动目录)。

### 图形界面连接流程

1. 完整解压客户端目录（保留 `womic.exe`、`womic-drvinst.exe`、`miclink-direct.dll`、`miclink-ringout.dll`、`miclink-speex.dll` 在同一目录），运行 `womic.exe`。
2. 手机先选好连接方式并启动等待。
3. Windows 顶部选择对应方式：
   - **Wi-Fi**：填手机 IP 与控制端口（默认 `8125`），点「连接」。
   - **无线直连**：优先点 **「WPS 配对（免口令）」** 并在弹出的选机窗口点选手机，手机弹出邀请时点「连接」确认；也可展开 **「使用组名与口令加入（备用）」**，填入手机页面显示的组名与口令并选择电脑加入用的无线网卡（优先 2.4GHz 网卡）。
   - **蓝牙**：先在 Windows 系统蓝牙设置中与手机配对，再在本程序中选择该手机连接。
   - **USB**：先完成手机 USB 调试授权，并把 `adb.exe` 及配套 DLL 放到 PATH 或 `womic.exe` 同目录，再点连接。
4. 在会议或录音软件中把麦克风选成 **WO Mic**。

### 命令行用法

`--help` 与界面内「命令行使用说明书」共用同一份帮助文本：

```text
womic.exe [--host <IP|主机名>] [--port <1..65535>] [--media-port <1..65535>]
          [--rate 48000|16000|8000] [--buffer 26|60|120] [--gain 0..200]
          [--connect] [--no-gui] [--status]
          [--install-driver] [--uninstall-driver] [--driver-pack <dir>]
          [--theme dark|light] [--help] [--version]
womic.exe <IP> [port]                 # 位置参数简写
```

常用选项：

| 选项 | 说明 |
|---|---|
| `--transport wifi\|direct\|bluetooth\|usb` | 连接方式；`wifi` 含手机热点（`hotspot` 为兼容别名）；`direct` 为无线直连（手机建组、电脑加入） |
| `--host <IP>` / `--port <n>` | 手机地址与控制端口（默认 `8125`）；`--connect` 时 Wi-Fi 需要地址 |
| `--media-port <n>` | 固定 UDP 媒体端口，默认由系统随机分配；跨网段或预配防火墙时需要，端口被占用时直接报错 |
| `--rate 48000\|16000\|8000` | 向手机请求的采样率（默认 48000）；灌给驱动的 PCM 恒为 48000 Hz |
| `--buffer 26\|60\|120` | 缓冲档位，默认 **120 ms**（更抗抖动）；内部经用户态队列平滑后匀速写入驱动，避免半帧截断与欠载破音 |
| `--feed write\|ioctl` | 驱动写入方式：默认 **`write`**（`WriteFile` 按实际写入字节数记账背压）；`ioctl` 仅作旧接口兼容 |
| `--gain 0..200` | 本地增益百分比，默认 `100` |
| `--connect` / `--no-gui` | 启动即连接 / 不显示窗口运行（脚本与测试用） |
| `--status` | 打印驱动状态、版本与解码器来源后退出（驱动未就绪退出码为 3） |
| `--install-driver` / `--uninstall-driver` | 转调同目录 `womic-drvinst.exe` 安装/卸载（自动申请一次 UAC） |
| `--driver-pack <dir>` | 指定外置驱动三件套目录，代替安装器内置包 |

退出码：`0` 成功，`1` 参数错误，`2` 连接失败，`3` 驱动未就绪，`4` 驱动安装/卸载失败。

## 音频与监听行为

- **抖动与背压**：收到的 Opus 帧解码后先进入用户态抖动队列，由独立线程按高精度时钟平滑产出。用 `WriteFile` 写入时以实际接受的字节数记账，驱动环满返回 `got=0` 属于正常背压，不会当成错误，也不会触发重握手或丢掉半帧。
- **无人拉取虚拟麦时的状态**：当没有任何会议/录音软件从 `WO Mic` 读取声音时，驱动缓冲约 120ms 即被填满并停止接受新数据，主界面「输出状态」可能显示未在写入。这是驱动背压下的正常待命现象；一旦会议或录音软件选择 `WO Mic` 开始收音，写入会自动恢复。
- **本地静音与增益**：本地静音同时作用于虚拟麦与监听输出；界面电平表仍显示输入信号强弱，方便区分“手机没声”与“电脑输出被静音”。
- **本机监听**：走独立平滑队列，不依赖虚拟麦是否有人在拉流。监听处理只改本地副本，不写回虚拟麦。

## 驱动管理（`womic-drvinst.exe`）

```text
womic-drvinst.exe                      # 交互菜单（1 安装、2 卸载等）
womic-drvinst.exe /status              # 查询驱动状态（只读）
womic-drvinst.exe /install             # 用内置驱动包安装/修复（需提权）
womic-drvinst.exe /driver-pack <目录> /install   # 用指定目录三件套安装
womic-drvinst.exe /uninstall           # 卸载驱动
```

安装器声明了 `requireAdministrator` 清单，双击会自动申请 UAC 管理员授权。

## 构建

推荐使用 Linux / WSL2 的 MinGW-w64 POSIX 交叉工具链，或 Windows 下的便携 Zig 验证脚本与 Visual Studio 直连模块构建。完整命令见 [构建说明](../docs/BUILD.md) 与 [从源码跑通](../docs/STEP-BY-STEP.md)。

包含 Ring Out 的监听组合按 GPL-3.0-or-later 分发，再分发时须保留许可、SpeexDSP 源码与本项目对应源码，详见 [TEST-LICENSE.md](monitor/TEST-LICENSE.md)。

## 排查

- 遇到 WPS 配对报错、连上无声、监听不出声或破音，先看 [故障排查指南](../docs/TROUBLESHOOTING.md)。
- 找不到安装器：确认 `womic-drvinst.exe` 与 `womic.exe` 在同一目录。
- 空包安装器提示未内置驱动：这是预期行为，使用 `/driver-pack` 指定自备官方驱动目录，或先通过 WO Mic 官方安装程序装驱动。
- 退出后仍看到 ADB：程序只回收自己启动的 ADB 子进程，启动前已有的共享 ADB 服务会被保留，不会全局执行 `kill-server`。
