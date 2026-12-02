package com.ph2p.notifyrelay

import android.app.Notification
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import com.ph2p.notifyrelay.data.LogBus
import com.ph2p.notifyrelay.data.PendingStore
import com.ph2p.notifyrelay.data.Prefs
import com.ph2p.notifyrelay.data.RelayItem

/**
 * 通知监听：把其它 App 的通知整理成 JSON 交给蓝牙服务。
 */
class NotifyListenerService : NotificationListenerService() {

    private val appNames = HashMap<String, String>()
    private val lastContent = HashMap<String, String>()

    override fun onListenerConnected() {
        super.onListenerConnected()
        Prefs.init(this)
        PendingStore.init(this)
        LogBus.add("Listener", "通知监听已连接")
    }

    override fun onListenerDisconnected() {
        super.onListenerDisconnected()
        LogBus.add("Listener", "通知监听已断开，请在系统设置中重新授予")
    }

    override fun onNotificationPosted(sbn: StatusBarNotification?) {
        val sbn = sbn ?: return
        if (sbn.packageName == packageName) return

        val n = sbn.notification ?: return
        val flags = n.flags
        // 常驻通知（音乐播放、下载进度等）与分组摘要不转发
        if (flags and Notification.FLAG_ONGOING_EVENT != 0) return
        if (flags and Notification.FLAG_GROUP_SUMMARY != 0) return

        val extras = n.extras
        val title = extras.getCharSequence(Notification.EXTRA_TITLE)?.toString()?.trim().orEmpty()
        val content = (
            extras.getCharSequence(Notification.EXTRA_BIG_TEXT)
                ?: extras.getCharSequence(Notification.EXTRA_TEXT)
                ?: n.tickerText
            )?.toString()?.trim().orEmpty()

        if (title.isEmpty() && content.isEmpty()) return

        // 同一条通知被反复更新时（如微信连续消息）只发最后一次内容
        val signature = "$title|$content"
        if (lastContent[sbn.key] == signature) return
        lastContent[sbn.key] = signature
        if (lastContent.size > 200) lastContent.clear()

        val appName = appNameOf(sbn.packageName)
        val item = RelayItem(
            id = sbn.key,
            action = "new",
            packageName = sbn.packageName,
            appName = appName,
            title = title,
            content = content,
            timestamp = sbn.postTime
        )
        PendingStore.init(this)
        PendingStore.add(item)
        RelayService.onItemQueued()
        LogBus.add("Listener", "捕获 $appName · $title")
    }

    override fun onNotificationRemoved(sbn: StatusBarNotification?) {
        val sbn = sbn ?: return
        if (sbn.packageName == packageName) return
        PendingStore.init(this)
        PendingStore.add(
            RelayItem(
                id = sbn.key,
                action = "remove",
                packageName = sbn.packageName,
                appName = appNameOf(sbn.packageName),
                title = "",
                content = "",
                timestamp = System.currentTimeMillis()
            )
        )
        RelayService.onItemQueued()
    }

    private fun appNameOf(pkg: String): String = appNames.getOrPut(pkg) {
        runCatching {
            val pm = packageManager
            pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0)).toString()
        }.getOrDefault(pkg)
    }
}
