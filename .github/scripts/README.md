# CI 脚本

这些脚本供 GitHub Actions 与本地复现使用。仓库资源从脚本位置推导，SDK、输出和临时目录可通过环境变量配置。

| 脚本 | 用途 |
|---|---|
| `ci.py` | 有界进程（`run`）、公开产物允许清单与空包强制门禁（`stage`）、来源核验（`verify`）与结果汇总（`summary`，日常 `CI` 传 `--profile ci`，冷备 `Lab` 不带参数走原规则）。另保留 `plan` 子命令供兼容调用，日常 `CI` 已不再按路径裁剪作业。 |
| `labctl.py` | 冷备 Lab：dispatch、状态、连接缓存、执行、结束及 SSH／SFTP 配置导出 |
| `lab_session.py` | 会话状态、默认关闭的流式日志、显式结束与到期处理（`ci.py` 复用其 `Redactor` 脱敏） |
| `lab_relay.py` | 冷备 Lab：显式选择时启动 WSS 中继；固定版本、哈希和中继 CA |
| `setup-lab-ssh.sh`、`setup-lab-ssh.ps1` | 冷备 Lab：Linux／Windows 普通 OpenSSH 与指定公钥配置 |
| `setup-android-sdk.sh` | 定位 SDK 和命令行工具 |
| `verify-kvm.sh` | 检查模拟器加速前提 |
| `start-emulator.sh` | 创建/启动 AVD，按时限等待就绪 |
| `fetch-opus.sh` | 准备 Android Opus 源码 |
| `install-app.sh` | 安装 APK 并启动调试采集 |
| `ui-capture.sh` | 五屏截图及控件断言 |
| `collect-diagnostics.sh` | 有时限地收集诊断 |
| `emu-redir.py`、`udp-relay.py` | 双机测试的端口与媒体中继 |
| `womic-hello-probe.py`、`womic-record-probe.py` | 冷备双机：控制探活与 Windows 录音检查 |
| `direct-artifact.py`、`direct-avd.py` | 冷备模拟实验：跨运行 APK 来源核验与双模拟器 Wi-Fi Direct P2P 控制（供 `direct-validation.yml` 调用） |
| `watch-ci-run.sh`、`debug-help.sh` | 作业观察与本地调试辅助 |

从仓库根目录运行离线测试：

```bash
bash .github/scripts/tests/run-tests.sh
python -m unittest discover -s .github/scripts/tests -p "test_*.py"
```

`RUNNER_TEMP` 或 `TMPDIR` 可用于临时目录；截图和诊断默认进入仓库根目录 `probe-results/`。各脚本配置以文件头及对应 workflow 为准。网络通道和 SSH 调试见[双机通道](../../docs/maintenance/tailscale-channel.md)与[交互调试](../../docs/maintenance/windows-interactive-debug.md)。

完整选择与操作步骤见[工作流说明](../workflows/README.md)；上层可复用组件及参数约定见 [Actions 模块说明](../actions/README.md)。
