package com.calgondd.id6installer

/** Builds the JavaScript that hands one installer event to the page (web/app.js listens on window.__ipcEvent). */
object Events {
    fun pageJs(kind: String, payloadJson: String): String = "window.__ipcEvent(${jsonString(kind)}, $payloadJson)"

    /** The diagnostics result when the phone could not keep the report (codes and texts: web/app.js PROBLEMS). */
    fun notSaved(reason: String): String =
        "{\"Error\":${jsonString(reason)},\"Problem\":\"diagsave\",\"Vars\":{\"reason\":${jsonString(reason)}}}"

    fun jsonString(s: String): String {
        val b = StringBuilder("\"")
        for (c in s) {
            when {
                c == '"' -> b.append("\\\"")
                c == '\\' -> b.append("\\\\")
                c < ' ' || c == ' ' || c == ' ' -> b.append(String.format("\\u%04x", c.code))
                else -> b.append(c)
            }
        }
        return b.append('"').toString()
    }
}
