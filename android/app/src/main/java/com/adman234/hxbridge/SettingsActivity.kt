package com.adman234.hxbridge

import android.app.Activity
import android.os.Bundle
import android.widget.Button
import android.widget.EditText
import android.widget.Switch
import android.widget.TextView

class SettingsActivity : Activity() {
    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        setContentView(R.layout.settings)
        findViewById<android.view.View>(R.id.root).padForSystemBars()
        val prefs = Prefs(this)

        val address = findViewById<EditText>(R.id.address)
        if (state == null) address.setText(prefs.address.toString())
        fun save() {
            val typed = Address.parse(address.text.toString())
            if (typed == null) {
                address.error = getString(R.string.address_bad)
            } else {
                prefs.address = typed
                finish()
            }
        }
        address.setOnEditorActionListener { _, _, _ -> save(); true }
        findViewById<Button>(R.id.save).setOnClickListener { save() }
        findViewById<android.view.View>(R.id.back).setOnClickListener { finish() }
        findViewById<Button>(R.id.reload).setOnClickListener {
            MainActivity.reload = true
            finish()
        }

        toggle(R.id.keepOn, prefs.keepOn) { prefs.keepOn = it }
        toggle(R.id.fullScreen, prefs.fullScreen) { prefs.fullScreen = it }
        toggle(R.id.portrait, prefs.portrait) { prefs.portrait = it }

        val version = packageManager.getPackageInfo(packageName, 0).versionName
        findViewById<TextView>(R.id.version).text = getString(R.string.version, version)
    }

    private fun toggle(id: Int, on: Boolean, set: (Boolean) -> Unit) = findViewById<Switch>(id).run {
        isChecked = on
        setOnCheckedChangeListener { _, checked -> set(checked) }
    }
}
