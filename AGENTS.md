# 维护者约定

CI 专用 OAuth 凭据已按作者明确授权完成安全迁移和接口验证，见 [凭据状态](docs/maintenance/CREDENTIALS.md#ci-oauth-配置与待办)。不再执行此前暂缓的新建凭据计划，也不重复迁移。

下一次需要实际启用 Tailscale 入网、Lab 调试或双机联调前，先向作者确认场景；如果本次任务已经明确授权相应场景，不重复询问。不要自行新建或撤销 OAuth 客户端。普通构建和不依赖 Tailscale 的自动测试可继续执行。

无线直连当前工作在 `feat/direct-diagnostics`（从 `2b34e6f` 分出，含建组诊断、Android 17 本地网络权限、Windows A/B 会话路径，以及本轮架构深化）。CI 通过和本地脚本通过都不代替作者实机复测；作者确认可用前不创建新 Release。已完成的真机验证范围与未覆盖边界见工作区根目录 `CURRENT-HANDOFF.md` 与 `verification/local-direct/WIFI-PHYSICAL-VERIFY-20261216.md`。后续 Release Notes 保持简短，列用户相关改动、必要依赖和已知限制；完整验证记录放文档链接。

历史分支路线（旧 `feat/wifi-direct`、`feat/wifi-direct-phone-initiated` 及其验证结论）见 docs/development/DIRECT-BRANCHES.md 与 DIRECT-DIAGNOSTICS.md，仅作对照，不代表当前状态。

## Agent skills

### Issue tracker

Issues and specs live as local Markdown files under `.scratch/` in this repo. See `docs/agents/issue-tracker.md`.

### Triage labels

The repo uses the five default triage label strings. See `docs/agents/triage-labels.md`.

### Domain docs

Single-context domain docs: `GLOSSARY.md` at the repo root and ADRs under `docs/adr/`. See `docs/agents/domain.md`.
