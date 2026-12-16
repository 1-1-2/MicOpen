package com.miclink.open

/** Only release a group attributable to this phone's selected connection. */
object DirectGroupOwnership {
    private fun usable(owner: String?) = !owner.isNullOrBlank() && owner != "02:00:00:00:00:00"
    fun foreign(selected: String?, owner: String?): Boolean =
        selected != null && usable(owner) && !selected.equals(owner, ignoreCase = true)

    fun mayLeave(selected: String?, knownInterface: String?, actualInterface: String?, owner: String?): Boolean {
        if (selected == null || actualInterface.isNullOrBlank() || foreign(selected, owner)) return false
        if (knownInterface != null) return knownInterface == actualInterface
        // A late join after cancellation needs positive identity evidence.
        return usable(owner) && selected.equals(owner, ignoreCase = true)
    }

    /**
     * GO 模式（手机建组）的清理归属：只移除本会话 createGroup 成功创建的组。
     *
     * - 未在本会话创建（既有组 / 无法确认归属）一律不移除（契约 §8）；
     * - 本会话创建但未记录接口时，当前组就是唯一候选，可移除；
     * - 记录过接口时必须与当前组接口一致，避免误删其它会话占用过的组。
     */
    fun mayRemoveCreated(createdInSession: Boolean, createdInterface: String?, actualInterface: String?): Boolean {
        if (!createdInSession || actualInterface.isNullOrBlank()) return false
        if (createdInterface.isNullOrBlank()) return true
        return createdInterface == actualInterface
    }
}
