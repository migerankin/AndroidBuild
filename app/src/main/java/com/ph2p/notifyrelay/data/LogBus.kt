package com.ph2p.notifyrelay.data

import android.util.Log
import com.ph2p.notifyrelay.util.formatTime
import java.util.concurrent.CopyOnWriteArrayList

/**
 * 极简内存日志总线：Service 与 Activity 共享同一份日志，方便排查连接问题。
 */
object LogBus {

    private const val MAX_LINES = 300
    private const val TAG = "PhoneNotify"

    private val lines = ArrayDeque<String>()
    private val listeners = CopyOnWriteArrayList<(String) -> Unit>()

    fun add(tag: String, message: String) {
        val line = "${formatTime(System.currentTimeMillis())} [$tag] $message"
        Log.i(TAG, line)
        synchronized(lines) {
            lines.addLast(line)
            while (lines.size > MAX_LINES) lines.removeFirst()
        }
        listeners.forEach { runCatching { it(line) } }
    }

    fun snapshot(): List<String> = synchronized(lines) { lines.toList() }

    fun addListener(listener: (String) -> Unit) {
        listeners.add(listener)
    }

    fun removeListener(listener: (String) -> Unit) {
        listeners.remove(listener)
    }
}
