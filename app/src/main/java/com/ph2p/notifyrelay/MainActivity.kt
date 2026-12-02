package com.ph2p.notifyrelay

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import android.view.View
import android.widget.ArrayAdapter
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.NotificationManagerCompat
import androidx.core.content.ContextCompat
import com.ph2p.notifyrelay.data.LogBus
import com.ph2p.notifyrelay.data.PendingStore
import com.ph2p.notifyrelay.data.Prefs
import com.ph2p.notifyrelay.databinding.ActivityMainBinding

class MainActivity : AppCompatActivity() {

    private lateinit var binding: ActivityMainBinding
    private var bondedDevices: List<BluetoothDevice> = emptyList()
    private val logLines = ArrayDeque<String>()

    private val logListener: (String) -> Unit = { line ->
        runOnUiThread { appendLog(line) }
    }

    private val stateListener: (String) -> Unit = { state ->
        runOnUiThread { renderState(state) }
    }

    private val permissionLauncher =
        registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { result ->
            if (result[Manifest.permission.BLUETOOTH_CONNECT] == true) {
                loadDevices()
            } else {
                toast("未授予蓝牙权限，无法列出已配对设备")
            }
        }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        binding = ActivityMainBinding.inflate(layoutInflater)
        setContentView(binding.root)

        Prefs.init(this)
        PendingStore.init(this)
        LogBus.addListener(logListener)
        RelayService.stateListeners.add(stateListener)

        binding.btnPermission.setOnClickListener {
            startActivity(Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS))
        }
        binding.btnRefresh.setOnClickListener { loadDevices() }
        binding.btnStart.setOnClickListener { startRelay() }
        binding.btnStop.setOnClickListener { stopRelay() }
        binding.btnClearPending.setOnClickListener {
            PendingStore.clear()
            toast("已清空待发送缓存")
        }

        LogBus.snapshot().forEach { logLines.addLast(it) }
        renderLog()
    }

    override fun onResume() {
        super.onResume()
        updatePermissionUi()
        renderState(if (RelayService.isRunning()) RelayService.state else "未启动")
        loadDevices()
    }

    override fun onDestroy() {
        LogBus.removeListener(logListener)
        RelayService.stateListeners.remove(stateListener)
        super.onDestroy()
    }

    // ------------------------------------------------------------------ 权限

    private fun isNotificationAccessEnabled(): Boolean =
        NotificationManagerCompat.getEnabledListenerPackages(this).contains(packageName)

    private fun hasBluetoothPermission(): Boolean =
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            ContextCompat.checkSelfPermission(this, Manifest.permission.BLUETOOTH_CONNECT) ==
                PackageManager.PERMISSION_GRANTED
        } else {
            true
        }

    private fun requestPermissionsIfNeeded() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val missing = mutableListOf<String>()
            if (!hasBluetoothPermission()) missing.add(Manifest.permission.BLUETOOTH_CONNECT)
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
                ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) !=
                PackageManager.PERMISSION_GRANTED
            ) {
                missing.add(Manifest.permission.POST_NOTIFICATIONS)
            }
            if (missing.isNotEmpty()) permissionLauncher.launch(missing.toTypedArray())
        }
    }

    private fun updatePermissionUi() {
        val granted = isNotificationAccessEnabled()
        binding.tvPermission.text = if (granted) "通知访问权限：已授予" else "通知访问权限：未授予"
        binding.btnPermission.text = if (granted) "查看设置" else "去授权"
    }

    // ------------------------------------------------------------------ 设备

    @SuppressLint("MissingPermission")
    private fun loadDevices() {
        if (!hasBluetoothPermission()) {
            requestPermissionsIfNeeded()
            return
        }
        val adapter = (getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager).adapter
        if (adapter == null) {
            appendLog("本机不支持蓝牙")
            return
        }
        if (!adapter.isEnabled) {
            appendLog("蓝牙未开启，请先打开系统蓝牙")
            return
        }

        bondedDevices = runCatching { adapter.bondedDevices?.toList().orEmpty() }.getOrDefault(emptyList())
        val labels = bondedDevices.map { "${it.name ?: "未知设备"}  (${it.address})" }
        val spinnerAdapter = ArrayAdapter(
            this,
            android.R.layout.simple_spinner_item,
            labels
        )
        spinnerAdapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item)
        binding.spinnerDevice.adapter = spinnerAdapter

        val savedMac = Prefs.targetMac
        val index = bondedDevices.indexOfFirst { it.address == savedMac }
        if (index >= 0) binding.spinnerDevice.setSelection(index)

        if (bondedDevices.isEmpty()) {
            appendLog("没有已配对设备，请先在系统蓝牙设置中配对你的电脑")
        }
    }

    // ------------------------------------------------------------------ 控制

    @SuppressLint("MissingPermission")
    private fun startRelay() {
        if (!hasBluetoothPermission()) {
            requestPermissionsIfNeeded()
            return
        }
        val device = bondedDevices.getOrNull(binding.spinnerDevice.selectedItemPosition)
        if (device == null) {
            toast("请先在系统蓝牙设置中与电脑配对，再点“刷新已配对设备”")
            return
        }
        if (!isNotificationAccessEnabled()) {
            toast("尚未授予通知访问权限，当前不会同步任何通知")
        }
        Prefs.saveTarget(device.address, device.name ?: device.address)
        Prefs.serviceEnabled = true
        RelayService.start(this)
        appendLog("启动中继 -> ${Prefs.targetName}")
        renderState(RelayService.state)
    }

    private fun stopRelay() {
        Prefs.serviceEnabled = false
        RelayService.stop(this)
        appendLog("已停止中继")
        renderState("未启动")
    }

    // ------------------------------------------------------------------ UI

    private fun renderState(state: String) {
        binding.tvState.text = "服务状态：$state"
        val running = RelayService.isRunning()
        binding.btnStart.isEnabled = !running
        binding.btnStop.isEnabled = running
    }

    private fun appendLog(line: String) {
        logLines.addLast(line)
        while (logLines.size > 200) logLines.removeFirst()
        renderLog()
    }

    private fun renderLog() {
        binding.tvLog.text = logLines.joinToString("\n")
        binding.scrollLog.post {
            binding.scrollLog.fullScroll(View.FOCUS_DOWN)
        }
    }

    private fun toast(message: String) {
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show()
    }
}
