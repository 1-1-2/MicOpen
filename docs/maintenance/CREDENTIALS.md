# 凭据管理

仓库只记录凭据变量名，不保存凭据值。运行时通过受控进程环境或 GitHub Actions Secrets 注入。

日常自动 `CI` 与手动 `Sandbox Verify` **不需要任何仓库 Secrets 或 Variables**（安卓构建使用测试签名，Windows 公开安装器强制空包，沙盒驱动夹具只在 runner 本地使用）。只有冷备的 `Lab` 工作流与本地维护者工具使用下表凭据：

| 用途 | 配置名 | 保存位置 |
|---|---|---|
| 本地 GitHub API 写入工具 | `GH_TOKEN` | 受控进程环境/凭据管理器 |
| 冷备 Lab 入网 | `TS_OAUTH_CLIENT_ID`、`TS_OAUTH_SECRET` | GitHub Actions Secrets |
| 冷备 Lab SSH 公钥 | `UPTERM_DEBUG_PUBKEY` | GitHub Actions Variables；只放公钥 |

Lab 的入网使用 CI 专用 OAuth 客户端：允许写入 `auth_keys`，签发标签为 `tag:ci`。`TS_OAUTH_CLIENT_ID` 和 `TS_OAUTH_SECRET` 必须来自同一客户端。管理客户端即使也有 `auth_keys` 权限，允许签发的标签仍可能不同，不能直接替换。配置存在、OAuth 认证成功与实际入网是不同验证范围；入网结果应通过对应工作流核验。

## Lab OAuth 配置现状

- 2026-10-29 曾将 `TS_OAUTH_CLIENT_ID`、`TS_OAUTH_SECRET` 配套配置到 Actions Secrets 并核对 `UPTERM_DEBUG_PUBKEY`；[认证核验运行](https://github.com/1-1-2/MicOpen/actions/runs/40807940182)通过了 CI 身份匹配、Tailscale OAuth 认证与 SSH 公钥变量存在性检查。
- 自那以后 **Lab 的实际 SSH 接入、Tailscale 入网与双机联调未再重跑**；这些 Secrets/Variables 当前是否仍保留在仓库设置中，以仓库设置或下次实际运行的状态为准。需要启用冷备 `Lab` 时，先由维护者核对凭据状态并单独授权运行；日常构建与测试不依赖它们。

## 保存与使用规则

- 不把 token 放到命令行参数、URL、源代码、文档、截图、日志或 Git 历史。
- `tools/api_push.py` 只从 `GH_TOKEN` 环境变量读取凭据；见 [`github-api-push.md`](github-api-push.md)。
- 凭据明文不写入仓库目录、不进构建目录，也不进入任何公开 Release 或 CI artifact；临时配置用完后及时清理。
- 发现凭据进入非预期文件、日志、公开产物或 Git 历史时，先在签发平台撤销/轮换，再清理泄露副本。
- 不在报告中复述旧 token、失效 token 片段、私有代理地址、OAuth 标识或私钥路径。
