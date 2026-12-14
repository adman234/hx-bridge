package com.adman234.hxbridge

import android.annotation.SuppressLint
import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.Intent
import android.content.pm.ActivityInfo
import android.content.pm.ShortcutInfo
import android.content.pm.ShortcutManager
import android.graphics.drawable.Icon
import android.net.Uri
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.view.inputmethod.InputMethodManager
import android.webkit.JsPromptResult
import android.webkit.JsResult
import android.webkit.RenderProcessGoneDetail
import android.webkit.ValueCallback
import android.webkit.WebChromeClient
import android.webkit.WebResourceError
import android.webkit.WebResourceRequest
import android.webkit.WebView
import android.webkit.WebViewClient
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import android.window.OnBackInvokedDispatcher
import java.net.InetAddress
import java.net.Inet4Address
import java.net.InetSocketAddress
import java.net.Socket
import java.util.concurrent.Executors

/** The bridge's own page, full window, with a connect screen for when the bridge can't be reached. */
class MainActivity : Activity() {
    private lateinit var prefs: Prefs
    private lateinit var web: WebView
    private lateinit var connect: View
    private lateinit var form: View
    private lateinit var status: TextView
    private lateinit var field: EditText
    private lateinit var route: WifiRoute
    private lateinit var finder: Finder

    private val ui = Handler(Looper.getMainLooper())
    private val background = Executors.newCachedThreadPool()
    private val pageScript by lazy { assets.open("page.js").bufferedReader().use { it.readText() } }

    private lateinit var address: Address
    /** Bridges seen on this Wi-Fi: name to IP address and port. */
    private val found = sortedMapOf<String, Pair<String, Int>>()
    /** Counts connection attempts, so a late answer from an old one is ignored. */
    private var attempt = 0
    private var started = false
    /** The page is on screen. Otherwise the connect screen is. */
    private var showing = false
    private var loadFailed = false
    private var filePick: ValueCallback<Array<Uri>>? = null

    private val retry = Runnable { open() }
    private val showForm = Runnable { form.visibility = View.VISIBLE }
    private val giveUp = Runnable { fail() }

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        setContentView(R.layout.main)
        findViewById<View>(R.id.root).padForSystemBars()
        prefs = Prefs(this)
        address = prefs.address
        route = WifiRoute(this)
        finder = Finder(this, { it.startsWith("hx", true) || it.equals(address.label, true) }, ::onFound)

        web = findViewById(R.id.web)
        connect = findViewById(R.id.connect)
        form = findViewById(R.id.form)
        status = findViewById(R.id.status)
        field = findViewById(R.id.address)
        field.setOnEditorActionListener { _, _, _ -> useTyped(); true }
        findViewById<Button>(R.id.go).setOnClickListener { useTyped() }
        findViewById<Button>(R.id.settings).setOnClickListener { openSettings() }

        setUpWebView()
        onBackInvokedDispatcher.registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, ::back)
        addShortcut()
    }

    /** "App settings" on a long press of the app's icon, which works without the page. */
    private fun addShortcut() {
        val main = Intent(Intent.ACTION_MAIN, null, this, MainActivity::class.java)
        val settings = Intent(Intent.ACTION_VIEW, null, this, SettingsActivity::class.java)
        getSystemService(ShortcutManager::class.java).dynamicShortcuts = listOf(
            ShortcutInfo.Builder(this, "settings")
                .setShortLabel(getString(R.string.settings_title))
                .setIcon(Icon.createWithResource(this, R.drawable.ic_settings))
                .setIntents(arrayOf(main, settings))
                .build(),
        )
    }

    override fun onStart() {
        super.onStart()
        started = true
        route.start()
        applyScreenSettings()
        val changed = address != prefs.address
        address = prefs.address
        if (changed || reload || !showing) {
            reload = false
            open()
        } else {
            web.evaluateJavascript("window.__hx&&__hx.resume()", null)
        }
    }

    override fun onStop() {
        super.onStop()
        started = false
        attempt++
        ui.removeCallbacksAndMessages(null)
        finder.stop()
        // Not while a file is being picked: the page is about to upload it.
        if (showing && filePick == null) web.evaluateJavascript("window.__hx&&__hx.pause()", null)
        route.stop()
    }

    override fun onDestroy() {
        background.shutdownNow()
        web.destroy()
        super.onDestroy()
    }

    private fun applyScreenSettings() {
        window.run {
            val keepOn = WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
            if (prefs.keepOn) addFlags(keepOn) else clearFlags(keepOn)
            insetsController?.run {
                systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                if (prefs.fullScreen) hide(WindowInsets.Type.systemBars()) else show(WindowInsets.Type.systemBars())
            }
        }
        requestedOrientation =
            if (prefs.portrait) ActivityInfo.SCREEN_ORIENTATION_PORTRAIT else ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
    }

    // ---- Connecting ----

    /** Looks for the bridge at its saved address, then loads the page. */
    private fun open() {
        if (!started) return
        val mine = ++attempt
        val target = address
        val seenIp = found[target.label]?.first
        ui.removeCallbacks(retry)
        ui.removeCallbacks(giveUp)
        if (showing || connect.visibility != View.VISIBLE) {
            showing = false
            form.visibility = View.GONE
            connect.visibility = View.VISIBLE
        }
        if (form.visibility != View.VISIBLE) {
            status.text = getString(R.string.connecting, target)
            ui.postDelayed(showForm, 4000)
        }
        if (!field.hasFocus()) field.setText(target.toString())
        finder.start()
        background.execute {
            val url = reach(target, seenIp)
            ui.post {
                if (mine != attempt || !started) return@post
                if (url == null) {
                    fail()
                } else {
                    loadFailed = false
                    web.loadUrl(url)
                    // Reachable but not answering: a hung bridge, or something else at this address.
                    ui.postDelayed(giveUp, 20_000)
                }
            }
        }
    }

    /** The page's URL once something answers there, else null. Takes a few seconds at most. */
    private fun reach(target: Address, seenIp: String?): String? {
        val ips = buildList {
            if (target.isLocalName && seenIp != null) add(seenIp)
            runCatching { InetAddress.getAllByName(target.host) }.getOrNull()
                ?.filterIsInstance<Inet4Address>()?.forEach { add(it.hostAddress) }
        }
        val ip = ips.filterNotNull().distinct().firstOrNull { ip ->
            runCatching { Socket().use { it.connect(InetSocketAddress(ip, target.port), 2500) } }.isSuccess
        } ?: return null
        // The looked-up address saves the page (and its live connection) from asking again.
        return target.url(if (target.isLocalName) ip else null)
    }

    private fun fail() {
        attempt++
        showing = false
        web.stopLoading()
        ui.removeCallbacks(giveUp)
        ui.removeCallbacks(showForm)
        status.text = getString(R.string.unreachable, address)
        form.visibility = View.VISIBLE
        connect.visibility = View.VISIBLE
        if (started) {
            finder.start()
            ui.postDelayed(retry, 3000)
        }
    }

    private fun onFound(name: String, ip: String, port: Int) {
        if (found.put(name, ip to port) == ip to port) return
        findViewById<TextView>(R.id.foundTitle).setText(R.string.found)
        val list = findViewById<LinearLayout>(R.id.found)
        list.removeAllViews()
        found.forEach { (service, where) ->
            val button = layoutInflater.inflate(R.layout.found, list, false) as Button
            button.text = getString(R.string.found_item, service, where.first)
            button.setOnClickListener {
                // The name outlives a change of IP address; one that isn't a plain name can't be used.
                use(Address.parse("$service.local:${where.second}") ?: Address(where.first, where.second))
            }
            list.addView(button)
        }
        if (!showing && address.isLocalName && name.equals(address.label, true)) open()
    }

    private fun useTyped() {
        val typed = Address.parse(field.text.toString())
        if (typed == null) field.error = getString(R.string.address_bad) else use(typed)
    }

    private fun use(chosen: Address) {
        prefs.address = chosen
        address = chosen
        getSystemService(InputMethodManager::class.java).hideSoftInputFromWindow(field.windowToken, 0)
        field.clearFocus()
        field.setText(chosen.toString())
        form.visibility = View.GONE
        open()
    }

    private fun pageIsUp() {
        if (loadFailed || showing || !started) return
        showing = true
        ui.removeCallbacks(giveUp)
        ui.removeCallbacks(showForm)
        ui.removeCallbacks(retry)
        finder.stop()
        connect.visibility = View.GONE
        web.requestFocus()
    }

    // ---- The page ----

    @SuppressLint("SetJavaScriptEnabled") // It is the bridge's own page; other sites open in the browser.
    private fun setUpWebView() {
        web.setBackgroundColor(getColor(R.color.bg))
        web.overScrollMode = View.OVER_SCROLL_NEVER
        web.isVerticalScrollBarEnabled = false
        web.isHorizontalScrollBarEnabled = false
        // Holding a block's ✕ or a drag handle must not select text; text fields still can.
        web.isHapticFeedbackEnabled = false
        web.setOnLongClickListener { web.hitTestResult.type != WebView.HitTestResult.EDIT_TEXT_TYPE }
        web.settings.run {
            javaScriptEnabled = true
            domStorageEnabled = true
            setSupportZoom(false)
            allowFileAccess = false
            allowContentAccess = true // the files picked for an import
        }
        web.webViewClient = PageClient()
        web.webChromeClient = PageChrome()
    }

    private inner class PageClient : WebViewClient() {
        override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest): Boolean {
            val url = request.url
            if (url.scheme == "hxapp") {
                openSettings()
                return true
            }
            if (url.host == Uri.parse(view.url.orEmpty()).host) return false
            if (url.scheme == "http" || url.scheme == "https") {
                try {
                    startActivity(Intent(Intent.ACTION_VIEW, url))
                } catch (_: ActivityNotFoundException) {
                }
            }
            return true
        }

        override fun onPageCommitVisible(view: WebView, url: String) = pageIsUp()

        override fun onPageFinished(view: WebView, url: String) {
            if (loadFailed) return
            // A fresh start page has nothing to go back to (earlier failed tries, the old address).
            if (Uri.parse(url).path == "/") view.clearHistory()
            view.evaluateJavascript(pageScript, null)
        }

        override fun onReceivedError(view: WebView, request: WebResourceRequest, error: WebResourceError) {
            if (!request.isForMainFrame) return
            loadFailed = true
            fail()
        }

        override fun onRenderProcessGone(view: WebView, detail: RenderProcessGoneDetail): Boolean {
            recreate()
            return true
        }
    }

    private inner class PageChrome : WebChromeClient() {
        override fun onJsAlert(view: WebView, url: String, message: String, result: JsResult) =
            Dialogs.message(this@MainActivity, message, result, cancel = false)

        override fun onJsConfirm(view: WebView, url: String, message: String, result: JsResult) =
            Dialogs.message(this@MainActivity, message, result, cancel = true)

        override fun onJsPrompt(view: WebView, url: String, message: String, value: String?, result: JsPromptResult) =
            Dialogs.prompt(this@MainActivity, message, value, result)

        override fun onShowFileChooser(
            view: WebView, callback: ValueCallback<Array<Uri>>, params: FileChooserParams,
        ): Boolean {
            filePick?.onReceiveValue(null)
            filePick = callback
            // Endings such as .wav and .bin aren't file types Android knows how to filter by.
            val types = params.acceptTypes.flatMap { it.split(',') }.map(String::trim).filter { '/' in it }
            val pick = Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE)
                .setType(types.singleOrNull() ?: "*/*")
            try {
                @Suppress("DEPRECATION") startActivityForResult(pick, PICK_FILE)
            } catch (_: ActivityNotFoundException) {
                filePick = null
                Toast.makeText(this@MainActivity, R.string.no_file_app, Toast.LENGTH_LONG).show()
                return false
            }
            return true
        }
    }

    @Deprecated("The replacement needs a library this app doesn't otherwise use")
    override fun onActivityResult(request: Int, result: Int, data: Intent?) {
        if (request != PICK_FILE) return
        filePick?.onReceiveValue(data?.data?.takeIf { result == RESULT_OK }?.let { arrayOf(it) })
        filePick = null
    }

    /** Back closes what is open on the page, then goes back a page, then leaves the app running. */
    private fun back() {
        if (!showing) {
            moveTaskToBack(true)
            return
        }
        web.evaluateJavascript("!!window.__hx&&__hx.back()") { closed ->
            if (closed == "true") return@evaluateJavascript
            if (web.canGoBack()) web.goBack() else moveTaskToBack(true)
        }
    }

    private fun openSettings() = startActivity(Intent(this, SettingsActivity::class.java))

    companion object {
        private const val PICK_FILE = 1

        /** Set by the settings screen: load the page again, for after a firmware update. */
        var reload = false
    }
}
