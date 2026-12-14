package com.adman234.hxbridge

import android.view.View
import android.view.WindowInsets

/** Keeps a full-window view clear of the status bar, camera hole, navigation bar and keyboard. */
fun View.padForSystemBars() = setOnApplyWindowInsetsListener { view, insets ->
    val i = insets.getInsets(
        WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout() or WindowInsets.Type.ime(),
    )
    view.setPadding(i.left, i.top, i.right, i.bottom)
    WindowInsets.CONSUMED
}
