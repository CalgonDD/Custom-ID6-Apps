package com.calgondd.id6installer

import android.Manifest
import android.app.Activity
import android.content.pm.PackageManager
import android.graphics.Color
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.view.Gravity
import android.view.View
import android.view.WindowInsets
import android.view.WindowManager
import android.webkit.JavascriptInterface
import android.webkit.RenderProcessGoneDetail
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebView
import android.webkit.WebViewClient
import android.widget.FrameLayout
import android.widget.TextView
import androidx.webkit.WebViewAssetLoader

class MainActivity : Activity() {
    private lateinit var web: WebView
    private lateinit var cover: TextView
    /** The page can take events (EventPump keeps a car action's result until then). */
    @Volatile var pageReady = false
        private set

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val loader = WebViewAssetLoader.Builder().addPathHandler("/", PageHandler(this)).build()
        web = WebView(this)
        web.settings.javaScriptEnabled = true
        web.settings.domStorageEnabled = true // the page keeps its theme and language there
        web.settings.allowFileAccess = false
        web.settings.allowContentAccess = false
        web.webViewClient = object : WebViewClient() {
            // A car action that ended while the app was closed or still opening: its result goes to the page now, once.
            override fun onPageFinished(view: WebView, url: String) {
                pageReady = true
                EventPump.takeMissed()?.let { onInstallerEvent(it.first, it.second) }
            }

            // Android ended or updated the page's own process. Not handled, that ends the whole app, and the installer
            // working on the car runs in it: only the screen is made anew (EventPump keeps a result for the new page).
            override fun onRenderProcessGone(view: WebView, detail: RenderProcessGoneDetail): Boolean {
                pageReady = false
                recreate()
                return true
            }

            override fun shouldInterceptRequest(view: WebView, request: WebResourceRequest): WebResourceResponse? =
                loader.shouldInterceptRequest(request.url)

            // The page never leaves the app's own address; the guide (GitHub) and the Bavarian app's site open in the phone's browser.
            override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest): Boolean {
                if (request.url.host == Uri.parse(PAGE).host) return false
                if (request.url.scheme == "https" && request.url.host in listOf("github.com", "ssh.bavarian-aa.uk", "www.instagram.com", "tr.ee")) {
                    runCatching { startActivity(Intent(Intent.ACTION_VIEW, request.url)) }
                }
                return true
            }
        }
        web.addJavascriptInterface(NativeCalls(), "ID6Native")

        // Shown when the app is opened again while a car action started earlier is still running. The page under it
        // still gets the action's result, so on "idle" the cover just goes (no reload, which would wipe the result).
        EventPump.screen = this // before reading busy, so an "idle" from now on reaches this screen
        cover = TextView(this).apply {
            text = "Still working on your car…\nKeep the cable or Wi-Fi adapter connected."
            textSize = 20f
            gravity = Gravity.CENTER
            setTextColor(Color.WHITE)
            setBackgroundColor(Color.argb(235, 20, 22, 28))
            isClickable = true // nothing under it can be pressed
            visibility = if (EventPump.busy) View.VISIBLE else View.GONE
        }
        setContentView(FrameLayout(this).apply {
            // Android 15+ draws apps under the clock, camera hole, buttons and keyboard: keep everything clear of them.
            if (Build.VERSION.SDK_INT >= 35) {
                window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)
                setBackgroundColor(Color.rgb(20, 22, 28))
                setOnApplyWindowInsetsListener { v, insets ->
                    val edge = insets.getInsets(
                        WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout() or WindowInsets.Type.ime())
                    v.setPadding(edge.left, edge.top, edge.right, edge.bottom)
                    WindowInsets.CONSUMED
                }
            }
            addView(web)
            addView(cover, FrameLayout.LayoutParams(-1, -1))
        })
        web.loadUrl(PAGE)

        // Android 13+: the "Working on your car" notification needs this; without it the work still runs.
        if (Build.VERSION.SDK_INT >= 33 &&
            checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 1)
        }
    }

    override fun onDestroy() {
        if (EventPump.screen === this) EventPump.screen = null
        web.destroy()
        super.onDestroy()
    }

    // Back while the car is being worked on: the app goes to the background instead of closing its page, which is
    // what starts the removals after an install.
    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        if (EventPump.busy) moveTaskToBack(true) else super.onBackPressed()
    }

    /** Called on the event thread. */
    fun onInstallerEvent(kind: String, payloadJson: String) {
        when (kind) {
            "busy" -> {}
            "share" -> runOnUiThread { EventPump.diagnosticsZip?.let { Share.send(this, it) } }
            "idle" -> runOnUiThread { cover.visibility = View.GONE }
            "quit" -> runOnUiThread { finishAndRemoveTask() }   // the use-at-your-own-risk box was not agreed to
            else -> runOnUiThread { web.evaluateJavascript(Events.pageJs(kind, payloadJson), null) }
        }
    }

    private inner class NativeCalls {
        @JavascriptInterface
        fun call(name: String, argsJson: String): String {
            (application as App).enet.refresh()
            return Bridge.call(name, argsJson)
        }
    }

    companion object {
        const val PAGE = "https://appassets.androidplatform.net/web/index.html"
    }
}
