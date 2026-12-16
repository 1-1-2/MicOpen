package com.miclink.open

import org.junit.Assert.*
import org.junit.Test

class WifiDirectBandTest {
    @Test fun classifiesCommonChannels() {
        assertEquals(WifiDirectBand.Band.TWO_GHZ, WifiDirectBand.classify(2412))
        assertEquals(WifiDirectBand.Band.TWO_GHZ, WifiDirectBand.classify(2472))
        assertEquals(WifiDirectBand.Band.FIVE_GHZ, WifiDirectBand.classify(5200))
        assertEquals(WifiDirectBand.Band.FIVE_GHZ, WifiDirectBand.classify(5745))
    }

    @Test fun unknownOrInvalidFrequencyIsNotGuessed() {
        assertEquals(WifiDirectBand.Band.UNKNOWN, WifiDirectBand.classify(null))
        assertEquals(WifiDirectBand.Band.UNKNOWN, WifiDirectBand.classify(0))
        assertEquals(WifiDirectBand.Band.UNKNOWN, WifiDirectBand.classify(-5))
        assertEquals(WifiDirectBand.Band.UNKNOWN, WifiDirectBand.classify(3000))
    }

    @Test fun goFollowsOnlyWhenStaIsOn2Ghz() {
        assertTrue(WifiDirectBand.follows2Ghz(2412))
        assertFalse(WifiDirectBand.follows2Ghz(5180))
        assertFalse(WifiDirectBand.follows2Ghz(null))
    }

    @Test fun hintIsActionableAndNeverClaimsApiForcedBand() {
        assertTrue(WifiDirectBand.hint(2412).contains("2.4GHz"))
        // 5GHz 提示必须建议改连 2.4GHz，而不是声称能强制频段
        val five = WifiDirectBand.hint(5200)
        assertTrue(five.contains("5GHz"))
        assertTrue(five.contains("2.4GHz"))
        assertTrue(WifiDirectBand.hint(null).contains("建议"))
    }
}
