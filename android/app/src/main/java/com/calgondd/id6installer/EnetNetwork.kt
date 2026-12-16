package com.calgondd.id6installer

import android.content.Context
import android.net.ConnectivityManager
import android.net.LinkProperties
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import java.net.Inet4Address

/**
 * A connection that could lead to the car: [id] is Android's network handle, [wired] means USB Ethernet, [addresses]
 * are address/prefix length, [internet] means Android reached the internet through it.
 */
data class CarLink(val id: Long, val wired: Boolean, val addresses: List<String>, val internet: Boolean = false) {
    val onCarRange get() = addresses.any { it.startsWith("169.254.") }
}

/**
 * The ENET cable first, then a Wi-Fi ENET adapter. Wi-Fi with another range than 169.254 (issue 66: 192.168.16.x)
 * counts only without internet: an adapter in the car has none, and home Wi-Fi must never be the car.
 */
fun pickCarLink(links: Collection<CarLink>): CarLink? =
    links.firstOrNull { it.wired && it.onCarRange }
        ?: links.firstOrNull { it.onCarRange }
        ?: links.firstOrNull { it.wired }
        ?: links.firstOrNull { !it.internet && it.addresses.isNotEmpty() }

/**
 * Follows the ENET cable (USB Ethernet) and Wi-Fi ENET adapters, tells the installer the car link's addresses, and
 * ties the installer's car sockets to it, so nothing for the car goes out over home Wi-Fi or mobile data.
 */
class EnetNetwork(context: Context) {
    private val cm = context.getSystemService(ConnectivityManager::class.java)
    private val links = LinkedHashMap<Long, CarLink>() // Android runs both callbacks on one thread
    private val callbacks = listOf(Follow(true), Follow(false))

    private inner class Follow(val wired: Boolean) : ConnectivityManager.NetworkCallback() {
        override fun onLinkPropertiesChanged(network: Network, lp: LinkProperties) {
            val v4 = lp.linkAddresses.filter { it.address is Inet4Address }
                .map { "${it.address.hostAddress}/${it.prefixLength}" }
            update(network) { it.copy(addresses = v4) }
        }

        override fun onCapabilitiesChanged(network: Network, caps: NetworkCapabilities) =
            update(network) { it.copy(internet = caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)) }

        private fun update(network: Network, change: (CarLink) -> CarLink) {
            val id = network.networkHandle
            val old = links[id]
            val new = change(old ?: CarLink(id, wired, emptyList()))
            if (new == old) return // Wi-Fi reports every change in signal strength
            links[id] = new
            use(pickCarLink(links.values))
        }

        override fun onLost(network: Network) {
            links.remove(network.networkHandle)
            use(pickCarLink(links.values))
        }
    }

    private fun use(link: CarLink?) {
        Bridge.setLocalAddrs(link?.addresses.orEmpty().joinToString(","))
        Bridge.setNetwork(link?.id ?: 0)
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
