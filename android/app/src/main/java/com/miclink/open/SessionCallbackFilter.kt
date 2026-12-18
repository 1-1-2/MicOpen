package com.miclink.open

/**
 * 服务回调的会话代次过滤（纯 JVM，不依赖 Android）。
 *
 * 停止后可立即再次开始：每次开始都申请新的非零代次，服务的状态 / 电平 / 错误回调
 * 都携带发起时的代次；旧代次的迟到或重复回调一律丢弃，不能把旧会话的成功、错误
 * 或电平写进新会话。
 *
 * 绑定服务时的快照（[adoptBound]）是权威事实：后台期间服务可能已经停止、重建，
 * 或仍在运行；重新绑定时以服务报告为准。但用户刚点「开始采集」、新会话尚未在
 * 服务里生效时，旧绑定快照不得把乐观的启动中状态打回去。
 */
class SessionCallbackFilter(initialToken: Long = 0L) {

    /** 当前被界面接受的会话代次；0 = 没有会话（空闲服务或刚停止）。 */
    var currentToken: Long = initialToken
        private set

    /** 已发出开始请求、但还没收到新代次第一条回调时的代次；null = 不在启动等待中。 */
    var awaitingStartToken: Long? = null
        private set

    /** 用户请求开始新会话：先登记代次，之后只接受这个代次（以及新的绑定快照）。 */
    fun beginStart(token: Long) {
        require(token > 0L) { "会话代次必须为正数" }
        currentToken = token
        awaitingStartToken = token
    }

    /** 普通回调（状态 / 电平 / 错误 / 提示）是否属于当前会话。 */
    fun accept(token: Long): Boolean {
        if (token != currentToken) return false
        if (awaitingStartToken == token) awaitingStartToken = null
        return true
    }

    /** 会话结束（停止完成 / 服务丢失 / 错误屏回到准备）：之后旧代次回调全部失效。 */
    fun finish() {
        currentToken = 0L
        awaitingStartToken = null
    }

    /**
     * 采纳一次服务绑定快照。返回 true 表示快照已采纳为当前代次；返回 false 表示
     * 正等待新会话启动、这个快照属于旧的代次，应忽略。
     */
    fun adoptBound(token: Long): Boolean {
        val awaiting = awaitingStartToken
        if (awaiting != null && token != awaiting) return false
        currentToken = token
        awaitingStartToken = null
        return true
    }
}
