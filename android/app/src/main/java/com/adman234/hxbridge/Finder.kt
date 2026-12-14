package com.adman234.hxbridge

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import java.net.Inet4Address

/**
 * Finds bridges on this Wi-Fi: each one announces a web server under its own name.
 * Other web servers (printers, routers) are only reported if [wanted] accepts their name.
 */
class Finder(
    private val context: Context,
    private val wanted: (String) -> Boolean,
    private val onFound: (name: String, ip: String, port: Int) -> Unit,
) {
    private val nsd = context.getSystemService(NsdManager::class.java)
    private var discovery: NsdManager.DiscoveryListener? = null
    private val lookups = mutableMapOf<String, NsdManager.ServiceInfoCallback>()

    fun start() {
        if (discovery != null) return
        val listener = object : NsdManager.DiscoveryListener {
            override fun onServiceFound(info: NsdServiceInfo) {
                if (discovery === this && wanted(info.serviceName)) lookUp(info)
            }
            override fun onServiceLost(info: NsdServiceInfo) = Unit
            override fun onDiscoveryStarted(type: String) = Unit
            override fun onDiscoveryStopped(type: String) = Unit
            override fun onStartDiscoveryFailed(type: String, error: Int) {
                if (discovery === this) discovery = null
            }
            override fun onStopDiscoveryFailed(type: String, error: Int) = Unit
        }
        discovery = listener
        nsd.discoverServices("_http._tcp", NsdManager.PROTOCOL_DNS_SD, null, context.mainExecutor, listener)
    }

    fun stop() {
        val listener = discovery ?: return
        discovery = null
        // These throw if Android already gave up on them, which is fine here.
        runCatching { nsd.stopServiceDiscovery(listener) }
        lookups.values.forEach { runCatching { nsd.unregisterServiceInfoCallback(it) } }
        lookups.clear()
    }

    private fun lookUp(info: NsdServiceInfo) {
        if (info.serviceName in lookups) return
        val callback = object : NsdManager.ServiceInfoCallback {
            override fun onServiceUpdated(found: NsdServiceInfo) {
                val ip = found.hostAddresses.firstOrNull { it is Inet4Address }?.hostAddress ?: return
                if (discovery != null) onFound(found.serviceName, ip, found.port)
            }
            override fun onServiceLost() = Unit
            override fun onServiceInfoCallbackRegistrationFailed(error: Int) {
                lookups.remove(info.serviceName)
            }
            override fun onServiceInfoCallbackUnregistered() = Unit
        }
        lookups[info.serviceName] = callback
        nsd.registerServiceInfoCallback(info, context.mainExecutor, callback)
    }
}
