package com.calgondd.id6installer

import android.content.Context
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
class DataKeyTest {
    @Test fun theKeyStaysTheSameAndIsNotStoredAsIs() {
        val context = InstrumentationRegistry.getInstrumentation().targetContext
        val first = DataKey.get(context)
        assertTrue(first.matches(Regex("[0-9a-f]{64}")))
        assertEquals(first, DataKey.get(context))
        val stored = context.getSharedPreferences(DataKey.PREFS, Context.MODE_PRIVATE).all.values.joinToString()
        assertTrue(stored.isNotEmpty())
        assertFalse(stored.contains(first))
    }
}
