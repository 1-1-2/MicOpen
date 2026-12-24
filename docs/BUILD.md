# 构建说明

本页说明工具链版本、构建命令、驱动内嵌参数与签名变量。首次从源码跑通请先按 [从源码跑通](STEP-BY-STEP.md) 操作。

## Android

| 组件 | 当前配置 |
|---|---|
| JDK | 完整 JDK 17（需同时提供 `java` 和 `javac`） |
| Gradle / AGP | 9.3.1 / 见 `android/gradle/libs.versions.toml` |
| Kotlin | 见 `android/gradle/libs.versions.toml`（含 Compose 编译器插件） |
| Android API | compileSdk 37.0（显式 minor=0），minSdk 26，targetSdk 37 |
| NDK | 28.2.13676358 |
| CMake | 3.22.1 |
| Opus | 构建前获取源码到 `android/app/src/main/cpp/opus/`，仓库不内置 |

通过环境变量 `ANDROID_HOME` 或 `ANDROID_SDK_ROOT` 指定本机 SDK（不提交 `local.properties` 也能用环境变量构建）。平台组件按 `platforms;android-37.0` 安装：

```bash
sdkmanager "platforms;android-37.0" "build-tools;36.0.0" "cmake;3.22.1" "ndk;28.2.13676358"
```

构建与测试（Linux/macOS 用 `./gradlew`，Windows 用 `gradlew.bat`）：

```bash
bash .github/scripts/fetch-opus.sh
cd android
./gradlew :core:test :app:testDebugUnitTest :app:assembleDebug :app:assembleRelease
```

ABI 默认包含 `arm64-v8a`、`armeabi-v7a`、`x86_64` 三种。模拟器验证可用 `-PwomicAbis=x86_64` 收窄 ABI 加快构建。

**签名**：release 默认开启 R8 与资源裁剪且 `debuggable=false`。未设置签名环境变量时 `assembleRelease` 生成未签名包。本机通过 `MICLINK_ANDROID_KEYSTORE`、`MICLINK_ANDROID_STORE_PASSWORD`、`MICLINK_ANDROID_KEY_ALIAS`、`MICLINK_ANDROID_KEY_PASSWORD` 注入分发签名；CI 测试构建用 `-PmiclinkTestSigning=true`（测试签名，不持有正式分发私钥）。

## Windows x64

### 标准交叉构建（Linux / WSL2 MinGW-w64 POSIX）

```bash
sudo apt-get update
sudo apt-get install -y gcc-mingw-w64-x86-64-posix g++-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 python3 p7zip-full curl make

# 从仓库根目录执行，明确使用 POSIX 工具链
export CC=x86_64-w64-mingw32-gcc-posix
export CXX=x86_64-w64-mingw32-g++-posix
bash client/tools/build_opus.sh
bash client/build.sh
bash client/monitor/build.sh
```

`client/build.sh` 会先调用 `tools/pack_driver.py` 尝试打包自备驱动；找不到驱动目录时自动生成 16 字节合法空包（`count=0`）继续构建。输出位于 `client/build/`：

- `womic.exe`：主程序（静态链接 Opus；构建脚本检查应用体积预算、导入表与 PE 子系统）；
- `womic-drvinst.exe`：驱动安装器（声明 `requireAdministrator`）；
- `miclink-ringout.dll`、`miclink-speex.dll`：监听处理模块（附许可与 `speexdsp-1.2.1.tar.gz` 等对应源码材料）。

包含 Ring Out 的组合分发须遵守 [组合许可](../client/monitor/TEST-LICENSE.md)，保留 GPL 许可文本、SpeexDSP 原始源码和对应源码归档。`client/build.bat` 未同步完整监听模块编译依赖，不作为当前完整客户端的可靠入口。

### Wi-Fi Direct 适配器（`miclink-direct.dll`）

无线直连与 WPS 免口令配对需要该模块。在 Windows 安装 Visual Studio C++ 桌面开发工具和 Windows 10/11 SDK 后执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File client/direct/build.ps1
python client/direct/test_adapter.py client/build/miclink-direct.dll
```

产物位于 `client/build/miclink-direct.dll`，部署时与 `womic.exe` 放在同一目录。

### Windows 便携 Zig 构建与离线验证

没有 WSL 或 Visual Studio 时，可在 Windows 原生环境用便携 Zig 编译并验证主程序。仓库自带脚本 `client/tools/verify_architecture.ps1` 封装了当前完整源清单、静态 Opus 链接、PE 契约检查与离线回归测试：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File client/tools/verify_architecture.ps1 `
  -Zig "<工具根>\zig\ziglang\zig.exe" -Python "<本机 python.exe 路径>"
```

不传 `-Zig` 时脚本会在工作区或上一级目录的 `.toolcache/` 中查找便携 Zig；`-Python` 不传时自动从 PATH 与常见安装位置查找。前置条件是 `client/deps/opus/lib/libopus.a` 已就绪（先运行 `bash client/tools/build_opus.sh` 或放入预编译静态库）；脚本会按完整源清单（含 `ui_model.c`、`monitor.cpp` 等全部模块）编译并链接 `womic.exe`，且不会触碰网络配置。

监听模块 `monitor.cpp` 若刚修改过，可先单独用 Zig 编译一次 `monitor.o` 再运行验证脚本：

```powershell
& "<工具根>\zig\ziglang\zig.exe" c++ -std=c++17 -Os -fno-exceptions -fno-rtti `
  -D_WIN32_WINNT=0x0A00 -Wall -Wno-macro-redefined `
  -c client/src/monitor.cpp -o client/build/monitor.o
```

驱动管理工具 `womic-drvinst.exe` 也可以用 Zig 编译：先用 `pack_driver.py` 生成 `res/drvpkg.bin`，用 `zig rc` 将 `client/res/drvinst.rc` 编为资源对象，再编译 `src/drvinst_main.c`、`src/drvinst.c`、`src/drvpkg.c`、`src/devio.c` 并链接 `setupapi/newdev/crypt32/advapi32/ole32/shell32` 等系统库。

### 自备驱动目录

公开仓库不包含第三方驱动文件，**构建与安装工具支持借用用户自备的官方驱动目录**。`tools/pack_driver.py` 查找顺序为：

1. `--driver-dir <目录>` 参数；
2. 环境变量 `WOMIC_DRIVER_DIR`；
3. 仓库候选目录 `client/driver/` 与上一级 `driver/`。

驱动目录应包含 2022 基线（`2.1.0.0`）的三套三件套：`womic.{inf,sys,cat}`（x86）、`womic_1.{inf,sys,cat}`（x64）、`womic_2.{inf,sys,cat}`（ARM64），同版本同架构配套。

```bash
# 内嵌自备驱动构建安装器
export WOMIC_DRIVER_DIR="<你的官方驱动目录>"
(cd client && python3 tools/pack_driver.py --driver-dir "$WOMIC_DRIVER_DIR" && bash build.sh drvinst)
```

运行期不内嵌也能用：`womic-drvinst.exe /driver-pack "<驱动目录>" /install` 或 `womic.exe --driver-pack "<驱动目录>" --install-driver`。不要混用 2017 版驱动文件；驱动版权与再分发边界见 [NOTICE](../NOTICE.md)。

## 离线验证入口

| 入口 | 验证范围 |
|---|---|
| `powershell -ExecutionPolicy Bypass -File client/tools/verify_architecture.ps1` | Windows 架构、界面模型、字体探针、流协议回放、媒体端口与 PE 契约 |
| `client/build/test_monitor_host.exe`（设 `MICLINK_MONITOR_SKIP_LIVE_RENDER=1`） | 监听队列与微重采样接缝、宿主逻辑（不开物理扬声器） |
| `bash .github/scripts/tests/run-tests.sh` | CI 脚本离线回归 |
| `python3 android/verify/integration/pc_client.py --self-test` | 媒体包解析与协议自测 |
| `cd android && ./gradlew :core:test :app:testDebugUnitTest` | Android 协议、设置与传输单测 |

CI 工作流入口见 [工作流说明](../.github/workflows/README.md)。
