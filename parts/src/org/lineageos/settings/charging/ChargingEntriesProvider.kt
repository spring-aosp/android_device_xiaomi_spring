/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.settings.charging

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.os.SystemProperties
import com.android.settingslib.drawer.CategoryKey
import com.android.settingslib.drawer.EntriesProvider
import com.android.settingslib.drawer.EntryController
import com.android.settingslib.drawer.SwitchController
import org.lineageos.settings.R

/** Adds the bypass charging switch to Settings, under Battery. */
class ChargingEntriesProvider : EntriesProvider() {

    override fun createEntryControllers(): List<EntryController> =
        listOf(BypassController(requireContext()))

    // init writes the charger node when this property changes. The property is not
    // persisted, so the switch is off again after a restart.
    private class BypassController(private val context: Context) : SwitchController() {

        override fun getSwitchKey() = KEY

        // SwitchController has a deprecated MetaData of its own, so name the base class.
        override fun getMetaData(): EntryController.MetaData = EntryController
            .MetaData(CategoryKey.CATEGORY_BATTERY)
            .setTitle(R.string.bypass_charging_title)
            .setSummary(R.string.bypass_charging_summary)
            .setIcon(R.drawable.ic_bypass_charging)

        override fun isChecked() = SystemProperties.getBoolean(PROPERTY, false)

        override fun onCheckedChanged(checked: Boolean): Boolean {
            return runCatching { SystemProperties.set(PROPERTY, checked.toString()) }
                .onSuccess {
                    showNotification(checked)
                    BypassLockScreenText.update(context)
                    BypassLockScreenText.redraw(context)
                }
                .isSuccess
        }

        override fun getErrorMessage(attemptedChecked: Boolean) = ""

        // A reminder that stays while the switch is on. A restart clears it, like the switch.
        private fun showNotification(show: Boolean) {
            val manager = context.getSystemService(NotificationManager::class.java) ?: return
            if (!show) {
                manager.cancel(NOTIFICATION_ID)
                return
            }

            val channel = NotificationChannel(
                KEY,
                context.getString(R.string.bypass_charging_title),
                NotificationManager.IMPORTANCE_DEFAULT,
            ).apply { setSound(null, null) }
            manager.createNotificationChannel(channel)

            val openBattery = PendingIntent.getActivity(
                context,
                0,
                Intent(Intent.ACTION_POWER_USAGE_SUMMARY),
                PendingIntent.FLAG_IMMUTABLE,
            )
            manager.notify(
                NOTIFICATION_ID,
                Notification.Builder(context, KEY)
                    .setSmallIcon(R.drawable.ic_bypass_charging_notification)
                    .setContentTitle(context.getString(R.string.bypass_charging_notification_title))
                    .setContentText(context.getString(R.string.bypass_charging_notification_text))
                    .setContentIntent(openBattery)
                    .setOngoing(true)
                    .setVisibility(Notification.VISIBILITY_PUBLIC)
                    .build(),
            )
        }
    }

    companion object {
        internal const val PROPERTY = "sys.xiaomiparts.bypass_charging"
        private const val KEY = "bypass_charging"
        private const val NOTIFICATION_ID = 1001
    }
}
