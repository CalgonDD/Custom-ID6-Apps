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
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebView
import android.webkit.WebViewClient
import android.widget.Button
import android.widget.FrameLayout
import android.widget.TextView
import androidx.webkit.WebViewAssetLoader

class MainActivity : Activity() {
    private lateinit var web: WebView
    private lateinit var cover: TextView
    private lateinit var share: Button

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val loader = WebViewAssetLoader.Builder().addPathHandler("/", PageHandler(this)).build()
        web = WebView(this)
        web.settings.javaScriptEnabled = true
        web.settings.domStorageEnabled = true // the page keeps its theme and language there
        web.settings.allowFileAccess = false
        web.settings.allowContentAccess = false
        web.webViewClient = object : WebViewClient() {
            override fun shouldInterceptRequest(view: WebView, request: WebResourceRequest): WebResourceResponse? =
                loader.shouldInterceptRequest(request.url)

            // The page never leaves the app's own address; the guide links (GitHub) open in the phone's browser.
            override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest): Boolean {
                if (request.url.host == Uri.parse(PAGE).host) return false
                if (request.url.scheme == "https" && request.url.host == "github.com") {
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
        share = Button(this).apply {
            text = "Share diagnostics"
            visibility = View.GONE
            // Stays until the next car action, so backing out of the Share sheet doesn't lose it.
            setOnClickListener { EventPump.diagnosticsZip?.let { Share.send(this@MainActivity, it) } }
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
            addView(share, FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply { bottomMargin = 48 })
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

    /** Called on the event thread. */
    fun onInstallerEvent(kind: String, payloadJson: String) {
        when (kind) {
            "quit" -> runOnUiThread { finish() }
            "busy" -> runOnUiThread { share.visibility = View.GONE }
            "idle" -> runOnUiThread { cover.visibility = View.GONE }
            else -> runOnUiThread {
                web.evaluateJavascript(Events.pageJs(kind, payloadJson), null)
                if (kind == "diagnostics") share.visibility = if (EventPump.diagnosticsZip != null) View.VISIBLE else View.GONE
            }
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
