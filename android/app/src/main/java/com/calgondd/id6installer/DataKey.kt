package com.calgondd.id6installer

import android.content.Context
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import java.security.KeyStore
import java.security.SecureRandom
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/**
 * The key the installer seals the saved password with (bridge.go sealWithKey). It is random, made once, and kept in
 * the app's settings only locked by a key that never leaves the phone's secure key store (Android Keystore).
 */
object DataKey {
    const val PREFS = "datakey"
    private const val ALIAS = "id6installer-data"
    private const val ENTRY = "sealed"

    @Synchronized fun get(context: Context): String {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        prefs.getString(ENTRY, null)?.let { sealed ->
            runCatching { return open(sealed) } // a key store reset (e.g. new lock screen) loses it: make a new one
        }
        val key = ByteArray(32).also { SecureRandom().nextBytes(it) }
        // No usable key store on this phone: no key, so the password just isn't remembered (the app still works).
        val sealed = runCatching { seal(key) }.getOrElse { return "" }
        prefs.edit().putString(ENTRY, sealed).apply()
        return key.joinToString("") { "%02x".format(it) }
    }

    private fun keystoreKey(): SecretKey {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (ks.getKey(ALIAS, null) as? SecretKey)?.let { return it }
        val gen = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
        gen.init(
            KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build()
        )
        return gen.generateKey()
    }

    private fun seal(plain: ByteArray): String {
        val c = Cipher.getInstance("AES/GCM/NoPadding").apply { init(Cipher.ENCRYPT_MODE, keystoreKey()) }
        return Base64.encodeToString(c.iv + c.doFinal(plain), Base64.NO_WRAP)
    }

    private fun open(sealed: String): String {
        val raw = Base64.decode(sealed, Base64.NO_WRAP)
        val c = Cipher.getInstance("AES/GCM/NoPadding")
        c.init(Cipher.DECRYPT_MODE, keystoreKey(), GCMParameterSpec(128, raw, 0, 12))
        val key = c.doFinal(raw, 12, raw.size - 12)
        require(key.size == 32)
        return key.joinToString("") { "%02x".format(it) }
    }
}
