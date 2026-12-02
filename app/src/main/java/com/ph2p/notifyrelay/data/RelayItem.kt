package com.ph2p.notifyrelay.data

import org.json.JSONObject

/**
 * 一条待发送/已发送的中继记录。
 *
 * action = "new"    新通知
 * action = "remove" 通知被移除
 */
data class RelayItem(
    val id: String,
    val action: String,
    val packageName: String,
    val appName: String,
    val title: String,
    val content: String,
    val timestamp: Long
) {
    fun toJson(): JSONObject = JSONObject().apply {
        put("v", 1)
        put("type", "notification")
        put("action", action)
        put("id", id)
        put("packageName", packageName)
        put("appName", appName)
        put("title", title)
        put("content", content)
        put("timestamp", timestamp)
    }

    companion object {
        fun fromJson(o: JSONObject): RelayItem = RelayItem(
            id = o.optString("id"),
            action = o.optString("action", "new"),
            packageName = o.optString("packageName"),
            appName = o.optString("appName"),
            title = o.optString("title"),
            content = o.optString("content"),
            timestamp = o.optLong("timestamp")
        )
    }
}
