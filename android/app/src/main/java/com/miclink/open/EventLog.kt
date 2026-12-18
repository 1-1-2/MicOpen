package com.miclink.open

import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.ArrayDeque
import java.util.Locale

/** Process-local bounded log. No Context, Activity, disk or logcat dependency. */
class EventLog(
    private val maxEntries: Int = 300,
    private val maxCharacters: Int = 64 * 1024,
    private val clock: () -> Long = System::currentTimeMillis
) {
    data class Snapshot(val version: Long, val text: String, val count: Int, val dropped: Long)
    private val entries = ArrayDeque<String>()
    private var characters = 0
    private var version = 0L
    private var dropped = 0L
    private var cached = Snapshot(0, "", 0, 0)
    private val format = DateTimeFormatter.ofPattern("HH:mm:ss.SSS", Locale.ROOT).withZone(ZoneId.systemDefault())

    init { require(maxEntries > 0 && maxCharacters >= 128) }

    /** 与「排查」错误详情共用同一份敏感值遮盖规则。 */
    fun sanitize(value: String): String = SecretScrubber.sanitize(value)

    @Synchronized
    fun append(level: String, tag: String, message: String) {
        val safe = sanitize(message).replace('\r', ' ').replace('\n', ' ').take(512)
        val line = "${format.format(Instant.ofEpochMilli(clock()))} ${level.take(5)} ${tag.take(40)} · $safe"
        // Keep even a single very long entry within the total character budget.
        val bounded = line.take(maxCharacters - 1)
        entries.addLast(bounded)
        characters += bounded.length + 1
        while (entries.size > maxEntries || characters > maxCharacters) {
            characters -= entries.removeFirst().length + 1
            dropped++
        }
        version++
    }

    @Synchronized
    fun clear(): Snapshot {
        entries.clear()
        characters = 0
        dropped = 0
        version++
        return snapshot()
    }

    @Synchronized
    fun snapshot(): Snapshot {
        if (cached.version != version) cached = Snapshot(version, entries.joinToString("\n"), entries.size, dropped)
        return cached
    }
}
