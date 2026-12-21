package io.qivora.qivforge

import io.qivora.qivforge.engine.NativeBridge
import io.qivora.qivforge.mapeditor.CustomModelEntry
import io.qivora.qivforge.mapeditor.MapLayoutSerializer
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class MapEditorTest {

    @Test
    fun testCompressAndDecompressRoundTrip() {
        val sample = ByteArray(4096) { i -> ((i * 37) % 256).toByte() }
        val b64 = MapLayoutSerializer.compressToBase64(sample)
        assertTrue(b64.isNotEmpty())
        val restored = MapLayoutSerializer.decompressFromBase64(b64)
        assertArrayEquals(sample, restored)
    }

    @Test
    fun testBuildSceneJsonHostSafe() {
        val res = MapLayoutSerializer.buildSceneJson(
            lowPolyPreview = true,
            lowRamSafeMode = true,
            cameraLock = true,
            customModels = listOf(CustomModelEntry("custom_1", "HouseProp", true, "custom_1.glb"))
        )
        assertTrue(res.isSuccess)
        val json = res.getOrThrow()
        assertTrue(json.contains("qivforge-map-v1"))
        assertTrue(json.contains("HouseProp"))
    }

    @Test
    fun testParsePropsJsonValidAndCorrupt() {
        val validJson = """[{"id":5,"assetId":"tree","name":"Pine_5","pos":[10.5,2.0,20.5],"rot":[0,90,0],"scale":[2,2,2],"animIndex":0,"animPlaying":false,"animLoop":true,"animTime":0.5}]"""
        val parsed = MapLayoutSerializer.parsePropsJson(validJson)
        assertEquals(1, parsed.size)
        assertEquals(5, parsed[0].id)
        assertEquals("tree", parsed[0].assetId)
        assertEquals(90.0f, parsed[0].rotY, 0.01f)
        assertFalse(parsed[0].animPlaying)

        val corrupt = MapLayoutSerializer.parsePropsJson("{ bad json }")
        assertTrue(corrupt.isEmpty())
    }

    @Test
    fun testNativeBridgeMapEditorHostSafety() {
        if (!NativeBridge.isNativeLoaded()) {
            NativeBridge.mapInitDefault()
            NativeBridge.mapSetToolMode(1)
            NativeBridge.mapSetBrush(0, 25f, 0.5f, 0, 0)
            assertFalse(NativeBridge.mapCanUndo())
            assertFalse(NativeBridge.mapUndo())
            assertEquals("[]", NativeBridge.mapGetPropsJson())
        }
    }
}
