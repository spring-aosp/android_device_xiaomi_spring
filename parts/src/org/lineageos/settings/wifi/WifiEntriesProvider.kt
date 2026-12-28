/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.settings.wifi

import android.os.SystemProperties
import com.android.settingslib.drawer.CategoryKey
import com.android.settingslib.drawer.EntriesProvider
import com.android.settingslib.drawer.EntryController
import com.android.settingslib.drawer.SwitchController
import org.lineageos.settings.R

/** Adds the Wi-Fi channel width switch to Settings, under Network & internet. */
class WifiEntriesProvider : EntriesProvider() {

    override fun createEntryControllers(): List<EntryController> = listOf(Ht40Controller())

    // The driver reads its configuration once at boot, where init acts on this property.
    private class Ht40Controller : SwitchController() {

        override fun getSwitchKey() = KEY

        // SwitchController has a deprecated MetaData of its own, so name the base class.
        override fun getMetaData(): EntryController.MetaData = EntryController
            .MetaData(CategoryKey.CATEGORY_NETWORK)
            .setTitle(R.string.wifi_ht40_title)
            .setSummary(R.string.wifi_ht40_summary)
            .setIcon(R.drawable.ic_wifi_width)

        override fun isChecked() = SystemProperties.getBoolean(PROPERTY, false)

        override fun onCheckedChanged(checked: Boolean): Boolean {
            return runCatching { SystemProperties.set(PROPERTY, checked.toString()) }.isSuccess
        }

        override fun getErrorMessage(attemptedChecked: Boolean) = ""
    }

    private companion object {
        const val KEY = "wifi_ht40"
        const val PROPERTY = "persist.sys.xiaomiparts.wifi_ht40"
    }
}
