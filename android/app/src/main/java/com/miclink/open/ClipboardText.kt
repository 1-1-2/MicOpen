package com.miclink.open

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context

/**
 * 真实系统剪贴板写入：只有 [ClipboardManager] 接受了这次写入才返回 true。
 *
 * 服务缺失、[SecurityException] 或其它异常都返回 false，让调用方如实提示
 * 「复制没有成功」，绝不假装已经复制。
 */
fun copyPlainText(context: Context, label: String, text: String): Boolean = try {
    val clipboard = context.getSystemService(ClipboardManager::class.java)
    if (clipboard == null) {
        false
    } else {
        clipboard.setPrimaryClip(ClipData.newPlainText(label, text))
        true
    }
} catch (t: Throwable) {
    AppLog.w("Clipboard", "系统剪贴板拒绝写入：${t.javaClass.simpleName}")
    false
}
