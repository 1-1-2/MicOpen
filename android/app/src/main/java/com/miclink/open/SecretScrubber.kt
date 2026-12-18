package com.miclink.open

/**
 * 统一遮盖日志与错误详情里的敏感值（口令、密码、token、Authorization 等）。
 *
 * 纯 JVM，不依赖 Android；[EventLog] 的写入清洗与 [Troubleshooting] 的错误详情
 * 共用这一份规则，避免「日志里遮了、错误详情里却露出来」。
 */
object SecretScrubber {
    private val authorization = Regex("""(?i)\bauthorization\s*[:=：]\s*[^\r\n]+""")
    private val privateValue = Regex(
        """(?i)(passphrase|passwd|password|pwd|pass|psk|pin|secret|token|authorization|keymaterial|口令|密码)\s*[:=：]\s*(?:"[^"]*"|'[^']*'|[^\s,;，；]+)"""
    )
    private val credential = Regex("""(?:github_pat_|gh[pousr]_|tskey-)[A-Za-z0-9_-]{8,}""")

    fun sanitize(value: String): String {
        val withoutAuthorization = authorization.replace(value, "Authorization=[已隐藏]")
        val withoutValues = privateValue.replace(withoutAuthorization) {
            "${it.groupValues[1]}=[已隐藏]"
        }
        return credential.replace(withoutValues, "[已隐藏]")
    }
}
