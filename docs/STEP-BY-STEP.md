# 从源码跑通 MicLink Open

本指南按「检出源码 → 构建两端 → 准备驱动 → 连接验证」走一遍项目主链路。文中路径均相对于仓库根目录。

## 1. 检出源码

```bash
git clone https://github.com/1-1-2/MicOpen.git miclink-open
cd miclink-open
```

项目分为 Android 采集端（`android/`）和 Windows 接收端（`client/`）。可以只构建其中一端；端到端连接验证需要两端都可用。

## 2. 构建 Android APK

准备完整 JDK 17、Android SDK `37.0`、NDK `28.2.13676358` 和 CMake `3.22.1`。先获取仓库未内置的 Opus 源码，再运行单测和 APK 构建：

```bash
bash .github/scripts/fetch-opus.sh
cd android
./gradlew :core:test :app:testDebugUnitTest :app:assembleDebug
```

开发调试用 APK 默认输出到 `android/app/build/outputs/apk/debug/app-debug.apk`，安装到已开启 USB 调试的手机：

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

正式发布用 R8 release 需配置自己的固定签名环境变量（见 [构建说明](BUILD.md)）；未配置时 `assembleRelease` 生成未签名 APK。`cd ..` 返回仓库根目录后继续。

## 3. 构建 Windows 客户端

### Linux / WSL2 交叉编译（标准路线）

安装 MinGW-w64 GCC/G++ POSIX 工具链与依赖（Ubuntu 24.04），然后从仓库根目录执行：

```bash
sudo apt-get update
sudo apt-get install -y gcc-mingw-w64-x86-64-posix g++-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 python3 p7zip-full curl make
export CC=x86_64-w64-mingw32-gcc-posix
export CXX=x86_64-w64-mingw32-g++-posix
bash client/tools/build_opus.sh
bash client/build.sh
bash client/monitor/build.sh
```

产物在 `client/build/`：`womic.exe`（主程序，静态链接 Opus）、`womic-drvinst.exe`（驱动管理工具）以及 `miclink-ringout.dll`、`miclink-speex.dll`（监听处理模块）和许可材料。

### Windows 原生构建补充

- **主程序与回归验证（便携 Zig）**：Windows 下可使用便携 Zig 运行 `powershell -ExecutionPolicy Bypass -File client/tools/verify_architecture.ps1`。脚本会按完整源清单重编 `womic.exe`、检查 PE 子系统与导入契约，并运行离线架构与界面模型测试。`client/build.bat` 未同步当前监听模块依赖，不作为完整构建入口。
- **无线直连模块（必需用于 WPS / 无线直连）**：在 Windows 安装 Visual Studio C++ 桌面开发工具和 Windows 10/11 SDK，执行 `powershell -ExecutionPolicy Bypass -File client/direct/build.ps1` 生成 `miclink-direct.dll` 到 `client/build/`。

## 4. 准备虚拟声卡驱动

公开源码不含 WO Mic 驱动二进制。任选一种方式准备（完整说明见 [驱动获取方式](BUILD.md#自备驱动目录)）：

1. **官方安装程序**：运行 WO Mic 官方安装程序安装 2022 基线驱动。
2. **自备驱动目录**：将同版本、同架构配套的 `womic.inf/.sys/.cat`、`womic_1.*`、`womic_2.*` 放在驱动目录中，执行：

   ```text
   womic-drvinst.exe /driver-pack "<驱动目录>" /install
   ```

## 5. 连接并验证链路

1. **Wi-Fi 快速测试**：手机与电脑接同一局域网，手机选「Wi-Fi」点「开始采集」，电脑选「Wi-Fi」填手机 IP 点「连接」。
2. **无线直连测试**：手机选「无线直连」启动等待，电脑选「无线直连」点「WPS 配对（免口令）」选手机，手机点「连接」确认。
3. 电脑状态显示「正在接收」，在会议/录音软件中选择 `WO Mic` 能听到声音即成功。若怀疑手机麦克风收音问题，可在手机上打开「调试音」发送 440 Hz 纯音检查链路（测试后关闭即可）。

## 6. 离线自动化验证

不需要真实手机或麦克风的回归测试：

```bash
bash .github/scripts/tests/run-tests.sh
python3 android/verify/integration/pc_client.py --self-test
python3 android/verify/integration/test_pc_client.py
```

在 `android/` 下运行 `./gradlew :core:test :app:testDebugUnitTest` 可执行 Android 协议与状态单测；Windows 端 `client/tools/verify_architecture.ps1` 执行架构、UI 模型、字体、流协议回放与端口检查。监听宿主无声测试可设环境变量 `MICLINK_MONITOR_SKIP_LIVE_RENDER=1` 后运行 `client/build/test_monitor_host.exe`（跳过打开默认物理播放端点）。

构建产物与临时测试输出（`client/build/`、`android/app/build/`、`probe-results/` 等）都在 `.gitignore` 中，不应提交。工具链参数与签名细节见 [构建说明](BUILD.md)。
