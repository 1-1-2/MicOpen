# 工程文档地图

[← 项目首页](../README.md) · [English README](../README.en.md)

按你想完成的事找入口。使用说明描述当前版本（AS IS）的行为；开发规格、票据与验收记录保留在对应目录供追溯，历史记录中的分支名与结论代表当时现场。

## 使用与排障

| 想做的事 | 入口与内容 |
|---|---|
| 三步快速连上手机 | [首页快速上手](../README.md) · [连接与使用指南](TRANSPORTS.md) |
| 无线直连 WPS 免口令 / 口令加入 | [无线直连说明](WIFI-DIRECT.md) |
| 获取并安装 WO Mic 驱动 | [首页驱动准备](../README.md) · [Windows 端驱动管理](../client/README.md#驱动获取方式) |
| 遇到问题怎么排查 | [故障排查指南](TROUBLESHOOTING.md) |
| 本机监听、音量与啸叫抑制/AEC | [监听实验室说明](../client/monitor/README.md) |
| 手机音源、系统音效与运行日志 | [Android 采集端](../android/README.md) |

## 自行构建与架构理解

| 想做的事 | 入口与内容 |
|---|---|
| 从源码逐步构建并跑通两端 | [从源码跑通](STEP-BY-STEP.md) |
| 工具链版本、驱动打包与签名变量 | [构建说明](BUILD.md) |
| 通信协议与数据包格式 | [Wi-Fi 通信协议](protocol/womic-wifi-protocol-v1.md) · [USB/蓝牙流扩展](TRANSPORTS.md) |
| 虚拟声卡驱动接口与行为 | [驱动白皮书](protocol/driver-whitepaper.md) |
| 当前交互状态与读数规则 | [交互与行为基线](development/UI-UX-INTERACTION-BASELINE.md) · [架构深化设计](development/ARCHITECTURE-DEEPENING-SPEC.md) |
| 第三方来源、许可与分发要求 | [第三方说明](../NOTICE.md) · [项目许可](../LICENSE) · [监听组合许可](../client/monitor/TEST-LICENSE.md) |

## 开发过程、验收与自动化

| 想做的事 | 入口与内容 |
|---|---|
| 查看当前版本与历史发行说明 | [发布说明](RELEASES.md) |
| 产品规格与开发票据（本地 Markdown issue tracker） | [issue-tracker 约定](agents/issue-tracker.md) · [domain 约定](agents/domain.md) · `.scratch/` 目录 |
| 查看真机与界面验收记录 | [跨平台产品验收记录](verification/04-cross-platform-product-acceptance.md) · [Windows 可访问性验收](verification/04-windows-accessibility-acceptance.md) · [Android 可访问性验收](verification/04-android-appearance-accessibility-acceptance.md) · [人工互操作清单](verification/android-interop-checklist.md) |
| 直连技术演进与分支路线记录 | [直连分支演进](development/DIRECT-BRANCHES.md) · [直连诊断记录](development/DIRECT-DIAGNOSTICS.md) |
| 本地跑协议与 Android 验证 | [Android 验证入口](../android/verify/README.md) · [协议联调工具](../android/verify/integration/README.md) |
| CI 工作流与共享脚本 | [CI 工作流说明](../.github/workflows/README.md) · [共享 Actions](../.github/actions/README.md) · [CI 脚本说明](../.github/scripts/README.md) |
| 仓库提交与凭据变量约定 | [Git 提交规范](maintenance/git-policy.md) · [凭据管理规则](maintenance/CREDENTIALS.md) |

## 贡献与仓库维护

- **提交格式与身份**：按 [Git 提交规范](maintenance/git-policy.md) 使用 `type(scope): 摘要`，提交前检查暂存区，不提交 token、私钥或本机配置。
- **本地票据管理**：产品规格与任务票据使用仓库内 `.scratch/` 下的 Markdown 文件，状态标签见 [triage-labels](agents/triage-labels.md)。
- **受限网络推送**：`tools/api_push.py`（说明见 [`tools/README.md`](../tools/README.md) 与 [Git Data API 用法](maintenance/github-api-push.md)）仅在普通 `git push` 不可用时作为后备工具。

反馈问题时建议附上两端版本、连接方式、设备与系统版本、Windows「复制诊断」摘要或 Android 运行日志；请先去掉个人信息与凭据。
