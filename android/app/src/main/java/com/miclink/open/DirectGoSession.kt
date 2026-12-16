package com.miclink.open

/**
 * 手机 GO 建组路径的纯逻辑（可脱离 Android framework 单元测试）。
 *
 * 复用 [DirectAttempt] 的串行检查 / 单次交付 / 20 秒等地址期限；组归属与清理沿用
 * [DirectGroupOwnership]。与现有 [WifiDirectTransport]（手机做组客户端 connect 到电脑）
 * 是并存的两条方向，本类不改写旧路径。
 */
class DirectGoSession(private val attempt: DirectAttempt) {
    enum class Stage { IDLE, CHECKING_EXISTING, CREATING, WAITING_IP, READY, CLOSED }

    var stage = Stage.IDLE
        private set
    var createdInSession = false
        private set
    private var createdInterface: String? = null

    /** requestGroupInfo 之前：进入"检查既有组"阶段（不接管既有组）。 */
    fun start(): Boolean {
        if (stage != Stage.IDLE) return false
        if (!attempt.begin()) return false
        stage = Stage.CHECKING_EXISTING
        return true
    }

    /** 存在既有组：不接管，直接失败并关闭。 */
    fun existingGroupFound(): Boolean = abortFrom(Stage.CHECKING_EXISTING)

    /** 无既有组：发起公开 API 无参 createGroup。 */
    fun createRequested(): Boolean {
        if (stage != Stage.CHECKING_EXISTING) return false
        stage = Stage.CREATING
        return true
    }

    /** createGroup 失败回调：清理并终止。 */
    fun createRejected(): Boolean = abortFrom(Stage.CREATING)

    /** createGroup 成功回调：进入等地址阶段，返回用于单次交付的 token。 */
    fun createSucceeded(): Long? {
        if (stage != Stage.CREATING) return null
        val token = attempt.inspect() ?: return null
        createdInSession = true
        stage = Stage.WAITING_IP
        attempt.group(token)
        // 释放本次检查占用，后续 inspect() 才能取得新的 token 轮询等地址。
        attempt.inspected(token)
        return token
    }

    /** 系统把手机判成组客户端：与 GO 方向不符，清理。 */
    fun roleRejected(): Boolean = abortFrom(Stage.WAITING_IP)

    /** 记录观察到的组接口（用于关闭时只移除本会话创建的组）。 */
    fun groupObserved(token: Long, interfaceName: String?) {
        if (attempt.current(token) && stage == Stage.WAITING_IP) createdInterface = interfaceName
    }

    fun ipTimedOut(token: Long): Boolean =
        stage == Stage.WAITING_IP && attempt.current(token) && attempt.ipTimedOut()

    /** 真实组接口 IPv4 就绪：单次交付给控制层（重复回调不会重复交付）。 */
    fun ready(token: Long): Boolean {
        if (stage != Stage.WAITING_IP) return false
        if (!attempt.deliver(token)) return false
        stage = Stage.READY
        return true
    }

    fun close() {
        stage = Stage.CLOSED
        attempt.close()
    }

    /** 停止时是否可移除当前组：只移除本会话 createGroup 成功创建的组。 */
    fun mayRemoveCreated(actualInterface: String?): Boolean =
        DirectGroupOwnership.mayRemoveCreated(createdInSession, createdInterface, actualInterface)

    private fun abortFrom(expected: Stage): Boolean {
        if (stage != expected) return false
        close()
        return true
    }
}
