# 工作流说明

本仓库有 4 个 GitHub Actions 工作流：两个现役入口（自动 `CI` 与手动 `Sandbox Verify`）和两个保留冷备的实验入口（`Lab` 与 `Direct Android simulation`）。构建与验证组件定义在 [.github/actions](../actions/README.md)，底层脚本见 [.github/scripts](../scripts/README.md)。

共同边界：

- 公开源码仓库和公开构建产物不携带第三方 WO Mic 驱动二进制（`.sys` / `.inf` / `.cat`），也不携带内嵌驱动的 EXE 或测试程序。构建与安装器边界见 [构建说明](../../docs/BUILD.md) 与 [凭据管理](../../docs/maintenance/CREDENTIALS.md)。
- 日常 `CI` 与手动 `Sandbox Verify` **不需要任何仓库 Secrets 或 Variables**：安卓 release 构建用 `-PmiclinkTestSigning=true` 测试签名；Windows 公开安装器强制 `pack_driver.py --empty` 并经 `ci.py` 的 `safe_exe` 扫描确认无内嵌驱动；沙盒验证用驱动夹具在 runner 本地现场获取与哈希核对，不经公开 artifact 中转。
- CI 通过不代替实体设备验收。正式发布标签与 Release 由维护者确认后创建，规则见根目录 [AGENTS.md](../../AGENTS.md) 与 [发布说明](../../docs/RELEASES.md)。

## 现役入口

| 工作流 | 文件 | 触发方式 | 作用 |
|---|---|---|---|
| **CI** | [ci.yml](ci.yml) | push 到 `main`、指向 `main` 的 PR；也可手动 `workflow_dispatch`（跑完全相同的一套，无模式参数） | 固定口径的代码检查、单测、干净环境构建与无驱动进程级测试 |
| **Sandbox Verify** | [sandbox-verify.yml](sandbox-verify.yml) | **仅**手动 `workflow_dispatch` | 在一次性云端沙盒中运行装驱动/灌音/权限矩阵或安卓模拟器等重型验证 |

### CI（自动快速主干）

`CI` 只有一套固定作业集合，不按改动路径裁剪平台，也不区分 build/verify 模式。所有入选作业必须执行成功，`CI result` 才通过（被跳过、未执行或因依赖失败而跳过都算不通过，见 `ci.py summary --profile ci`）：

| Job | Runner | 内容 |
|---|---|---|
| `checks` | ubuntu-latest | `.github/scripts` 的 bash 离线回归（`tests/run-tests.sh`）与 Python unittest |
| `protocol-tests` | ubuntu-latest | JDK 17 下 `./gradlew :core:test` 协议一致性单测 |
| `build-android` | ubuntu-latest | 获取 Opus，跑 `:app:testDebugUnitTest`，编全默认 ABI 的 debug 与 R8 release APK（测试签名），生成 manifest 并上传 `build-android-…` |
| `build-direct` | windows-latest | MSVC / C++/WinRT 编 `miclink-direct.dll`，跑 `client/direct/test_adapter.py` ABI/取消测试与 PowerShell 5.1 环境采集脚本检查，上传 `build-direct-…` |
| `build-windows` | ubuntu-latest | `needs: build-direct`（取用其 WinRT DLL）；MinGW-w64 交叉构建 `womic.exe`、强制空包 `womic-drvinst.exe`、监听 DLL 与进程级测试程序，经 `ci.py stage --kind windows` 上传 `build-windows-…` |
| `test-windows` | windows-latest | `needs: build-windows`。下载 `dist` 并核 `manifest`/SHA/空包后，运行 `test_monitor_dsp`、`test_monitor_host`（设 `MICLINK_MONITOR_SKIP_LIVE_RENDER=1` 不开扬声器）、`test_stream_transport.py`（真跑 `womic.exe --no-gui` 对本地假服务器收流）与 `test_adb_lifecycle.py`（假 adb 替身） |

`test-windows` **不下载也不安装 WO Mic 驱动**，因此 `womic.exe` 的流协议测试在未装驱动的干净 runner 上不会打开真实 `\\.\WOMic` 设备。GUI 点击测试（`client/monitor/test_ui.py`）、驱动安装/灌音与安卓模拟器验证都不在 `CI` 中运行。

### Sandbox Verify（手动沙盒验证）

只由网页或 API 的 `workflow_dispatch` 启动，每次在本工作流内重新构建所需产物并核对来源 SHA（`ci.py verify … --sha "$GITHUB_SHA"`），产物不跨轮次复用。运行不打开 SSH 暂停点、不在中途等待人工接入。

输入参数：

- `suite`（必选下拉）：
  - `windows-drivers`（默认）：Windows 干净沙盒内跑进程级测试、现场下载并核对官方驱动夹具、原生解压自检（`s4`）、CLI/未装驱动状态检查（`s5/s6`）、安装器安装与系统状态检查（`s8–s11`）、SYSTEM 会话 0 驱动灌音（`s12`，`e2e_probe.py` 直接向驱动 IOCTL 灌 1 kHz 正弦并用 `waveIn` 录音，绕过 `womic.exe` 网络解码线程）以及标准用户 2×2 权限矩阵（`s14`）。**不运行 `test_ui.py` 和 `s16/s17` 界面冒烟截图。** `s14` 结束后（无论成败）自动清理临时本地用户 `womic-e2e-probe`、其 `SeBatchLogonRight` 条目、配置文件和残留计划任务。
  - `windows-full`：包含 `windows-drivers` 的全部内容，外加 `client/monitor/test_ui.py` 界面交互测试（在装驱动前执行，含无线直连默认折叠断言与展开后的显隐/掩码/防泄密检查）以及 `s16/s17` GUI 存活冒烟与截图。
  - `android-emulator`：Ubuntu KVM 模拟器验证。配合 `android_variant` 输入（`release` 默认 / `debug` / `both`）安装启动对应 APK，检查 6 屏截图、放大字号布局、`pc_client.py` 协议闭环和 `stream_client.py` ADB 流/心跳/停止/重连。

`Sandbox result` 按所选 `suite` 检查对应构建与验证 job 均为 `success`（跳过不算通过）。验证报告通过 `ci.py stage --kind report` 经允许清单与脱敏处理后上传。

## Artifact 的生产与上传

公开仓库的 artifact 按公开内容管理，包括 job 之间的中转包。先从允许清单复制、处理文本并生成 manifest，再上传；不会直接上传整个工作区或整个 `probe-results`。

| 附件 | 生产时机 | 内容 | 保留 |
|---|---|---|---|
| `build-windows-<run>-<attempt>` | `build-windows` 成功上传 | 应用 EXE、强制空包安装器、WinRT 与监听 DLL、测试 EXE、许可与对应源码材料、`manifest.json`、`SHA256SUMS.txt` | 3 天 |
| `build-android-<run>-<attempt>` | `build-android` 成功上传 | debug/release 测试签名 APK、R8 `mapping.txt`、`release-info.json`、许可、`manifest.json`、`SHA256SUMS.txt` | 3 天 |
| `build-direct-<run>-<attempt>` | `build-direct` 成功上传 | `miclink-direct.dll` | 3 天 |
| `report-…` | 沙盒/模拟器验证完成或失败后尽力上传 | 允许清单内的 `verdict.txt`、选定日志与截图、summary 结论 | 7 天 |

构建包有 manifest 与 SHA256SUMS；`ci.py verify` 核对来源提交 SHA、`embedded_drivers=false`、文件哈希及 EXE 内无 `count>0` 的 `MICLDRV1` 驱动包。附件保留期只有 3 天，**用于正式 Release 组包时应使用 3 天有效期内、同一提交的双端构建产物**；过期则重新运行 `CI`（push 或手动 dispatch）获取新产物，不要在 Release 中直接挂临时 artifact 链接。

不上传：官方驱动 SYS／INF／CAT、官方安装包、内嵌驱动的测试 EXE（如 `test_drvpkg.exe`）、任何凭据或 SSH 私钥、SQLite 原始会话库、全量环境转储、人工桌面截图、真实麦克风录音。文本经 `Redactor` 脱敏并检查私钥/token 模式；发现秘密会直接报错阻止上传。

## 发布组包的关系

- Release 需要的 Windows 部分可取自 `CI` 或手动 `CI` 运行中 `build-windows` 的产物（强制空包、已含 `miclink-direct.dll` 与许可源码材料），只要求构建与 `CI` 主干绿，不要求 `Sandbox Verify` 全绿。
- Android 正式分发 APK 使用维护者本地保存的分发证书签名（流程见 [构建说明](../../docs/BUILD.md#android) 与 [发布说明](../../docs/RELEASES.md)），CI 的测试签名 APK 不直接作为正式分发包。

## 冷备工作流（非日常流程）

以下两个文件保留在仓库中供特定实验或人工远程环境复用，**不参与 push/PR 自动检查，也不作为日常发布依据**。它们保持纯手动触发。

### Lab（`lab.yml`，手动冷备）

`Lab` 通过 `workflow_dispatch` 准备一次性 runner 并可用普通 OpenSSH 交接现场，场景包括 `base`、`toolchain`、`built`、`installed`、`verify`、`dual`。它调用 `labctl.py plan` 与 `lab-session`，运行总结仍调用 `ci.py summary`（不带 `--profile`，沿用其原有按 `plan` 输出判定的规则）。

Lab 需要以下仓库配置（当前是否仍有效未在本轮重跑验证）：

- Secrets：`TS_OAUTH_CLIENT_ID`、`TS_OAUTH_SECRET`（Tailscale OAuth 客户端，用于 `tag:ci` 临时入网）；
- Variable：`UPTERM_DEBUG_PUBKEY`（操作端 SSH 公钥）。

2026-10-29 曾完成 Secrets/Variables 配置与 OAuth 认证检查（见 [凭据管理](../../docs/maintenance/CREDENTIALS.md)），但 Lab SSH 交互与双机联调此后未在最新代码上重跑。**在确认 Secrets 当前有效且维护者明确需要远程环境前，不要启动 Lab。** 操作与参数细节参考 `python .github/scripts/labctl.py --help`、`docs/maintenance/tailscale-channel.md` 与 `docs/maintenance/windows-interactive-debug.md`。

常用 CLI 入口（需本机 `GH_TOKEN` 有 Actions 写权限，不把 token 作为命令参数）：

```bash
# 安装后交接 Windows，保持 SSH 连接元数据私下返回
python .github/scripts/labctl.py dispatch lab.yml --ref main \
  --input scenario=installed --input target=windows --input session_minutes=20

python .github/scripts/labctl.py status --run RUN_ID
python .github/scripts/labctl.py watch --run RUN_ID --timeout 60
python .github/scripts/labctl.py connection --run RUN_ID --role windows --output lab-connection.json
python .github/scripts/labctl.py exec --connection-file lab-connection.json \
  --identity /path/to/private-key -- python -c "print('hello')"
python .github/scripts/labctl.py finish --connection-file lab-connection.json \
  --identity /path/to/private-key
```

连接元数据与临时 `known_hosts` 不提交进仓库；labctl 严格校验本次运行的主机公钥。`stream_logs` 默认 `false`（SSH 正文不进公开 Actions 日志），只有显式设为 `true` 才记录脱敏后的受管命令输出。

#### 两种 SSH 接入与媒体网络

`ssh_transport` 只选择操作者如何进入 runner：

- **Tailscale Tailnet**：runner 通过 OAuth 以 `tag:ci` 临时节点入网，操作端需在获授权的 tailnet 中并访问 runner TCP 22；支持 UDP。
- **Upterm Relay**：不依赖操作端入网，经 WSS 中继把字节流转发到 runner 的 `127.0.0.1:22` 外层 SSH，内层仍为原生 OpenSSH 公钥认证；只承载 TCP，不提供 UDP 隧道或 TURN。

即使选择 Upterm 接入，`dual` 双机之间的控制与媒体流量仍走两台 runner 各自的 tailnet（Linux 模拟器侧由 `udp-relay.py` 处理 NAT 转发），不经过 Upterm。GitHub 两个托管 runner 不应被假定处在同一可直连局域网，也不能把 SSH 可连通等同于双机 UDP 媒体可达。

### Direct Android simulation（`direct-validation.yml`，手动冷备）

独立的双模拟器 Wi-Fi Direct P2P 实验入口，仅手动 `workflow_dispatch`，参数：

- `artifact_run_id`（必填）：某次已有运行的 ID，要求该运行里有同一提交（`GITHUB_SHA`）产出的 `build-android` artifact（含 debug APK）；workflow 用 `direct-artifact.py` 核对来源 SHA 与未变更的应用构建输入后才复用。
- `api`：`35` 或 `37`，选择 Android 模拟器系统镜像。
- `request_id`：可选的调用方关联标记，仅用于运行命名区分。

它调用共享组件 `.github/actions/direct-simulation` 与脚本 `direct-avd.py`，在 Ubuntu KVM 上用两台模拟器验证 Android GO/GC 建组、地址绑定、TCP 与有序 UDP echo 及重连。**它测的是 Android 模拟器之间的 P2P，不测 Windows `miclink-direct.dll`、WinRT 配对或真实射频**，不能替代手机与电脑之间的真机无线直连验收。

## 修改这些文件时一起核对

- 修改 `ci.yml` 作业名或增删作业：同步修改 `ci.py` 的 `CI_REQUIRED_JOBS` 与 `.github/scripts/tests/test_ci.py`。
- 修改 `build-windows` / `build-android` 输出：同步核对 `ci.py stage` 允许清单、下载路径、`ci.py verify` 与相关 workflow 的报告 staging。
- 修改 `windows-runtime`：它同时被 `Sandbox Verify` 与冷备 `Lab` 调用；保留 `mode`、`pause_at`、`minutes` 等输入的默认行为，避免破坏 Lab 暂停语义。
- 离线回归：提交前在本地跑 `bash .github/scripts/tests/run-tests.sh` 与 `python -m unittest discover -s .github/scripts/tests -p "test_*.py"`（见 [scripts README](../scripts/README.md)）。
