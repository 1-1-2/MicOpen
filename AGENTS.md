# 维护者约定

- 公开仓库主分支为 `main`。代码改动先经本地离线测试与必要的真机确认再合入；CI 或本地脚本通过不代替实机验收，未经维护者确认不创建正式发布标签。
- 涉及 CI 凭据、OAuth 或远程调试网络配置时，遵循 [凭据管理规则](docs/maintenance/CREDENTIALS.md)：不自行新建或撤销凭据，不把凭据值写入仓库、日志或文档。普通离线构建与测试可直接执行。
- 无线直连当前产品路径是**手机建组、电脑加入（WPS 免口令或口令备用）**，见 [无线直连说明](docs/WIFI-DIRECT.md)；历史分支路线与实验演进见 [直连分支演进记录](docs/development/DIRECT-BRANCHES.md)，仅作历史追溯，不代表当前产品状态。
- Release Notes 保持简短：列用户相关改动、必要依赖和已知限制；构建与协议细节链接到对应文档（见 [发布说明](docs/RELEASES.md)）。公开文档只写当前事实（AS IS）并使用仓库内相对链接，不登记本机私有目录或绝对路径。
- 公开源码仓库不携带第三方 WO Mic 驱动二进制（`.sys` / `.inf` / `.cat`）；安装与打包工具通过用户自备官方驱动目录构建或安装（用法见 [构建说明](docs/BUILD.md#自备驱动目录) 与 [Windows 接收端](client/README.md)）。

## Agent skills

### Issue tracker

Issues and specs live as local Markdown files under `.scratch/` in this repo. See [issue-tracker 说明](docs/agents/issue-tracker.md)。

### Triage labels

The repo uses the five default triage label strings. See [triage-labels 说明](docs/agents/triage-labels.md)。

### Domain docs

Single-context domain docs: `GLOSSARY.md` at the repo root (when present) and ADRs under `docs/adr/`; interaction baseline is kept in [UI-UX-INTERACTION-BASELINE](docs/development/UI-UX-INTERACTION-BASELINE.md). See [domain 说明](docs/agents/domain.md)。
