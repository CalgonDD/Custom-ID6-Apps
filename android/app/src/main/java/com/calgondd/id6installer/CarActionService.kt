package com.calgondd.id6installer

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.IBinder
import android.os.PowerManager

/** Keeps the app running, and the phone awake enough, while a car action runs: leaving the app, locking the screen
 * or taking a call must not stop an install half way. Started on "busy", stopped on "idle" (EventPump). */
class CarActionService : Service() {
    private var wake: PowerManager.WakeLock? = null
    @Volatile private var lastStart = 0

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(NotificationChannel(CHANNEL, "Working on your car", NotificationManager.IMPORTANCE_LOW))
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        val note = Notification.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.stat_sys_upload)
            .setContentTitle("Working on your car")
            .setContentText("Keep the cable or Wi-Fi adapter connected")
            .setContentIntent(open)
            .setOngoing(true)
            .build()
        startForeground(1, note, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
        if (wake == null) {
            wake = getSystemService(PowerManager::class.java)
                .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "id6installer:car")
                .apply { acquire(60 * 60 * 1000L) } // released on idle; the cap only guards against a lost "idle"
        }
        lastStart = startId
        running = this // before reading busy: an "idle" in between then finds this service and stops it
        stopIfIdle() // "idle" came before the service started
        return START_NOT_STICKY
    }

    /** Stops only if no newer "busy" started it again since (stopSelf with the last start id). */
    fun stopIfIdle() {
        if (!EventPump.busy) stopSelf(lastStart)
    }

    override fun onDestroy() {
        if (running === this) running = null
        wake?.let { if (it.isHeld) it.release() }
        wake = null
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    companion object {
        private const val CHANNEL = "car"
        /** The service once it is in the foreground (only then may it be stopped). */
        @Volatile var running: CarActionService? = null
    }
}
