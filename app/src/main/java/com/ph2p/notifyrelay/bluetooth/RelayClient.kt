package com.ph2p.notifyrelay.bluetooth

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothSocket
import android.os.SystemClock
import com.ph2p.notifyrelay.Constants
import com.ph2p.notifyrelay.data.LogBus
import com.ph2p.notifyrelay.data.PendingStore
import com.ph2p.notifyrelay.data.Prefs
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import org.json.JSONObject
import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.IOException
import java.util.Collections

/**
 * 蓝牙 RFCOMM 客户端：主动连接 PC，维持长连接，断线自动重连并补发缓存通知。
 *
 * 帧格式：[4 字节大端长度][UTF-8 JSON]
 */
class RelayClient(
    private val scope: CoroutineScope,
    private val mac: String,
    private val deviceName: String,
    private val onState: (String) -> Unit
) {

    private val tag = "Bluetooth"

    @Volatile
    private var running = true

    @Volatile
    private var socket: BluetoothSocket? = null

    @Volatile
    private var output: DataOutputStream? = null

    @Volatile
    private var lastInbound = 0L

    private var loopJob: Job? = null

    private val writeMutex = Mutex()
    private val pumpMutex = Mutex()

    /** 本次会话已经发出的记录（action:id），重新连上会清空以便补发未确认的记录。 */
    private val sentKeys: MutableSet<String> = Collections.synchronizedSet(HashSet())

    fun start() {
        if (loopJob != null) return
        running = true
        loopJob = scope.launch { runLoop() }
    }

    fun stop() {
        running = false
        closeSocket()
        loopJob?.cancel()
        loopJob = null
        setState("已停止")
    }

    /** 有新记录入队，尽量立刻推给 PC。 */
    fun wake() {
        scope.launch {
            runCatching { pump() }
        }
    }

    private fun setState(state: String) {
        onState(state)
    }

    // ------------------------------------------------------------------ 主循环

    private suspend fun runLoop() {
        var attempt = 0
        while (running && scope.isActive) {
            var established = false
            try {
                setState("连接中…")
                val s = openSocket()
                socket = s
                output = DataOutputStream(s.outputStream)
                lastInbound = SystemClock.elapsedRealtime()
                sentKeys.clear()
                attempt = 0
                established = true
                setState("已连接")
                LogBus.add(tag, "已连接到 $deviceName ($mac)")
                runSession(s)
            } catch (e: CancellationException) {
                throw e
            } catch (t: Throwable) {
                LogBus.add(tag, "连接中断: ${t.javaClass.simpleName}: ${t.message}")
            } finally {
                closeSocket()
            }

            if (!running) break

            attempt++
            val waitMs = (2_000L * attempt).coerceAtMost(30_000L)
            setState(if (established) "已断开，${waitMs / 1000} 秒后重连" else "连接失败，${waitMs / 1000} 秒后重试")
            delay(waitMs)
        }
        setState("已停止")
    }

    private suspend fun runSession(s: BluetoothSocket) = coroutineScope {
        sendJson(
            JSONObject().apply {
                put("v", 1)
                put("type", "hello")
                put("deviceName", Prefs.deviceName)
                put("appVersion", "1.0.0")
            }
        )
        pump()

        val reader = launch { readLoop(s) }
        val pinger = launch { pingLoop(s) }
        try {
            reader.join()
        } finally {
            pinger.cancel()
            runCatching { s.close() }
        }
    }

    private suspend fun pingLoop(s: BluetoothSocket) {
        while (running) {
            delay(Constants.PING_INTERVAL_MS)
            if (SystemClock.elapsedRealtime() - lastInbound > Constants.IDLE_TIMEOUT_MS) {
                LogBus.add(tag, "心跳超时，准备重连")
                runCatching { s.close() }
                return
            }
            try {
                sendJson(
                    JSONObject().apply {
                        put("v", 1)
                        put("type", "ping")
                        put("ts", System.currentTimeMillis())
                    }
                )
            } catch (e: Exception) {
                LogBus.add(tag, "心跳发送失败: ${e.message}")
                runCatching { s.close() }
                return
            }
        }
    }

    private suspend fun readLoop(s: BluetoothSocket) {
        val input = DataInputStream(s.inputStream)
        try {
            while (running) {
                val len = input.readInt()
                if (len <= 0 || len > Constants.MAX_FRAME) throw IOException("非法帧长度 $len")
                val payload = ByteArray(len)
                input.readFully(payload)
                lastInbound = SystemClock.elapsedRealtime()
                handleFrame(String(payload, Charsets.UTF_8))
            }
        } catch (e: IOException) {
            LogBus.add(tag, "读取结束: ${e.message}")
        }
    }

    private fun handleFrame(text: String) {
        val obj = runCatching { JSONObject(text) }.getOrNull() ?: return
        when (obj.optString("type")) {
            "welcome" -> {
                LogBus.add(tag, "PC 已就绪: ${obj.optString("serverName")}")
            }

            "pong" -> Unit

            "ack" -> {
                val arr = obj.optJSONArray("ids") ?: return
                val ids = ArrayList<String>(arr.length())
                for (i in 0 until arr.length()) ids.add(arr.optString(i))
                if (ids.isNotEmpty()) {
                    ids.forEach {
                        sentKeys.remove("new:$it")
                        sentKeys.remove("remove:$it")
                    }
                    PendingStore.remove(ids)
                    LogBus.add(tag, "PC 已确认 ${ids.size} 条")
                }
            }
        }
    }

    // ------------------------------------------------------------------ 发送

    private suspend fun sendJson(obj: JSONObject) = writeMutex.withLock {
        val out = output ?: throw IOException("未连接")
        val payload = obj.toString().toByteArray(Charsets.UTF_8)
        out.writeInt(payload.size)
        out.write(payload)
        out.flush()
    }

    /** 把缓存中尚未确认的记录按顺序发出去。 */
    private suspend fun pump() {
        pumpMutex.withLock {
            val pending = PendingStore.snapshot()
            for (item in pending) {
                if (!running) return
                val key = "${item.action}:${item.id}"
                if (!sentKeys.add(key)) continue
                try {
                    sendJson(item.toJson())
                } catch (e: Exception) {
                    sentKeys.remove(key)
                    throw e
                }
                delay(20)
            }
        }
    }

    // ------------------------------------------------------------------ 连接

    @SuppressLint("MissingPermission")
    private fun openSocket(): BluetoothSocket {
        val adapter = BluetoothAdapter.getDefaultAdapter() ?: throw IOException("本机不支持蓝牙")
        if (!adapter.isEnabled) throw IOException("蓝牙未开启")
        runCatching { adapter.cancelDiscovery() }

        val device = adapter.getRemoteDevice(mac)

        // 1) 标准 SDP 方式
        var sdpSocket: BluetoothSocket? = null
        try {
            sdpSocket = device.createRfcommSocketToServiceRecord(Constants.SERVICE_UUID)
            sdpSocket.connect()
            return sdpSocket
        } catch (e: Exception) {
            LogBus.add(tag, "SDP 连接失败: ${e.message}，尝试兼容通道")
            runCatching { sdpSocket?.close() }
        }

        // 2) 部分机型（尤其国产 ROM）需要显式指定 channel
        for (channel in 1..3) {
            val fallback = try {
                device.javaClass
                    .getMethod("createRfcommSocket", Int::class.javaPrimitiveType)
                    .invoke(device, channel) as BluetoothSocket
            } catch (e: Exception) {
                null
            } ?: continue

            try {
                fallback.connect()
                LogBus.add(tag, "使用兼容通道 $channel 连接成功")
                return fallback
            } catch (e: Exception) {
                runCatching { fallback.close() }
            }
        }

        throw IOException("无法建立 RFCOMM 连接，请确认已配对且 PC 端已开始监听")
    }

    private fun closeSocket() {
        runCatching { socket?.close() }
        socket = null
        output = null
    }
}
