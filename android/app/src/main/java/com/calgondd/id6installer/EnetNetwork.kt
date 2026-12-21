package com.calgondd.id6installer

import android.content.Context
import android.net.ConnectivityManager
import android.net.LinkProperties
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import java.net.Inet4Address
import java.net.NetworkInterface

/**
 * A connection that could lead to the car: [id] is Android's network handle (0: none, see [tetheredCable]), [wired] means USB Ethernet, [addresses]
 * are address/prefix length, [internet] means Android reached the internet through it.
 */
data class CarLink(val id: Long, val wired: Boolean, val addresses: List<String>, val internet: Boolean = false) {
    val onCarRange get() = addresses.any { it.startsWith("169.254.") }
}

/**
 * The connections the car could be on, the likeliest first: the ENET cable, a Wi-Fi ENET adapter, then the rest. Find
 * car asks on each and keeps the one the car answers on. Wi-Fi with another range than 169.254 (issue 66:
 * 192.168.16.x) counts only without internet: an adapter in the car has none, and home Wi-Fi must never be the car.
 */
fun carLinks(links: Collection<CarLink>): List<CarLink> =
    links.filter { it.addresses.isNotEmpty() && (it.wired || it.onCarRange || !it.internet) }
        .sortedByDescending { (if (it.onCarRange) 2 else 0) + (if (it.wired) 1 else 0) }

/** What [Bridge.setLocalAddrs] takes. A port listed both as a network and as tethered counts once, as the network. */
fun addressList(links: List<CarLink>): String =
    links.flatMap { link -> link.addresses.map { it to link.id } }.sortedBy { it.second == 0L }.let { byNetwork ->
        links.flatMap { it.addresses }.distinct().joinToString(",") { a -> "$a@${byNetwork.first { it.first == a }.second}" }
    }

/**
 * The cable when Ethernet tethering is on: the phone then gives the car an address (10.x or 192.168.x) itself, and
 * Android doesn't list the port as a network. [ports] is every port's addresses by name. Only USB Ethernet names count:
 * mobile data often has a 10.x address too.
 */
fun tetheredCable(ports: Map<String, List<String>>): CarLink? =
    ports.filterKeys(Regex("(eth|usb)\\d+")::matches).values.flatten().takeIf { it.isNotEmpty() }?.let { CarLink(0, true, it) }

/** This phone's ports and their IPv4 addresses, tethered ones included. */
private fun ports(): Map<String, List<String>> = runCatching { // Android 10 and 11 can throw here
    NetworkInterface.getNetworkInterfaces().toList().associate { port ->
        port.name to port.interfaceAddresses.filter { it.address is Inet4Address }
            .map { "${it.address.hostAddress}/${it.networkPrefixLength}" }
    }
}.getOrDefault(emptyMap())

/**
 * Follows the ENET cable (USB Ethernet) and Wi-Fi ENET adapters and tells the installer their addresses and networks. It
 * ties each car socket to the network its address is on, so nothing for the car goes out over home Wi-Fi or mobile data.
 */
class EnetNetwork(context: Context) {
    private val cm = context.getSystemService(ConnectivityManager::class.java)
    private val links = LinkedHashMap<Long, CarLink>()
    private var used = ""
    private val callbacks = listOf(Follow(true), Follow(false))

    private inner class Follow(val wired: Boolean) : ConnectivityManager.NetworkCallback() {
        override fun onLinkPropertiesChanged(network: Network, lp: LinkProperties) {
            val v4 = lp.linkAddresses.filter { it.address is Inet4Address }
                .map { "${it.address.hostAddress}/${it.prefixLength}" }
            update(network) { it.copy(addresses = v4) }
        }

        override fun onCapabilitiesChanged(network: Network, caps: NetworkCapabilities) =
            update(network) { it.copy(internet = caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)) }

        private fun update(network: Network, change: (CarLink) -> CarLink) = synchronized(links) {
            val id = network.networkHandle
            val old = links[id]
            val new = change(old ?: CarLink(id, wired, emptyList()))
            if (new == old) return // Wi-Fi reports every change in signal strength
            links[id] = new
            refresh()
        }

        override fun onLost(network: Network) = synchronized(links) {
            links.remove(network.networkHandle)
            refresh()
        }
    }

    /** Lists the car's possible connections again. Android reports nothing when tethering starts or stops, so the page's calls ask too. */
    fun refresh() = synchronized(links) {
        val list = addressList(carLinks(links.values + listOfNotNull(tetheredCable(ports()))))
        if (list == used) return
        used = list
        Bridge.setLocalAddrs(list)
    }

    fun start() = callbacks.forEach {
        val request = NetworkRequest.Builder()
            .addTransportType(if (it.wired) NetworkCapabilities.TRANSPORT_ETHERNET else NetworkCapabilities.TRANSPORT_WIFI)
            .removeCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET) // the car link has no internet
            .build()
        cm.registerNetworkCallback(request, it)
    }

    fun stop() = callbacks.forEach(cm::unregisterNetworkCallback)
}
