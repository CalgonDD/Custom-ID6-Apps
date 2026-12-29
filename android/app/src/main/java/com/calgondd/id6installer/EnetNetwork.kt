package com.calgondd.id6installer

import android.content.Context
import android.net.ConnectivityManager
import android.net.LinkProperties
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import android.os.Handler
import android.os.Looper
import java.net.Inet4Address
import java.net.NetworkInterface

/**
 * A connection that could lead to the car: [id] is Android's network handle (0: none, see [ownPorts]), [wired] means
 * USB Ethernet, [addresses] are address/prefix length, [internet] means Android reached the internet through it.
 */
data class CarLink(val id: Long, val wired: Boolean, val addresses: List<String>, val internet: Boolean = false) {
    val onCarRange get() = addresses.any { it.startsWith("169.254.") }
}

/**
 * The connections the car could be on, the likeliest first: the ENET cable, a Wi-Fi ENET adapter, then the rest. Find
 * car asks on each and keeps the one the car answers on. A connection without a cable and outside 169.254 (issue 66:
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
 * The ports where the phone itself runs the network, which Android doesn't list as networks: a cable with Ethernet
 * tethering on (the phone then gives the car a 10.x or 192.168.x address), and the phone's hotspot an adapter can join.
 * [ports] is every port's addresses by name; [listed] are the addresses of Android's own networks. Mobile data and VPNs
 * often have a 10.x address too, so their names never count.
 */
fun ownPorts(ports: Map<String, List<String>>, listed: Set<String>): List<CarLink> =
    ports.filterKeys { !NOT_A_CAR_PORT.containsMatchIn(it) }
        .map { (name, addresses) -> CarLink(0, CABLE_PORT.containsMatchIn(name), addresses - listed) }
        .filter { it.addresses.isNotEmpty() }

private val CABLE_PORT = Regex("^(eth|usb|en|ncm|rndis|br)")
private val NOT_A_CAR_PORT = Regex("^(lo|dummy|rmnet|r_rmnet|rev_rmnet|ccmni|cc\\d?mni|pdp|seth|wwan|ppp|v4-|clat|tun|tap|wg|ipsec|xfrm|sit|gre|ifb|bt-pan)")

/** This phone's ports that are up and can broadcast (mobile data can't), with their IPv4 addresses. */
private fun ports(): Map<String, List<String>> = runCatching { // Android 10 and 11 can throw here
    NetworkInterface.getNetworkInterfaces().toList().filter { it.isUp && !it.isPointToPoint }.associate { port ->
        port.name to port.interfaceAddresses.filter { it.address is Inet4Address && it.broadcast != null }
            .map { "${it.address.hostAddress}/${it.networkPrefixLength}" }
    }
}.getOrDefault(emptyMap())

/**
 * Follows every connection except mobile data and VPNs and tells the installer their addresses and networks. It ties each
 * car socket to the network its address is on, so nothing for the car goes out over home Wi-Fi or mobile data.
 */
class EnetNetwork(context: Context) {
    private val cm = context.getSystemService(ConnectivityManager::class.java)
    private val links = LinkedHashMap<Long, CarLink>()
    private var used = ""
    private val listed = HashMap<Long, List<String>>() // every network's addresses, mobile data's too
    private val timer = Handler(Looper.getMainLooper())

    private val follow = object : ConnectivityManager.NetworkCallback() {
        override fun onLinkPropertiesChanged(network: Network, lp: LinkProperties) {
            val v4 = lp.linkAddresses.filter { it.address is Inet4Address }
                .map { "${it.address.hostAddress}/${it.prefixLength}" }
            synchronized(links) { listed[network.networkHandle] = v4 }
            update(network) { it.copy(addresses = v4) }
        }

        // Android calls this before onLinkPropertiesChanged for a new network.
        override fun onCapabilitiesChanged(network: Network, caps: NetworkCapabilities) {
            if (caps.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR) || caps.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) return
            val id = network.networkHandle
            val wired = caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET) || caps.hasTransport(TRANSPORT_USB)
            synchronized(links) { links.getOrPut(id) { CarLink(id, wired, emptyList()) } }
            update(network) { it.copy(wired = wired, internet = caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)) }
        }

        private fun update(network: Network, change: (CarLink) -> CarLink): Unit = synchronized(links) {
            val id = network.networkHandle
            val old = links[id] ?: return // mobile data or a VPN
            val new = change(old)
            if (new == old) return // Wi-Fi reports every change in signal strength
            links[id] = new
            refresh()
        }

        override fun onLost(network: Network) = synchronized(links) {
            links.remove(network.networkHandle)
            listed.remove(network.networkHandle)
            refresh()
        }
    }

    /** Lists the car's possible connections again. Android reports nothing when tethering starts or stops, so the page's calls and [timer] ask too. */
    fun refresh() = synchronized(links) {
        val list = addressList(carLinks(links.values + ownPorts(ports(), listed.values.flatten().toSet())))
        if (list == used) return
        used = list
        Bridge.setLocalAddrs(list)
    }

    private val again = object : Runnable {
        override fun run() {
            refresh()
            timer.postDelayed(this, 2000) // tethering switched on while Find car is searching
        }
    }

    fun start() {
        val request = NetworkRequest.Builder()
            .removeCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET) // the car link has no internet
            .build()
        cm.registerNetworkCallback(request, follow)
        timer.post(again)
    }

    fun stop() {
        timer.removeCallbacks(again)
        cm.unregisterNetworkCallback(follow)
    }

    private companion object {
        const val TRANSPORT_USB = 8 // NetworkCapabilities.TRANSPORT_USB, Android 12+
    }
}
