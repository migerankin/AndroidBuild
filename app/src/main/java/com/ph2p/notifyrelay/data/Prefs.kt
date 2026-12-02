package com.ph2p.notifyrelay.data

import android.annotation.SuppressLint
import android.content.Context
import android.content.SharedPreferences
import android.os.Build
import android.provider.Settings

/**
 * 简单配置存储（目标设备、服务开关）。
 */
object Prefs {

    private const val NAME = "phone_notify_prefs"
    private const val KEY_TARGET_MAC = "target_mac"
    private const val KEY_TARGET_NAME = "target_name"
    private const val KEY_SERVICE_ENABLED = "service_enabled"

    private var sp: SharedPreferences? = null
    private var appContext: Context? = null

    fun init(context: Context) {
        val ctx = context.applicationContext
        appContext = ctx
        sp = ctx.getSharedPreferences(NAME, Context.MODE_PRIVATE)
    }

    private val store: SharedPreferences
        get() = sp ?: error("Prefs 未初始化，请先调用 init()")

    val targetMac: String
        get() = store.getString(KEY_TARGET_MAC, null).orEmpty()

    val targetName: String
        get() = store.getString(KEY_TARGET_NAME, null).orEmpty()

    fun saveTarget(mac: String, name: String) {
        store.edit().putString(KEY_TARGET_MAC, mac).putString(KEY_TARGET_NAME, name).apply()
    }

    var serviceEnabled: Boolean
        get() = store.getBoolean(KEY_SERVICE_ENABLED, false)
        set(value) {
            store.edit().putBoolean(KEY_SERVICE_ENABLED, value).apply()
        }

    /** 供 hello 消息使用的本机标识。 */
    @SuppressLint("HardwareIds")
    val deviceName: String
        get() {
            val androidId = runCatching {
                Settings.Secure.getString(appContext?.contentResolver, Settings.Secure.ANDROID_ID)
            }.getOrNull().orEmpty()
            val base = "${Build.MANUFACTURER} ${Build.MODEL}".trim()
            return if (androidId.length >= 4) "$base#${androidId.takeLast(4)}" else base
        }
}
