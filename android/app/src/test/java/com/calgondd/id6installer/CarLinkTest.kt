package com.calgondd.id6installer

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class CarLinkTest {
    private val cable = CarLink(1, true, listOf("169.254.10.20/16"))
    private val adapter = CarLink(2, false, listOf("169.254.128.50/16"))
    private val home = CarLink(3, false, listOf("192.168.1.40/24"), internet = true)

    @Test fun cableIsUsed() = assertEquals(cable, pickCarLink(listOf(cable)))
    @Test fun wifiAdapterIsUsedWithoutACable() = assertEquals(adapter, pickCarLink(listOf(home, adapter)))
    @Test fun cableWinsOverWifiAdapter() = assertEquals(cable, pickCarLink(listOf(adapter, cable)))
    @Test fun homeWifiIsNeverTheCar() = assertNull(pickCarLink(listOf(home)))
    @Test fun adapterOnAnotherRangeIsUsedLast() {
        val other = CarLink(4, false, listOf("192.168.16.50/24"))
        assertEquals(other, pickCarLink(listOf(home, other)))
        assertEquals(adapter, pickCarLink(listOf(other, adapter)))
        assertEquals(cable, pickCarLink(listOf(other, cable)))
    }
    @Test fun wifiWithoutAnAddressYetIsNotUsed() = assertNull(pickCarLink(listOf(CarLink(6, false, emptyList()))))
    @Test fun cableStillWaitingForItsAddressIsKept() {
        val waiting = CarLink(5, true, emptyList())
        assertEquals(waiting, pickCarLink(listOf(home, waiting)))
        assertEquals(adapter, pickCarLink(listOf(waiting, adapter)))
    }
    @Test fun nothingConnected() = assertNull(pickCarLink(emptyList()))
}
