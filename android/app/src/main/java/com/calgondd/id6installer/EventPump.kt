package com.calgondd.id6installer

import android.content.Context
import android.content.Intent
import org.json.JSONObject

/** One thread for the whole app that takes the installer's events, keeps car actions alive in the background, and
 * hands the events to the screen that is open. */
object EventPump {
    @Volatile var screen: MainActivity? = null
    /** A car action is running (between the installer's "busy" and "idle"). */
    @Volatile var busy = false
        internal set
    /** The zip of the last successful diagnostics pull, also copied to Downloads (Share.kt). */
    @Volatile var diagnosticsZip: java.io.File? = null
        private set
    private var started = false
    /** The last car action's result that no loaded page was there to take (the app was swiped away, or is just opening). */
    internal var missed: Pair<String, String>? = null
    /** The same result on disk (kind, line break, payload), in case Android ends the app before it is opened again. */
    @Volatile internal var missedFile: java.io.File? = null

    /** Hands one event to the open screen; a car action's result waits for the next loaded page if there is none now. */
    @Synchronized internal fun hand(kind: String, payload: String) {
        val s = screen
        if (kind == "busy") forgetMissed() // never an old result for a new run
        if (busy && s?.pageReady != true && kind !in listOf("busy", "share", "quit") && !kind.endsWith("progress")) {
            missed = kind to payload
            runCatching { missedFile?.writeText("$kind\n$payload") }
        } else s?.onInstallerEvent(kind, payload)
    }

    /** The result kept by hand, once: the screen asks when its page has loaded. */
    @Synchronized fun takeMissed(): Pair<String, String>? {
        val kept = missed ?: runCatching { missedFile?.readText()?.split("\n", limit = 2) }.getOrNull()
            ?.takeIf { it.size == 2 }?.let { it[0] to it[1] }
        forgetMissed()
        return kept
    }

    private fun forgetMissed() {
        missed = null
        missedFile?.delete()
    }

    @Synchronized fun start(context: Context) {
        if (started) return
        started = true
        val app = context.applicationContext
        missedFile = java.io.File(app.filesDir, "missed-result")
        Thread({
            while (true) {
                val event = JSONObject(Bridge.nextEvent())
                val kind = event.getString("Kind")
                var payload = if (event.isNull("Payload")) "null" else event.get("Payload").toString()
                when (kind) {
                    // An exception here would end the whole process, and with it a running install.
                    "busy" -> { busy = true; runCatching { app.startForegroundService(Intent(app, CarActionService::class.java)) } }
                    // Never stopService: an action that fails at once (no cable) sends "idle" before the service has
                    // gone foreground, and stopping it then crashes the app. The service stops itself.
                    // A little later: the page starts the removal step right after an install, and Android 12+ may
                    // refuse to start the service again from the background. stopIfIdle does nothing if busy again.
                    "idle" -> {
                        busy = false
                        android.os.Handler(android.os.Looper.getMainLooper()).postDelayed({ CarActionService.running?.stopIfIdle() }, 3000)
                    }
                    // A failed pull clears the last zip, so Share never sends an older pull as if it were this one.
                    "diagnostics" -> {
                        diagnosticsZip = null
                        if (runCatching { JSONObject(payload).optString("Error") }.getOrNull() == "") {
                            runCatching { Share.saveLastDiagnostics(app) ?: error("the report was not found") }
                                .onSuccess { diagnosticsZip = it }
                                .onFailure { payload = Events.notSaved(it.message ?: it.toString()) }
                        }
                    }
                }
                hand(kind, payload)
            }
        }, "installer-events").apply { isDaemon = true }.start()
    }
}
