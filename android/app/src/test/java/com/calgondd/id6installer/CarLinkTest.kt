package com.calgondd.id6installer

import org.junit.Assert.assertEquals
import org.junit.Test

class CarLinkTest {
    private val cable = CarLink(1, true, listOf("169.254.10.20/16"))
    private val adapter = CarLink(2, false, listOf("169.254.128.50/16"))
    private val home = CarLink(3, false, listOf("192.168.1.40/24"), internet = true)
    private val otherRange = CarLink(4, false, listOf("192.168.16.50/24"))

    @Test fun homeWifiIsNeverTheCar() = assertEquals(emptyList<CarLink>(), carLinks(listOf(home)))
    @Test fun everyConnectionTheCarCouldBeOnIsTriedLikeliestFirst() {
        val wired = CarLink(5, true, listOf("10.0.0.7/24"))
        assertEquals(listOf(cable, adapter, wired, otherRange), carLinks(listOf(otherRange, home, wired, adapter, cable)))
    }
    @Test fun twoWifiNetworksWithoutInternetAreBothTried() {
        val another = CarLink(6, false, listOf("192.168.50.7/24"))
        assertEquals(listOf(another, otherRange), carLinks(listOf(another, otherRange)))
    }
    @Test fun aConnectionWithoutAnAddressYetIsNotUsed() =
        assertEquals(listOf(adapter), carLinks(listOf(CarLink(5, true, emptyList()), adapter, CarLink(6, false, emptyList()))))
    @Test fun eachAddressNamesItsNetwork() {
        assertEquals("169.254.10.20/16@1,192.168.16.50/24@4", addressList(carLinks(listOf(otherRange, cable))))
        assertEquals("", addressList(emptyList()))
    }
    @Test fun aCableListedTwiceKeepsItsNetwork() {
        val alsoAPort = CarLink(0, true, cable.addresses)
        assertEquals("169.254.10.20/16@1", addressList(carLinks(listOf(cable, alsoAPort))))
        assertEquals("169.254.10.20/16@1", addressList(carLinks(listOf(alsoAPort, cable))))
    }
    @Test fun tetheredCableIsUsed() {
        val ports = mapOf("wlan0" to listOf("192.168.1.40/24"), "eth0" to listOf("10.202.56.5/24"))
        val tethered = ownPorts(ports, home.addresses.toSet()).single()
        assertEquals(CarLink(0, true, listOf("10.202.56.5/24")), tethered)
        assertEquals(listOf(tethered, otherRange), carLinks(listOf(home, otherRange, tethered)))
        assertEquals("10.202.56.5/24@0", addressList(listOf(tethered)))
    }
    @Test fun mobileDataAndVpnAreNeverTheCar() = assertEquals(emptyList<CarLink>(), ownPorts(mapOf(
        "rmnet_data0" to listOf("10.31.7.8/29"), "ccmni1" to listOf("10.9.8.7/8"), "tun0" to listOf("10.8.0.2/24"),
        "v4-rmnet0" to listOf("192.0.0.4/32"), "seth_lte0" to listOf("10.1.1.2/8"), "pdp_ip0" to listOf("10.4.4.4/30"),
        "wg0" to listOf("10.6.0.2/24"), "lo" to listOf("127.0.0.1/8"), "eth0" to emptyList()), emptySet()))
    @Test fun aHotspotTheAdapterJoinedIsTriedAfterACable() {
        val found = ownPorts(mapOf("swlan0" to listOf("192.168.43.1/24"), "rndis0" to listOf("192.168.42.129/24")), emptySet())
        assertEquals(listOf(listOf("192.168.42.129/24"), listOf("192.168.43.1/24")), carLinks(found).map { it.addresses })
        assertEquals(listOf(true, false), carLinks(found).map { it.wired })
    }
    @Test fun aPortWithAnUnusualNameIsStillTried() =
        assertEquals(1, ownPorts(mapOf("aux3" to listOf("11.0.0.1/24")), emptySet()).size)
}
