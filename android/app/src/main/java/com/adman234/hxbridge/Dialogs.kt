package com.adman234.hxbridge

import android.app.Activity
import android.app.AlertDialog
import android.text.InputType
import android.webkit.JsPromptResult
import android.webkit.JsResult
import android.widget.EditText
import android.widget.FrameLayout

/** The page's alert(), confirm() and prompt() as ordinary app dialogs, without the web address on top. */
object Dialogs {
    fun message(activity: Activity, text: String, result: JsResult, cancel: Boolean): Boolean {
        val dialog = AlertDialog.Builder(activity)
            .setMessage(text)
            .setPositiveButton(android.R.string.ok) { _, _ -> result.confirm() }
            .setOnCancelListener { result.cancel() }
        if (cancel) dialog.setNegativeButton(android.R.string.cancel) { _, _ -> result.cancel() }
        dialog.show()
        return true
    }

    fun prompt(activity: Activity, text: String, value: String?, result: JsPromptResult): Boolean {
        val field = EditText(activity).apply {
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
            setText(value.orEmpty())
            selectAll()
        }
        val side = (20 * activity.resources.displayMetrics.density).toInt()
        val box = FrameLayout(activity).apply { setPadding(side, 0, side, 0); addView(field) }
        val dialog = AlertDialog.Builder(activity)
            .setMessage(text)
            .setView(box)
            .setPositiveButton(android.R.string.ok) { _, _ -> result.confirm(field.text.toString()) }
            .setNegativeButton(android.R.string.cancel) { _, _ -> result.cancel() }
            .setOnCancelListener { result.cancel() }
            .show()
        field.setOnEditorActionListener { _, _, _ ->
            result.confirm(field.text.toString())
            dialog.dismiss()
            true
        }
        field.requestFocus()
        dialog.window?.setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE)
        return true
    }
}
