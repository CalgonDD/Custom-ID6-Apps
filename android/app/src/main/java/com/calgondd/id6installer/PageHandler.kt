package com.calgondd.id6installer

import android.content.Context
import android.webkit.WebResourceResponse
import androidx.webkit.WebViewAssetLoader

/** Serves the app's assets; index.html gets shim.js put in front of the page's own script. */
class PageHandler(private val context: Context) : WebViewAssetLoader.PathHandler {
    private val assets = WebViewAssetLoader.AssetsPathHandler(context)

    override fun handle(path: String): WebResourceResponse? {
        if (path != "web/index.html") return assets.handle(path)
        val html = context.assets.open(path).bufferedReader().use { it.readText() }
        val page = html.replaceFirst("<script", "<script src=\"/shim.js\"></script><script")
        return WebResourceResponse("text/html", "utf-8", page.byteInputStream())
    }
}
