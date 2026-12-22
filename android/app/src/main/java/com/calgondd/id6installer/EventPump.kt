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
        private set
    /** The zip of the last successful diagnostics pull, also copied to Downloads (Share.kt). */
    @Volatile var diagnosticsZip: java.io.File? = null
        private set
    private var started = false

    @Synchronized fun start(context: Context) {
        if (started) return
        started = true
        val app = context.applicationContext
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
                    "idle" -> { busy = false; CarActionService.running?.stopIfIdle() }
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
                screen?.onInstallerEvent(kind, payload)
            }
        }, "installer-events").apply { isDaemon = true }.start()
    }
}
