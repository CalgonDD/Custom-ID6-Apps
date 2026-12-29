package com.calgondd.id6installer

import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.os.Environment
import android.provider.MediaStore
import androidx.core.content.FileProvider
import java.io.File

/** The newest diagnostics zip (vehicle_actions.go: <home>/Desktop/ID6-App-Installer-diagnostics-*.zip) is in the
 * app's private storage, which the user can't browse: it is copied to Downloads, and can be shared. */
object Share {
    /** Moves the newest diagnostics zip to the app's cache (where Share reads it) and copies it to Downloads; null if there is none. */
    fun saveLastDiagnostics(context: Context): File? {
        val made = File(context.filesDir, "Desktop")
            .listFiles { f -> f.name.startsWith("ID6-App-Installer-diagnostics-") && f.name.endsWith(".zip") }
            ?.maxByOrNull { it.name } ?: return null
        val outDir = File(context.cacheDir, "share").apply { deleteRecursively(); mkdirs() }
        val zip = File(outDir, made.name)
        made.copyTo(zip)
        val values = ContentValues().apply {
            put(MediaStore.Downloads.DISPLAY_NAME, zip.name)
            put(MediaStore.Downloads.MIME_TYPE, "application/zip")
            put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS)
        }
        context.contentResolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values)?.let { uri ->
            context.contentResolver.openOutputStream(uri)?.use { out -> zip.inputStream().use { it.copyTo(out) } }
        } ?: error("Android did not let the app write to Downloads")
        // The user can't reach the app's own copy, so once the Downloads copy is safe it only takes up space.
        made.delete()
        return zip
    }

    /** Opens Android's Share sheet for the zip saveLastDiagnostics made. */
    fun send(context: Context, zip: File) {
        val uri = FileProvider.getUriForFile(context, "com.calgondd.id6installer.files", zip)
        val send = Intent(Intent.ACTION_SEND).setType("application/zip").putExtra(Intent.EXTRA_STREAM, uri)
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        context.startActivity(Intent.createChooser(send, "Share diagnostics"))
    }
}
