package com.calgondd.id6installer

import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.json.JSONObject
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import java.io.File

@RunWith(AndroidJUnit4::class)
class BridgeTest {
    @Test fun bootstrapAnswersAndAnUnknownCallIsAnError() {
        val dir = File(InstrumentationRegistry.getInstrumentation().targetContext.cacheDir, "bridge-test").apply { mkdirs() }
        Bridge.init(dir.absolutePath, "11".repeat(32))
        assertTrue(JSONObject(Bridge.call("goBootstrap", "[]")).has("result"))
        assertTrue(JSONObject(Bridge.call("goNope", "[]")).has("error"))
    }
}
