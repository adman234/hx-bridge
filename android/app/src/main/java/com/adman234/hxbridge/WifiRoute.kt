package com.adman234.hxbridge

import android.content.Context
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import android.os.Handler
import android.os.Looper

/**
 * Keeps the app on Wi-Fi when that Wi-Fi has no internet, as on the bridge's own access point
 * or at home during an outage. Android sends apps over mobile data then, where there is no
 * bridge. With working Wi-Fi the phone's normal routing (VPN included) is left alone.
 */
class WifiRoute(context: Context) {
    private val manager = context.getSystemService(ConnectivityManager::class.java)
    private var bound: Network? = null

    private val callback = object : ConnectivityManager.NetworkCallback() {
        override fun onCapabilitiesChanged(network: Network, caps: NetworkCapabilities) {
            if (caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)) {
                if (network == bound) bind(null)
            } else if (network != bound) {
                bind(network)
            }
        }
        override fun onLost(network: Network) {
            if (network == bound) bind(null)
        }
    }

    fun start() {
        val wifi = NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI).build()
        manager.registerNetworkCallback(wifi, callback, Handler(Looper.getMainLooper()))
    }

    fun stop() {
        manager.unregisterNetworkCallback(callback)
        bind(null)
    }

    private fun bind(network: Network?) {
        if (bound == network) return
        bound = network
        manager.bindProcessToNetwork(network)
    }
}
