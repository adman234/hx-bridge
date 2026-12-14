package com.adman234.hxbridge

import android.content.Context
import kotlin.properties.ReadWriteProperty
import kotlin.reflect.KProperty

/** Everything the app remembers. */
class Prefs(context: Context) {
    private val store = context.getSharedPreferences("app", Context.MODE_PRIVATE)

    /** The name a bridge has out of the box, so a first start usually just connects. */
    var address: Address
        get() = store.getString("address", null)?.let(Address::parse) ?: Address("hx-bridge.local")
        set(value) = store.edit().putString("address", value.toString()).apply()

    var keepOn by flag("keepOn", true)
    var fullScreen by flag("fullScreen", false)
    var portrait by flag("portrait", false)

    private fun flag(key: String, default: Boolean) = object : ReadWriteProperty<Prefs, Boolean> {
        override fun getValue(thisRef: Prefs, property: KProperty<*>) = store.getBoolean(key, default)
        override fun setValue(thisRef: Prefs, property: KProperty<*>, value: Boolean) =
            store.edit().putBoolean(key, value).apply()
    }
}
