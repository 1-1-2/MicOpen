package com.miclink.open

/**
 * 手机侧 GO 建组展示信息（SSID / 口令 / 建组频段提示）；不含任何凭据落盘。
 *
 * [passphrase] 为 null 表示系统在有限等待后仍未提供口令：界面只能显示组名与
 * “系统未提供口令”的明确说明，绝不能把空字符串当真实口令展示。
 */
data class DirectGroupCredential(
    val networkName: String,
    val passphrase: String?,
    val bandHint: String
)
