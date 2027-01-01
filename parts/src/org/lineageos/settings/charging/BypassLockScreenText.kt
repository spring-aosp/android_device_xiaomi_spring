/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.settings.charging

import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.om.OverlayManager
import android.os.BatteryManager
import android.os.ResultReceiver
import android.os.ServiceManager
import android.os.SystemProperties
import android.os.UserHandle
import android.util.Log
import java.io.FileInputStream
import java.io.FileOutputStream
import java.util.concurrent.Executors

/**
 * Turns on the overlay that makes the lock screen say "Bypass charging on" instead of
 * "Charging" while the bypass charging switch is on.
 */
object BypassLockScreenText {
    private const val TAG = "XiaomiParts"
    private const val OVERLAY = "com.android.systemui.spring.bypass"

    // Time for a change to reach the charger node, or SystemUI.
    private const val SETTLE_MS = 1000L

    private val executor = Executors.newSingleThreadExecutor()

    // Android remembers overlays across restarts and the switch is off again after one,
    // so this also runs at boot.
    @JvmStatic
    fun update(context: Context) {
        val manager = context.getSystemService(OverlayManager::class.java) ?: return
        val enabled = SystemProperties.getBoolean(ChargingEntriesProvider.PROPERTY, false)
        runCatching { manager.setEnabled(OVERLAY, enabled, UserHandle.CURRENT) }
            .onFailure { Log.w(TAG, "Failed to change the lock screen text", it) }
    }

    // SystemUI only rewrites the lock screen text when the phone is plugged in or the
    // percentage changes, and flipping the switch does neither. Android is told that the
    // cable was pulled and put back, so the text changes at once.
    fun redraw(context: Context) {
        val battery = context.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
        if ((battery?.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) ?: 0) == 0) return

        executor.execute {
            runCatching {
                // Read the new charging status before the text is written again.
                Thread.sleep(SETTLE_MS)
                batteryCommand("get", "-f", "status")
                try {
                    batteryCommand("unplug")
                    Thread.sleep(SETTLE_MS)
                } finally {
                    // Always go back to the real battery state.
                    batteryCommand("reset")
                }
            }.onFailure { Log.w(TAG, "Failed to redraw the lock screen text", it) }
        }
    }

    // The same as "cmd battery", which has no other interface for apps.
    private fun batteryCommand(vararg args: String) {
        val service = ServiceManager.getService("battery") ?: return
        FileInputStream("/dev/null").use { input ->
            FileOutputStream("/dev/null").use { output ->
                service.shellCommand(
                    input.fd, output.fd, output.fd, arrayOf(*args), null, ResultReceiver(null)
                )
            }
        }
    }
}
