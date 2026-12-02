package com.ph2p.notifyrelay.data

import android.content.Context
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/**
 * 待发送队列（落盘），蓝牙断开时通知先写到这里，重连后按 ACK 逐条清理。
 */
object PendingStore {

    private const val FILE_NAME = "pending.json"
    private const val MAX_SIZE = 300

    private val lock = Any()
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val items = ArrayList<RelayItem>()
    private var file: File? = null

    fun init(context: Context) {
        if (file != null) return
        synchronized(lock) {
            if (file != null) return
            val f = File(context.applicationContext.filesDir, FILE_NAME)
            file = f
            loadLocked(f)
        }
    }

    private fun loadLocked(f: File) {
        items.clear()
        if (!f.exists()) return
        runCatching {
            val arr = JSONArray(f.readText())
            for (i in 0 until arr.length()) {
                val o = arr.optJSONObject(i) ?: continue
                items.add(RelayItem.fromJson(o))
            }
        }
    }

    /** 入队；同 id + 同 action 的旧记录会被覆盖（Android 会重复回调同一条通知的更新）。 */
    fun add(item: RelayItem) {
        synchronized(lock) {
            items.removeAll { it.id == item.id && it.action == item.action }
            items.add(item)
            while (items.size > MAX_SIZE) items.removeAt(0)
        }
        persistAsync()
    }

    /** PC 确认收到后清理。 */
    fun remove(ids: Collection<String>) {
        if (ids.isEmpty()) return
        val idSet = ids.toHashSet()
        val changed = synchronized(lock) {
            items.removeAll { it.id in idSet }
        }
        if (changed) persistAsync()
    }

    fun snapshot(): List<RelayItem> = synchronized(lock) { ArrayList(items) }

    fun size(): Int = synchronized(lock) { items.size }

    fun clear() {
        synchronized(lock) { items.clear() }
        persistAsync()
    }

    private fun persistAsync() {
        scope.launch {
            runCatching { persist() }
        }
    }

    private fun persist() {
        val f = file ?: return
        val text = synchronized(lock) {
            val arr = JSONArray()
            items.forEach { arr.put(it.toJson()) }
            arr.toString()
        }
        runCatching { f.writeText(text) }
    }
}
