package com.ph2p.notifyrelay

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat
import com.ph2p.notifyrelay.bluetooth.RelayClient
import com.ph2p.notifyrelay.data.LogBus
import com.ph2p.notifyrelay.data.PendingStore
import com.ph2p.notifyrelay.data.Prefs
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import java.util.concurrent.CopyOnWriteArrayList

/**
 * 前台服务：持有蓝牙长连接，断线由 [RelayClient] 自动重连。
 */
class RelayService : Service() {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private var client: RelayClient? = null

    override fun onCreate() {
        super.onCreate()
        instance = this
        Prefs.init(this)
        PendingStore.init(this)
        createChannel()
        startForegroundCompat(buildNotification("准备连接…"))

        val mac = Prefs.targetMac
        if (mac.isEmpty()) {
            LogBus.add("Service", "没有配置目标电脑，服务退出")
            stopSelf()
            return
        }

        client = RelayClient(
            scope = scope,
            mac = mac,
            deviceName = Prefs.targetName.ifEmpty { mac },
            onState = { newState -> publishState(newState) }
        ).also { it.start() }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            stopSelf()
            return START_NOT_STICKY
        }
        return START_STICKY
    }

    override fun onDestroy() {
        client?.stop()
        client = null
        scope.cancel()
        if (instance === this) {
            instance = null
            Prefs.serviceEnabled = false
            publishState("未启动", updateNotification = false)
        }
        runCatching { ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE) }
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun publishState(newState: String, updateNotification: Boolean = true) {
        state = newState
        stateListeners.forEach { runCatching { it(newState) } }
        if (updateNotification) {
            startForegroundCompat(buildNotification(newState))
        }
    }

    private fun startForegroundCompat(notification: Notification) {
        val type = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
        } else {
            0
        }
        runCatching { ServiceCompat.startForeground(this, NOTIFY_ID, notification, type) }
    }

    private fun buildNotification(text: String): Notification {
        val intent = Intent(this, MainActivity::class.java)
        val flags = PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        val pending = PendingIntent.getActivity(this, 0, intent, flags)
        return NotificationCompat.Builder(this, CHANNEL_ID)
            .setSmallIcon(R.drawable.ic_stat_relay)
            .setContentTitle("手机通知中继")
            .setContentText(text)
            .setContentIntent(pending)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setPriority(NotificationCompat.PRIORITY_LOW)
            .build()
    }

    private fun createChannel() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val manager = getSystemService(NotificationManager::class.java) ?: return
        if (manager.getNotificationChannel(CHANNEL_ID) != null) return
        val channel = NotificationChannel(CHANNEL_ID, "中继状态", NotificationManager.IMPORTANCE_LOW)
        channel.setShowBadge(false)
        manager.createNotificationChannel(channel)
    }

    companion object {
        const val ACTION_STOP = "com.ph2p.notifyrelay.action.STOP"
        private const val CHANNEL_ID = "relay_status"
        private const val NOTIFY_ID = 1001

        @Volatile
        var state: String = "未启动"
            private set

        val stateListeners = CopyOnWriteArrayList<(String) -> Unit>()

        @Volatile
        private var instance: RelayService? = null

        fun isRunning(): Boolean = instance != null

        fun start(context: Context) {
            Prefs.init(context)
            PendingStore.init(context)
            ContextCompat.startForegroundService(context, Intent(context, RelayService::class.java))
        }

        fun stop(context: Context) {
            context.stopService(Intent(context, RelayService::class.java))
        }

        /** 有新通知入队后调用，已连接时会立刻推送。 */
        fun onItemQueued() {
            instance?.client?.wake()
        }
    }
}
