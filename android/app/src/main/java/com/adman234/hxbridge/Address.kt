package com.adman234.hxbridge

/** Where the bridge lives, as the user typed it: a name or an IPv4 address, maybe a port. */
data class Address(val host: String, val port: Int = 80) {

    /** Names ending in .local are answered by the bridge itself (mDNS), not by a DNS server. */
    val isLocalName get() = host.endsWith(".local")

    /** The name the bridge announces itself under. */
    val label get() = host.removeSuffix(".local")

    /** The page's address, optionally with the name already looked up. */
    fun url(ip: String? = null) = "http://${ip ?: host}${if (port == 80) "" else ":$port"}/"

    override fun toString() = if (port == 80) host else "$host:$port"

    companion object {
        private val NAME = Regex("[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?")

        /** Reads what people type or paste: a bare name, an IP, or a whole http:// link. */
        fun parse(text: String): Address? {
            val bare = text.trim().lowercase().removePrefix("http://")
                .substringBefore('/').substringBefore('?').removeSuffix(".")
            val port = if (':' in bare) {
                bare.substringAfter(':').toIntOrNull()?.takeIf { it in 1..65535 } ?: return null
            } else {
                80
            }
            val host = bare.substringBefore(':')
            val parts = host.split('.')
            if (host.length > 253 || !parts.all(NAME::matches)) return null
            // All digits means an IP address is meant, so it has to be a whole one.
            if (parts.last().all(Char::isDigit)) {
                val ok = parts.size == 4 && parts.all { p -> p.length <= 3 && p.all(Char::isDigit) && p.toInt() <= 255 }
                return if (ok) Address(host, port) else null
            }
            return Address(if (parts.size == 1) "$host.local" else host, port)
        }
    }
}
