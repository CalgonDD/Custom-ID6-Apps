package com.calgondd.id6installer

import org.junit.Assert.assertEquals
import org.junit.Test

class EventsTest {
    @Test fun pageEventCarriesKindAndPayload() {
        assertEquals("window.__ipcEvent(\"progress\", {\"Text\":\"a\\\"b\"})", Events.pageJs("progress", "{\"Text\":\"a\\\"b\"}"))
    }

    @Test fun aReportThatCouldNotBeSavedSaysWhy() {
        assertEquals("{\"Error\":\"disk \\\"full\\\"\",\"Problem\":\"diagsave\",\"Vars\":{\"reason\":\"disk \\\"full\\\"\"}}", Events.notSaved("disk \"full\""))
    }

    @Test fun aQuoteOrLineBreakInTheKindIsEscaped() {
        assertEquals("window.__ipcEvent(\"a\\\"b\\u000a\", 1)", Events.pageJs("a\"b\n", "1"))
    }
}
