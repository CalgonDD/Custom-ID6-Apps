package com.calgondd.id6installer

import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.os.Environment
import android.provider.MediaStore
import androidx.core.content.FileProvider
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

/** The newest diagnostics folder (vehicle_actions.go: <home>/Desktop/ID6-App-Installer-diagnostics-*) is in the
 * app's private storage, which the user can't browse: it is zipped, copied to Downloads, and can be shared. */
object Share {
    /** Zips the newest diagnostics folder into the app's cache and copies it to Downloads; null if there is none. */
    fun saveLastDiagnostics(context: Context): File? {
        val folder = File(context.filesDir, "Desktop")
            .listFiles { f -> f.isDirectory && f.name.startsWith("ID6-App-Installer-diagnostics-") }
            ?.maxByOrNull { it.name } ?: return null
        val outDir = File(context.cacheDir, "share").apply { deleteRecursively(); mkdirs() }
        val zip = File(outDir, folder.name + ".zip")
        ZipOutputStream(zip.outputStream()).use { out ->
            folder.walkTopDown().filter { it.isFile }.forEach { file ->
                out.putNextEntry(ZipEntry(folder.name + "/" + file.relativeTo(folder).invariantSeparatorsPath))
                file.inputStream().use { it.copyTo(out) }
                out.closeEntry()
            }
        }
        val values = ContentValues().apply {
            put(MediaStore.Downloads.DISPLAY_NAME, zip.name)
            put(MediaStore.Downloads.MIME_TYPE, "application/zip")
            put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS)
        }
        val copied = context.contentResolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values)?.let { uri ->
            context.contentResolver.openOutputStream(uri)?.use { out -> zip.inputStream().use { it.copyTo(out) } }
        } != null
        // The user can't reach the app's own copy, so once the Downloads copy is safe it only takes up space.
        if (copied) folder.deleteRecursively()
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
