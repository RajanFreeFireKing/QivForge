package io.qivora.qivforge

import io.qivora.qivforge.engine.NativeBridge
import io.qivora.qivforge.mapeditor.AssetThumbnailGenerator
import io.qivora.qivforge.mapeditor.BrMarkerType
import io.qivora.qivforge.mapeditor.BrushShapeMode
import io.qivora.qivforge.mapeditor.CustomModelEntry
import io.qivora.qivforge.mapeditor.MapLayoutSerializer
import io.qivora.qivforge.mapeditor.MapToolMode
import io.qivora.qivforge.mapeditor.ScatterBiomeMode
import io.qivora.qivforge.mapeditor.StampPreset
import io.qivora.qivforge.mapeditor.parseRulerState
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
        val validJson = """[{"id":5,"parentId":2,"assetId":"tree","name":"Pine_5","category":"Trees","visible":false,"locked":true,"pos":[10.5,2.0,20.5],"rot":[0,90,0],"scale":[2,2,2],"animIndex":0,"animPlaying":false,"animLoop":true,"animTime":0.5}]"""
        val parsed = MapLayoutSerializer.parsePropsJson(validJson)
        assertEquals(1, parsed.size)
        assertEquals(5, parsed[0].id)
        assertEquals(2, parsed[0].parentId)
        assertEquals("tree", parsed[0].assetId)
        assertEquals("Trees", parsed[0].category)
        assertFalse(parsed[0].visible)
        assertTrue(parsed[0].locked)
        assertEquals(90.0f, parsed[0].rotY, 0.01f)
        assertFalse(parsed[0].animPlaying)

        val corrupt = MapLayoutSerializer.parsePropsJson("{ bad json }")
        assertTrue(corrupt.isEmpty())
    }

    @Test
    fun testPhase1RulerDistanceAndHostBridge() {
        val r = parseRulerState(
            floatArrayOf(1f, 0f, 0f, 0f, 1f, 30f, 40f, 0f, 0.5f, 0.5f, 1f)
        )
        assertTrue(r.hasA && r.hasB && r.midVisible)
        assertEquals(50.0f, r.distance3dMeters(), 0.01f)
        assertEquals(30.0f, r.distanceHorizMeters(), 0.01f)
        assertEquals(12, MapToolMode.RULER.nativeId)

        if (!NativeBridge.isNativeLoaded()) {
            NativeBridge.mapSetVisualSettings(wireframe = true, collisionHeatmap = true, gridSnap = true)
            NativeBridge.mapFocusIslandOverview()
            NativeBridge.mapFocusSelected()
            NativeBridge.mapDoubleTapFocus(0.5f, 0.5f)
            assertFalse(NativeBridge.mapSetPropVisible(1, false))
            assertFalse(NativeBridge.mapSetPropLocked(1, true))
            assertEquals(11, NativeBridge.mapGetRulerState().size)
        }
    }

    @Test
    fun testPhase2PrefabsAndGroupHostSafety() {
        val prefabsJson = """[{"id":"pf_village","name":"Village_1","items":[{"assetId":"house","name":"House_1","category":"Houses","relPos":[0,0,0],"rot":[0,0,0],"scale":[2,2,2]},{"assetId":"tree","name":"Tree_2","category":"Trees","relPos":[5,0,3],"rot":[0,45,0],"scale":[2,2,2]}]}]"""
        val parsed = MapLayoutSerializer.parsePrefabsJson(prefabsJson)
        assertEquals(1, parsed.size)
        assertEquals("pf_village", parsed[0].id)
        assertEquals("Village_1", parsed[0].name)
        assertEquals(2, parsed[0].itemCount)

        if (!NativeBridge.isNativeLoaded()) {
            NativeBridge.mapSetPlacementOptions(randomRotScale = true, autoAlignSlope = true, multiSelectMode = true)
            assertEquals(0, NativeBridge.mapSelectPropsInRect(0.1f, 0.1f, 0.9f, 0.9f, false))
            assertTrue(NativeBridge.mapGetSelectedPropIds().isEmpty())
            assertEquals(0, NativeBridge.mapDuplicateSelectedGroup(8f, 8f))
            assertEquals(0, NativeBridge.mapDeleteSelectedGroup())
            assertFalse(NativeBridge.mapSnapSelectedPropsToTerrain(true))
            assertFalse(NativeBridge.mapRotateSelectedGroupY(45f))
            assertFalse(NativeBridge.mapScaleSelectedGroup(1.1f))
            assertFalse(NativeBridge.mapSaveSelectionAsPrefab("pf_1", "Compound_1"))
            assertEquals("[]", NativeBridge.mapGetPrefabsJson())
        }
    }

    @Test
    fun testPhase3StampGaussianAndCustomTextureHostSafety() {
        assertEquals(0, BrushShapeMode.SOFT_CIRCLE.nativeId)
        assertEquals(1, BrushShapeMode.NOISE_BRUSH.nativeId)
        assertEquals(8, MapToolMode.STAMP.nativeId)
        assertEquals(4, StampPreset.entries.size)

        if (!NativeBridge.isNativeLoaded()) {
            NativeBridge.mapSetBrush(0, 40f, 0.7f, 0, 1, BrushShapeMode.NOISE_BRUSH.nativeId)
            NativeBridge.mapSetStampSettings(StampPreset.RIDGE.nativeId, 90f, 50f, 45f)
            assertFalse(NativeBridge.mapSmoothTerrainGaussian(1))
            assertFalse(NativeBridge.mapApplyStampAt(0f, 0f, atCameraTarget = true))
            assertFalse(NativeBridge.mapHasCustomLayerTexture(0))
            assertTrue(NativeBridge.mapSetLayerCustomTextureRgba(0, 4, 4, ByteArray(64)))
        }
    }

    @Test
    fun testPhase4RoadAndWaterHostSafety() {
        assertEquals(9, MapToolMode.ROAD_SPLINE.nativeId)
        val sceneJson = MapLayoutSerializer.buildSceneJson(
            lowPolyPreview = true,
            lowRamSafeMode = true,
            cameraLock = true,
            customModels = emptyList(),
            waterEnabled = true,
            waterLevelMeters = 12.5f
        )
        assertTrue(sceneJson.isSuccess)
        val txt = sceneJson.getOrThrow()
        assertTrue(txt.contains("\"water\""))
        assertTrue(txt.contains("12.5"))
        assertTrue(txt.contains("\"roads\""))

        if (!NativeBridge.isNativeLoaded()) {
            NativeBridge.mapSetRoadSettings(12f, true)
            NativeBridge.mapStartNewRoad()
            assertFalse(NativeBridge.mapUndoLastRoadPoint())
            assertFalse(NativeBridge.mapFlattenActiveRoad())
            assertEquals("[]", NativeBridge.mapGetRoadsJson())
            NativeBridge.mapSetWaterSettings(true, 5.0f)
        }
    }

    @Test
    fun testPhase5ScatterMarkersThumbnailsAndJson() {
        assertEquals(10, MapToolMode.SCATTER.nativeId)
        assertEquals(11, MapToolMode.MARKER_PIN.nativeId)
        assertEquals(4, BrMarkerType.entries.size)
        assertTrue(BrMarkerType.PLAYER_SPAWN.assetId == "marker_player")
        assertTrue(ScatterBiomeMode.GRASS_AND_TREES.assetIds.contains("grass"))
        assertTrue(ScatterBiomeMode.GRASS_AND_TREES.assetIds.contains("tree"))

        // Verify pure isometric projection math stays finite and centered
        val isoCenter = AssetThumbnailGenerator.projectPointIsometric(0f, 0f, 0f, 96f)
        assertEquals(48f, isoCenter[0], 0.01f)
        val isoTop = AssetThumbnailGenerator.projectPointIsometric(0f, 1f, 0f, 96f)
        assertTrue(isoTop[1] < isoCenter[1])

        // Scene JSON contains explicit "markers" block for game-server/runtime use
        val sceneJson = MapLayoutSerializer.buildSceneJson(
            lowPolyPreview = true,
            lowRamSafeMode = true,
            cameraLock = true,
            customModels = emptyList(),
            waterEnabled = true,
            waterLevelMeters = 2.0f
        )
        assertTrue(sceneJson.isSuccess)
        assertTrue(sceneJson.getOrThrow().contains("\"markers\""))

        if (!NativeBridge.isNativeLoaded()) {
            NativeBridge.mapSetScatterSettings(arrayOf("grass", "tree"), 0.6f, true, true)
            assertEquals(0, NativeBridge.mapApplyScatterAt(1200f, 1200f, false))
            NativeBridge.mapSetActiveMarkerAsset("marker_loot")
            assertEquals(null, NativeBridge.mapGetModelPreviewTriangles("house"))
        }
    }

    @Test
    fun testPhase6WalkModeRulerAndEnvControls() {
        assertEquals(12, MapToolMode.RULER.nativeId)
        assertEquals(13, MapToolMode.WALK.nativeId)

        // Verify 3D + horizontal ruler distance math across hills
        val ruler = parseRulerState(
            floatArrayOf(1f, 100f, 10f, 200f, 1f, 130f, 50f, 200f, 0.5f, 0.4f, 1f)
        )
        assertTrue(ruler.hasA && ruler.hasB && ruler.midVisible)
        assertEquals(30f, ruler.distanceHorizMeters(), 0.01f)
        assertEquals(50f, ruler.distance3dMeters(), 0.01f)

        if (!NativeBridge.isNativeLoaded()) {
            NativeBridge.mapSetWalkMode(true, thirdPerson = true)
            NativeBridge.mapWalkMove(0.5f, 1.0f, 14f, 0.025f)
            val pos = NativeBridge.mapGetWalkPlayerPos()
            assertEquals(4, pos.size)
            NativeBridge.mapSetWalkMode(false, false)
        }
    }

    @Test
    fun testPhase7AutoSaveRecoveryAndAnimationScrub() {
        val tmpDir = kotlin.io.path.createTempDirectory("qivforge_autosave_test").toFile()
        try {
            assertFalse(MapLayoutSerializer.hasAutoSave(tmpDir))
            val saved = MapLayoutSerializer.saveAutoSave(
                workspaceDir = tmpDir,
                lowPolyPreview = true,
                lowRamSafeMode = true,
                cameraLock = true,
                customModels = emptyList(),
                waterEnabled = true,
                waterLevelMeters = 7.5f
            )
            assertTrue(saved)
            assertTrue(MapLayoutSerializer.hasAutoSave(tmpDir))
            val restoredJson = MapLayoutSerializer.readAutoSaveJson(tmpDir)
            assertTrue(restoredJson != null && restoredJson.contains("\"water\"") && restoredJson.contains("7.5"))

            MapLayoutSerializer.clearAutoSave(tmpDir)
            assertFalse(MapLayoutSerializer.hasAutoSave(tmpDir))
        } finally {
            tmpDir.deleteRecursively()
        }

        // Verify animTime serialization + host scrub call safety
        val samplePropsJson = """[{"id":1,"parentId":0,"assetId":"character","name":"Bot_1","category":"Props","visible":true,"locked":false,"pos":[1200,20,1200],"rot":[0,90,0],"scale":[2,2,2],"animIndex":1,"animPlaying":false,"animLoop":true,"animTime":0.75}]"""
        val parsed = MapLayoutSerializer.parsePropsJson(samplePropsJson)
        assertEquals(1, parsed.size)
        assertEquals(0.75f, parsed[0].animTime, 0.001f)
        assertFalse(parsed[0].animPlaying)

        if (!NativeBridge.isNativeLoaded()) {
            assertFalse(NativeBridge.mapSetSelectedPropAnim(animIdx = 1, playing = false, loop = true, timeSec = 0.75f))
        }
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
