package com.calgondd.id6installer

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class EventPumpTest {
    @Test fun aResultWithNoScreenOpenIsHandedOverOnce() {
        EventPump.busy = true
        EventPump.hand("install", "{\"Result\":\"ok\"}")
        EventPump.hand("progress", "{\"Text\":\"late\"}")
        assertEquals("install" to "{\"Result\":\"ok\"}", EventPump.takeMissed())
        assertNull(EventPump.takeMissed())
    }

    @Test fun aKeptResultOutlivesTheAppBeingEndedAndGoesWhenANewActionStarts() {
        EventPump.missedFile = java.io.File.createTempFile("missed", null)
        EventPump.busy = true
        EventPump.hand("install", "{\"Result\":\"line\\nbreak\"}")
        EventPump.missed = null // Android ended the app: only the file is left
        assertEquals("install" to "{\"Result\":\"line\\nbreak\"}", EventPump.takeMissed())
        assertNull(EventPump.takeMissed())

        EventPump.hand("install", "{}")
        EventPump.missed = null
        EventPump.hand("busy", "null")
        assertNull(EventPump.takeMissed())
        EventPump.missedFile = null
    }
}
