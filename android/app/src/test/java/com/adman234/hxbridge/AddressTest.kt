package com.adman234.hxbridge

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class AddressTest {
    private fun url(text: String) = Address.parse(text)?.url()

    @Test fun readsNamesAndAddresses() {
        assertEquals("http://hx-bridge.local/", url("hx-bridge.local"))
        assertEquals("http://192.168.50.190/", url("192.168.50.190"))
        assertEquals("http://10.0.2.2:8080/", url("10.0.2.2:8080"))
        assertEquals("http://stomp.example.ts.net/", url("stomp.example.ts.net"))
    }

    @Test fun readsPastedLinks() {
        assertEquals("http://hx-bridge.local/", url("  HTTP://HX-Bridge.local/log?x=1 "))
        assertEquals("http://hx-bridge.local/", url("http://hx-bridge.local."))
    }

    @Test fun aBareNameIsTheBridgesOwnName() {
        val a = Address.parse("stomp")!!
        assertEquals("stomp.local", a.host)
        assertEquals("stomp", a.label)
        assertTrue(a.isLocalName)
        assertFalse(Address.parse("192.168.4.1")!!.isLocalName)
    }

    @Test fun refusesNonsense() {
        for (bad in listOf("", " ", "http://", "two words", "a..b", "-x.local", "192.168.1", "192.168.1.999",
            "1234", "host:0", "host:99999", "host:x", "https://x", "user@host", "<script>")) {
            assertNull(bad, Address.parse(bad))
        }
    }

    @Test fun usesALookedUpIp() {
        assertEquals("http://10.1.2.3/", Address("hx-bridge.local").url("10.1.2.3"))
        assertEquals("http://10.1.2.3:81/", Address("hx-bridge.local", 81).url("10.1.2.3"))
        assertEquals("hx-bridge.local:81", Address("hx-bridge.local", 81).toString())
    }
}
