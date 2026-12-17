# 无线直连 · 本地 join 路径交付说明与实体复测入口

> **状态更新（2026-12-17）**：本文是 join 路径集成轮次（止于 2026-12-16，`verification_round=2`）的历史交付快照，下文"尚未验收 / PARTIAL / ENV_BLOCKED / 111 tests / HEAD 5c96694"均为**当时的真实边界**，请按历史记录阅读，勿当作当前状态。此后本轮架构深化（HEAD `03f84b6`）与新产物真机验证已完成：
> - 该轮标记"尚未验收"的**手机 GO + 电脑 WPA2 join 真机链路已 PASS**：产品 APK（SHA256 `c0100d0d…`）+ MicOpen 业务协议（TCP 8125 / UDP 5004）+ 虚拟麦克风灌音端到端通过；见 `verification/local-direct/WIFI-PHYSICAL-VERIFY-20261216.md`。
> - 该轮“WinRT ABI 回归 ENV_BLOCKED”已拆分补测：对现有云编译 DLL 的 ABI 边界测试 `test_adapter.py` **PASS**；仅"本机用 VS2022 重编 DLL"仍不可行，而本轮不需重编。详见同一证据文档「WinRT ABI 回归」小节。
> - 仍成立且未变：join **未接入产品 CLI/UI 与正式构建脚本**；"电脑建组、手机加入"旧方向真机未稳定通过；作者确认前不创建新 Release。
> - 当前权威交接源见工作区根目录 `CURRENT-HANDOFF.md`。

本文是本轮集成收尾的交付边界说明：汇总三端实现、评审与本地验证结果，写明已验证范围、**尚未验收**的部分、分支与提交边界，以及下一步实体复测入口。契约与判据见 [DIRECT-LOCAL-PATH.md](DIRECT-LOCAL-PATH.md)。

本轮全程本地流转：**不 push、不走 GitHub Actions / SSH / Tailscale / Lab / 任何云端 CI，不新建 Release，不触碰凭据与 OAuth**。`source/AGENTS.md` 的约定继续有效：作者实机确认前不创建 Release，CI 或本地脚本通过都不代替实机复测。

## 1. 结论摘要

- join 路径（手机无参 `createGroup()` 建组 + 电脑以普通 WPA2-PSK 加入显式选择的第二张无线网卡）已按契约实现：Android 手机 GO 传输、Windows join 运行时与本地验证门禁三端齐备。
- 三条评审线最终结论：Android **PASS**、本地门禁 **PASS**、Windows 第一轮 needs_revision（WJ-01 blocker、WJ-02 high）经修复后第二轮复评 **PASS**，两项发现已关闭；当前**无未关闭的 high/blocker**。
- 本地验证整体结论为 **PARTIAL**（`verification_round=2`）：可执行的三端验证与实体链路均通过，WinRT ABI 回归因本机缺 VS2022/C++/WinRT 记为 **ENV_BLOCKED**（既非 PASS 也非 FAIL）。
- **真实实体配对与音频尚未验收**：实体对联用的是参考测试 APK 与参考分帧协议，不是 MicOpen 产品 APK 与业务协议；MicOpen 的手机 GO 传输未在实体机运行，Windows join 未在真实射频上执行，MicOpen 音频握手没有在这条链路上取证。

## 2. 交付范围

### 2.1 Android（t2，评审 t6 PASS）

新增：
- `android/app/src/main/java/com/miclink/open/WifiDirectGoTransport.kt`：公开 API 无参 `createGroup()`；建组前检查既有组且不接管；GO 频段跟随手机 STA 并给出可见提示，不承诺 API 强制；只有从真实 `p2p` 组接口读到本机 IPv4 后才回调 `ready`；关闭时只 `removeGroup` 本会话创建的组；日志不记录口令。
- `DirectGoSession.kt`、`DirectIpReadiness.kt`、`WifiDirectBand.kt` 及对应单测 `DirectGoSessionTest.kt`、`DirectIpReadinessTest.kt`、`WifiDirectBandTest.kt`。

修改：`ConnectionMode.kt`、`DirectGroupOwnership.kt`（新增 `mayRemoveCreated`）、`MainActivity.kt`、`MainViewModel.kt`、`MicCaptureService.kt`（DIRECT 方向开关，false 分支原样使用旧传输）、`ui/screen/ConnectPage.kt`（方向开关，运行中禁用，默认手机建组）、`DirectGroupOwnershipTest.kt`。

未改（t6 `git diff` 确认）：`WifiDirectTransport.kt`、`UdpSender.kt`、`Packetizer`、`MediaSender`、`Reconcile` —— 既有组客户端路径与控制/媒体协议、端口不变，可回退对照。

### 2.2 Windows（t3 / t13，评审 t7 → t14 PASS）

新增：
- `client/src/join.c`、`client/src/join.h`（`MICLINK_JOIN_ABI` 1）：不调用 `miclink-direct.dll`，不经 WinRT。显式选择无线接口，默认拒绝承载默认路由/上网的网卡（override 需显式）；WPA2PSK+AES、manual、`autoSwitch=false` 的 profile 只装到所选接口；仅在 P2P 默认路由会劫持上网时抬高所选接口 metric；`MicLink-Direct-*` 防火墙规则限定作用域；`mic_join_rollback` 按所选接口定向回滚。
- `client/direct/join_test.c`、`client/direct/test_join.py`、`client/direct/build_join.ps1`：硬件独立的原生测试（策略 5 组 + `mic_join_connect` 的 WLAN API 参数契约测试，测试宏下注入假 API）。

未改：`client/direct/direct.h`（ABI 3）、`client/src/transport.c`、`client/src/engine.c`。

**未接入**：`cli.c` / `main.c` / `transport.c` 中没有 `mic_join` 引用，`client/build.sh` 与 `build.bat` 也未包含 `src/join.c`。即当前用户**无法从产品 CLI/界面**走这条路径（t3 已标注为范围外后续项）。

### 2.3 本地验证入口（t4，评审 t8 PASS）

位于 workspace 级 `verification/local-direct/`（在 `source` 仓库之外，`.github/` 零改动）：

- `run-local-direct.py`：单脚本五步入口（① 参考协议逐字节对拍 ② 构建产物检查 ③ 实体对联证据 ④ 证据落盘 ⑤ dry-run 定向回滚），支持 `--self-test`、`--pair-evidence`、`--p2p-interface`。
- `p2p_common.py`：参考分帧协议 0x01..0x07 对拍、golden 向量、TCP 回环、UDP 音频包。
- `cleanup_local_direct.py`：`--dry-run` / `--snapshot`，按接口名 + SSID + 网段三条件硬排除上网链路；网络画像不全时 fail-closed 阻断写操作。
- `evidence-template.md`：证据模板。

## 3. 评审结论

| 评审 | 结论 | 要点 |
|---|---|---|
| t6 Android 实现（第一轮） | **PASS** | 四项判据全满足；只读评审，未改代码 |
| t8 本地门禁（第一轮） | **PASS** | 协议对拍、定向回滚三条件排除、防误判矩阵均独立复验 |
| t7 Windows 实现（第一轮） | needs_revision | WJ-01（blocker）：`WlanSetProfile` 第 7/8 实参颠倒，`mic_join_connect` 恒返回 -5，加入路径运行时不可用；WJ-02（high）：测试只覆盖纯策略函数，未执行 `mic_join_connect`，导致 WJ-01 漏检 |
| t13 修复 | — | 修正实参为 `(h,&g,0,wxml,NULL,TRUE,NULL,&reason)`；新增 WLAN API 注入接缝与参数契约测试；负控（换回错误实参）使新测试失败 |
| t14 Windows 复评（第二轮） | **PASS** | WJ-01/WJ-02 真实关闭；原四条判据未回退；生产编译（不带测试宏）`-Wall -Wextra` 无警告 |

当前**没有未关闭的 high/blocker findings**。非阻断建议（记录为后续项，不阻塞交付）：
1. `WifiDirectGoTransport.kt` 在组口令暂缺时不应首次观察即发布空口令（参考机荣耀 8X 不受影响）。
2. `MainViewModel.kt` KDoc「落盘」措辞与实际持久化位置（`ConnectPage.kt` 的 `savePhoneGo`）不一致。
3. 门禁 `evaluate_pair_evidence` 未把 `ping TTL=64` 与 `arp` 挂在所选接口纳入字段级强制，且 `arp_on_interface` 由自声明派生而非显式 `arp -a` 结果。

## 4. 本地验证覆盖范围（已验证）

| 验证项 | 结果 | 证据 |
|---|---|---|
| Android JVM 单测 `:app:testDebugUnitTest` | PASS，111 tests / 0 fail / 0 error / 0 skip（t11 复核 UP-TO-DATE；2026-12-16 用迁移后的便携 JDK/SDK 以 `--rerun` 重跑，19 个套件全部覆盖） | `verification/local-direct/t2-gradle-test.log`、`t11-gradle-test.log`、`unit-test-20261216.log`、`source/android/app/build/test-results/testDebugUnitTest/` |
| Windows join 原生测试（`build_join.ps1` + `test_join.py`） | PASS；**归档日志是 t13 修复前的 5 组策略断言**。t13/t14 复跑（含 `mic_join_connect` 的 WLAN API 参数契约测试）exit 0，但该次原始日志**未归档**到 `verification/local-direct/`。标注 `pairing_tested=false`、`hardware-independent=true` | `t3-build-join.log`、`t3-test-join.log`、`t11-*`（修复前）；修复后日志待补 |
| WinRT ABI 回归（`build.ps1` + `test_adapter.py`） | **ENV_BLOCKED**（本机无 VS2022 / C++/WinRT，`vswhere.exe` 不存在）；未执行 ≠ 通过 ≠ 失败 | `t3-build-ps1.log`、`t3-test-adapter.log`、`t11-*` |
| 本地入口 `--self-test` | result=PASS（步骤 1/4/5 PASS，2 ENV_BLOCKED，3 无设备 BLOCKED） | `t4-selftest.log`、`t11-selftest.log` |
| 参考协议逐字节对拍 | PASS（0x01..0x07、golden、TCP 回环、UDP 330 B） | `t4-selftest.log` |
| 定向回滚 dry-run | PASS（输出 `ONLINE_LINK_EXCLUDED`，无 `[FAIL]`） | 同上 |
| 实体链路对联（**参考测试 APK** `com.example.p2pgo.debug` + `p2p_server.py`，TCP 8899 / UDP 8900） | PASS：TEXT_OK；PING 10/10、loss=0；FILE 2065 B 双端 md5 一致；AUDIO 2007 包、坏包 0、重复 0、乱序 0、丢包 0.00%；上网 223.5.5.5 3/3 0% 丢包；默认路由 192.168.2.1(metric 35) 优先于 P2P 192.168.49.1(metric 55) | `pair-evidence-20261215.json`、`t5-pair-evidence-run.log`、`t11-pair-evidence-run.log` |
| 实体链路参数 | 手机 GO `192.168.49.1` / `p2p-p2p0-0`，SSID `DIRECT-4X-bbbb`，2417 MHz（2.4GHz）；电脑 `WLAN 2`（Realtek RTL8188EU USB）`192.168.49.164`；ADB 交叉核对 `<device-serial>` | `t5-adb-*.txt`、`t11-adb-*.txt` |
| 整体 | **PARTIAL**（`verification_round=2`） | `t5-verification-report.json` |

防误判矩阵 FP-1（真 P2P vs 共享虚拟 WLAN）、FP-2（配对/链路/音频三段分离）、FP-3（CI 与实体入组分离）、FP-4（参考协议 ≠ 业务协议）在两轮验证中均为 PASS；缺证据一律记 BLOCKED。

## 5. 尚未验收与边界（必须如实对待）

1. **MicOpen 产品 debug APK 本轮未构建**（入口步骤 2 记 `NOT_BUILT`，非失败）；手机 GO 传输只在 JVM 单测验证，**未在实体机运行**。
2. **Windows join 未在真实射频上执行**；已验证的是策略函数与假 WLAN API 的参数契约。
3. **实体对联不是 MicOpen 业务协议**：用的是参考测试 APK 的自研分帧协议。MicOpen 的控制（TCP 8125，HELLO/CONFIG/START）、UDP 格式 C 媒体与对账通道在这条链路上**没有取证**，因此**真实实体音频尚未验收**。
4. **WinRT ABI 回归 ENV_BLOCKED**；本机无 VS2022/C++/WinRT。
5. **join 未接入 CLI/UI 与正式构建脚本**，产品界面尚不可用这条路径。
6. 当前**没有活动的 P2P 组**（t11 复核 `p2p-p2p0-0` 已下线）；不声称仍有活动链路，也不据此否认已归档的实体会话。
7. 证据绑定：`t5-verification-report.json` 当前 SHA256 `514612fb…3692`。该报告在第二轮后字节发生过变化（`5ce82dfa` → `514612fb`），t12 的只读复核针对当前字节；此后若再改动证据或代码，需重新绑定复核。
8. **修复后的 join 参数契约测试没有归档原始日志**：`verification/local-direct/` 中没有晚于 `client/src/join.c` 最后修改时间的日志文件，t3/t11 归档均为修复前的 5 组策略断言。结论依据是 t13/t14 的复跑记录，重新取证时应补齐该日志。
9. 参考机为荣耀 8X（Android 10 / EMUI 13）与 RTL8188EU USB 网卡；不构成对其他 ROM / 网卡组合的结论。

## 6. 分支与提交边界

- 工作分支 `feat/direct-diagnostics`，HEAD `5c96694`。本轮**全部改动为工作树改动，未提交、未 push**：7 个已跟踪文件修改，另有新增文件（见 §2）。
- **旧分支历史未改写**：`origin/feat/wifi-direct` 仍为 `221f54c`，`origin/feat/wifi-direct-phone-initiated` 仍为 `2b34e6f`，`origin/main` 仍为 `bca70e4`；本地未创建对应分支，无强推、无历史重写。
- **`.github/` 零改动**：未新增或修改 workflow 与脚本；本地验证入口是单个本地脚本，不是 CI workflow。
- **未触碰凭据 / OAuth / Tailscale / Lab**；未新建 Release，未改动分发签名或发布流程。
- 文档改动仅在 `source/docs/development/`：新增 `DIRECT-LOCAL-PATH.md`（t1 契约）与本文件。

> 2026-12-16 更新：上述工作树改动已本地提交为 `8b129f6`（Android 手机建组路径与方向开关）和 `9bc3e84`（Windows 本地 join CLI 与网络类别提示）；尚未 push。

## 7. 下一步实体复测入口（双网卡 + 手机 GO）

前置条件：
- 电脑保留上网网卡不动，另接第二张无线网卡（本轮为 RTL8188EU USB，仅 2.4GHz）；接口名运行时探测，不写死。
- 手机开启 Wi-Fi，**普通 Wi-Fi 连接 2.4GHz 网络**（GO 频段跟随手机 STA）；授予附近 Wi-Fi 设备 / 定位 / Android 17 本地网络权限；ADB 仅用于取证。
- 构建 MicOpen debug APK 需要 JDK 17、SDK（`platforms;android-37.0`、`build-tools;36.0.0`、`cmake;3.22.1`、`ndk;28.2.13676358`）、Gradle 9.3.1 与 Opus 源码（`android/app/src/main/cpp/opus/`）。
- 若要顺带回归 WinRT 路径，需要 VS2022 + C++/WinRT（本机缺失）。

步骤（判据一律以 DIRECT-LOCAL-PATH.md §5 / §6 为准，缺证据记 BLOCKED）：

1. **手机建组**：MicLink 选「无线直连」，方向开关保持默认「手机建组」，点启动；记录界面显示的组 SSID、口令与组接口地址（口令不落日志）。
2. **电脑加入**：显式选择第二张网卡执行 join（CLI/UI 未接入前使用 `verification/local-direct/run-local-direct.py` 或等价的显式流程）；默认拒绝承载默认路由的网卡。
3. **链路判据**：所选接口 connected 且 SSID 匹配、持有组子网 IPv4；上网网卡 SSID/IP 不变；`ping -S <P2P_IP> <手机组地址>` 0% 丢包、TTL=64；`arp -a` 中对端 MAC 挂在所选接口；默认路由仍指向原网关。
4. **控制**：电脑以 P2P 源地址连接手机组地址的控制端口（默认 8125），确认 HELLO / CONFIG / START。
5. **媒体**：固定 `--media-port`；放行 `MicLink-Direct-*` 限定作用域的入站规则（远端限组子网）；确认 UDP 格式 C 媒体收包、序号与对账。
6. **音频验收**：电脑侧虚拟麦克风有采集 —— 这是「真实实体音频」的唯一验收点，当前尚未验收。
7. **取证与定向回滚**：先 `--snapshot before`，回滚用 `cleanup_local_direct.py --dry-run` 预览；只针对所选接口断开、删 profile、删本次防火墙规则、还原 metric；结束采 after 快照比对。

**发布边界**：作者实机确认前**不发布、不创建 Release**；云端 CI、双 AVD 模拟与本地脚本结果都不能代替实体配对与音频验收。

## 8. 建议后续项（不阻塞本轮交付）

1. 把 join 入口接入 CLI/UI，并把 `src/join.c` 加入 `client/build.sh` 与 `build.bat`。
2. 构建 MicOpen debug APK，在实体机上运行手机 GO 传输（当前只有 JVM 单测）。
3. MicOpen 业务协议（控制 8125 + UDP 媒体 + 对账）在这条链路上的端到端取证。
4. 在具备 VS2022 的机器上补 WinRT ABI 回归（当前 ENV_BLOCKED）。
5. 处理 §3 的三条非阻断建议（空口令不发布、KDoc 措辞、门禁把 TTL/ARP 纳入字段级强制并由显式 `arp -a` 映射）。
6. 补归档 t13 修复后 join 参数契约测试的原始日志（当前证据目录只有修复前日志）。

## 9. 证据索引

| 文件 | SHA256 |
|---|---|
| `verification/local-direct/t5-verification-report.json` | `514612FBA40D0D20B6EA3C867CDC23FDAF4B3C1B133A8B752F8BEFDA01173692` |
| `verification/local-direct/pair-evidence-20261215.json` | `4F1BDE7CDA02D2EE7CD7D7D52ACD0DA4A75EC9A19C4AF942D8996780C45BCEFE` |
| `source/docs/development/DIRECT-LOCAL-PATH.md` | `0BB82D51DB0B5DA3CFE4819480B580FAB1C2F79EEF909A48B9C57ABDE0E83E21` |

其余原始日志与结构化结果见 `verification/local-direct/`（`t2-*`、`t3-*`、`t4-*`、`t5-*`、`t11-*`、`local-direct-result-*.json`）。
