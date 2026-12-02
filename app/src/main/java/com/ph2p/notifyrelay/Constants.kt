package com.ph2p.notifyrelay

import java.util.UUID

/**
 * 手机端与 PC 端必须保持一致的常量。
 */
object Constants {

    /** RFCOMM 服务 UUID，PC 端监听同一个 UUID。 */
    val SERVICE_UUID: UUID = UUID.fromString("7e400001-5c9a-4d3b-9f0e-2a6b8c1d4e70")

    /** 单帧最大字节数（防御性上限）。 */
    const val MAX_FRAME = 256 * 1024

    /** 心跳间隔。 */
    const val PING_INTERVAL_MS = 20_000L

    /** 超过该时间没收到任何数据则判定连接已死。 */
    const val IDLE_TIMEOUT_MS = 75_000L
}
