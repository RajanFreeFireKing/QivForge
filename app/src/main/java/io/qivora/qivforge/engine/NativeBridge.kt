package io.qivora.qivforge.engine

import android.view.Surface
import io.qivora.qivforge.core.ErrorCode

data class EngineStats(
    val fps: Float = 0.0f,
    val frameMs: Float = 0.0f,
    val drawCalls: Int = 0,
    val triangles: Int = 0
)

data class RayHitResult(
    val hasHit: Boolean = false,
    val hitPointX: Float = 0.0f,
    val hitPointY: Float = 0.0f,
    val hitPointZ: Float = 0.0f,
    val normalX: Float = 0.0f,
    val normalY: Float = 1.0f,
    val normalZ: Float = 0.0f,
    val distance: Float = 0.0f
)

object NativeBridge {
    private var isLoaded = false
    private var hostActorCounter = 1
    private var hostIsPlaying = false
    private var hostIsPaused = false

    init {
        try {
            System.loadLibrary("qivengine")
            isLoaded = true
        } catch (e: UnsatisfiedLinkError) {
            // For unit testing environments on host JVM without libqivengine.so
            isLoaded = false
        }
    }

    fun isNativeLoaded(): Boolean = isLoaded

    fun init(appName: String = "QivForge", targetFps: Int = 60, useVulkan: Boolean = true): ErrorCode {
        if (!isLoaded) return ErrorCode.ERR_CORE_NOT_INITIALIZED
        val code = nativeInit(appName, targetFps, useVulkan)
        return ErrorCode.fromCode(code)
    }

    fun shutdown(): ErrorCode {
        if (!isLoaded) return ErrorCode.ERR_CORE_NOT_INITIALIZED
        val code = nativeShutdown()
        return ErrorCode.fromCode(code)
    }

    fun onSurfaceCreated(surface: Surface): ErrorCode {
        if (!isLoaded) return ErrorCode.ERR_CORE_NOT_INITIALIZED
        val code = nativeOnSurfaceCreated(surface)
        return ErrorCode.fromCode(code)
    }

    fun onSurfaceChanged(width: Int, height: Int): ErrorCode {
        if (!isLoaded) return ErrorCode.ERR_CORE_NOT_INITIALIZED
        val code = nativeOnSurfaceChanged(width, height)
        return ErrorCode.fromCode(code)
    }

    fun onSurfaceDestroyed(): ErrorCode {
        if (!isLoaded) return ErrorCode.ERR_CORE_NOT_INITIALIZED
        val code = nativeOnSurfaceDestroyed()
        return ErrorCode.fromCode(code)
    }

    fun tick(deltaTime: Float): ErrorCode {
        if (!isLoaded) return ErrorCode.ERR_CORE_NOT_INITIALIZED
        val code = nativeTick(deltaTime)
        return ErrorCode.fromCode(code)
    }

    fun getFps(): Float = if (isLoaded) nativeGetFps() else 0.0f
    fun getFrameMs(): Float = if (isLoaded) nativeGetFrameMs() else 0.0f
    fun getDrawCalls(): Int = if (isLoaded) nativeGetDrawCalls() else 1
    fun getTriangles(): Int = if (isLoaded) nativeGetTriangles() else 12

    fun getStats(): EngineStats {
        return EngineStats(
            fps = getFps(),
            frameMs = getFrameMs(),
            drawCalls = getDrawCalls(),
            triangles = getTriangles()
        )
    }

    fun pollNextEvent(outArray: IntArray): Boolean {
        if (!isLoaded || outArray.size < 5) return false
        return nativePollNextEvent(outArray)
    }

    // Scene & Undo Methods (Doc 02 §16 AC2 / Doc 15 M3)
    fun createActor(name: String, parentId: Int = 0): Int {
        return if (isLoaded) {
            nativeCreateActor(name, parentId)
        } else {
            hostActorCounter++
        }
    }

    fun destroyActor(actorId: Int): Boolean {
        return if (isLoaded) {
            nativeDestroyActor(actorId)
        } else {
            true
        }
    }

    fun undo(): Boolean {
        return if (isLoaded) nativeUndo() else true
    }

    fun redo(): Boolean {
        return if (isLoaded) nativeRedo() else true
    }

    fun getActorCount(): Int {
        return if (isLoaded) nativeGetActorCount() else hostActorCounter
    }

    // Instant Play Mode & Physics (Rule R5 & Doc 15 M4)
    fun startPlay(): ErrorCode {
        return if (isLoaded) {
            ErrorCode.fromCode(nativeStartPlay())
        } else {
            hostIsPlaying = true
            hostIsPaused = false
            ErrorCode.OK
        }
    }

    fun pausePlay(): ErrorCode {
        return if (isLoaded) {
            ErrorCode.fromCode(nativePausePlay())
        } else {
            hostIsPaused = true
            ErrorCode.OK
        }
    }

    fun stopPlay(): ErrorCode {
        return if (isLoaded) {
            ErrorCode.fromCode(nativeStopPlay())
        } else {
            hostIsPlaying = false
            hostIsPaused = false
            ErrorCode.OK
        }
    }

    fun isPlaying(): Boolean = if (isLoaded) nativeIsPlaying() else hostIsPlaying
    fun isPaused(): Boolean = if (isLoaded) nativeIsPaused() else hostIsPaused

    fun setVehicleInput(throttle: Float, steer: Float, brake: Float, handbrake: Boolean = false) {
        if (isLoaded) {
            nativeSetVehicleInput(throttle, steer, brake, handbrake)
        }
    }

    fun getVehicleSpeedKmh(): Float = if (isLoaded) nativeGetVehicleSpeedKmh() else 0.0f
    fun getVehicleRpm(): Float = if (isLoaded) nativeGetVehicleRpm() else 800.0f

    fun raycast(
        originX: Float, originY: Float, originZ: Float,
        dirX: Float, dirY: Float, dirZ: Float,
        maxDist: Float = 1000.0f
    ): RayHitResult {
        if (!isLoaded) return RayHitResult()
        val outData = FloatArray(8)
        val hit = nativeRaycast(originX, originY, originZ, dirX, dirY, dirZ, maxDist, outData)
        return if (hit) {
            RayHitResult(
                hasHit = true,
                hitPointX = outData[1],
                hitPointY = outData[2],
                hitPointZ = outData[3],
                normalX = outData[4],
                normalY = outData[5],
                normalZ = outData[6],
                distance = outData[7]
            )
        } else {
            RayHitResult()
        }
    }

    // Scripting Bridge Methods (Doc 08 & Milestone M5)
    fun compileScript(source: String): Boolean {
        if (!isLoaded) return true // Host preview fallback
        return nativeCompileScript(source, null)
    }

    fun attachScript(actorId: Int, source: String): Boolean {
        if (!isLoaded) return true
        return nativeAttachScript(actorId, source)
    }

    fun hotReloadScript(actorId: Int, newSource: String): Boolean {
        if (!isLoaded) return true
        return nativeHotReloadScript(actorId, newSource)
    }

    fun getScriptFieldValue(actorId: Int, fieldName: String): Double {
        if (!isLoaded) return 0.0
        return nativeGetScriptFieldValue(actorId, fieldName)
    }

    fun setScriptFieldValue(actorId: Int, fieldName: String, value: Double) {
        if (isLoaded) {
            nativeSetScriptFieldValue(actorId, fieldName, value)
        }
    }

    // =========================================================================
    // Map Editor Mode & OpenGL ES 3.0 Renderer Bridge
    // =========================================================================
    data class MapStats(
        val fps: Float = 60.0f,
        val frameMs: Float = 16.6f,
        val drawCalls: Int = 0,
        val triangles: Int = 0,
        val loadedChunks: Int = 256,
        val propCount: Int = 0
    )

    fun mapInitDefault() { if (isLoaded) nativeMapInitDefault() }
    fun mapOnGlSurfaceCreated() { if (isLoaded) nativeMapOnGlSurfaceCreated() }
    fun mapOnGlSurfaceChanged(width: Int, height: Int) { if (isLoaded) nativeMapOnGlSurfaceChanged(width, height) }
    fun mapOnGlSurfaceDestroyed() { if (isLoaded) nativeMapOnGlSurfaceDestroyed() }
    fun mapOnGlDrawFrame(deltaTime: Float) { if (isLoaded) nativeMapOnGlDrawFrame(deltaTime) }

    fun mapGetStats(): MapStats {
        if (!isLoaded) return MapStats()
        val f = FloatArray(2)
        val i = IntArray(4)
        nativeMapGetStats(f, i)
        return MapStats(
            fps = f[0],
            frameMs = f[1],
            drawCalls = i[0],
            triangles = i[1],
            loadedChunks = i[2],
            propCount = i[3]
        )
    }

    fun mapSetToolMode(mode: Int) { if (isLoaded) nativeMapSetToolMode(mode) }

    fun mapSetBrush(
        sculptTool: Int,
        radiusMeters: Float,
        strength: Float,
        falloff: Int,
        paintLayer: Int,
        brushShape: Int = 0
    ) {
        if (isLoaded) nativeMapSetBrush(sculptTool, radiusMeters, strength, falloff, paintLayer, brushShape)
    }

    fun mapSetStampSettings(stampShape: Int, radiusMeters: Float, heightMeters: Float, rotationDeg: Float) {
        if (isLoaded) nativeMapSetStampSettings(stampShape, radiusMeters, heightMeters, rotationDeg)
    }

    fun mapSmoothTerrainGaussian(passes: Int = 1): Boolean =
        if (isLoaded) nativeMapSmoothTerrainGaussian(passes) else false

    fun mapApplyStampAt(worldX: Float = 0f, worldZ: Float = 0f, atCameraTarget: Boolean = true): Boolean =
        if (isLoaded) nativeMapApplyStampAt(worldX, worldZ, atCameraTarget) else false

    fun mapSetLayerCustomTextureRgba(layerIdx: Int, width: Int, height: Int, rgba: ByteArray): Boolean =
        if (isLoaded) nativeMapSetLayerCustomTextureRgba(layerIdx, width, height, rgba) else true

    fun mapResetLayerCustomTexture(layerIdx: Int) {
        if (isLoaded) nativeMapResetLayerCustomTexture(layerIdx)
    }

    fun mapHasCustomLayerTexture(layerIdx: Int): Boolean =
        if (isLoaded) nativeMapHasCustomLayerTexture(layerIdx) else false

    // Phase 4: Road Spline Tool & Ocean Water Plane
    fun mapSetRoadSettings(widthMeters: Float, autoFlatten: Boolean) {
        if (isLoaded) nativeMapSetRoadSettings(widthMeters, autoFlatten)
    }

    fun mapStartNewRoad() {
        if (isLoaded) nativeMapStartNewRoad()
    }

    fun mapUndoLastRoadPoint(): Boolean =
        if (isLoaded) nativeMapUndoLastRoadPoint() else false

    fun mapFlattenActiveRoad(): Boolean =
        if (isLoaded) nativeMapFlattenActiveRoad() else false

    fun mapClearRoads() {
        if (isLoaded) nativeMapClearRoads()
    }

    fun mapGetRoadsJson(): String =
        if (isLoaded) nativeMapGetRoadsJson() else "[]"

    fun mapAddRestoredRoad(id: Int, name: String, widthMeters: Float, autoFlatten: Boolean, ptsXYZ: FloatArray) {
        if (isLoaded) nativeMapAddRestoredRoad(id, name, widthMeters, autoFlatten, ptsXYZ)
    }

    fun mapSetWaterSettings(enabled: Boolean, waterLevelMeters: Float) {
        if (isLoaded) nativeMapSetWaterSettings(enabled, waterLevelMeters)
    }

    fun mapSetScatterSettings(
        assetIds: Array<String>,
        density: Float,
        randomScale: Boolean,
        randomRot: Boolean,
        minScale: Float = 0.78f,
        maxScale: Float = 1.48f
    ) {
        if (isLoaded) nativeMapSetScatterSettings(assetIds, density, randomScale, randomRot, minScale, maxScale)
    }

    fun mapApplyScatterAt(worldX: Float = 0f, worldZ: Float = 0f, atCameraTarget: Boolean = true): Int =
        if (isLoaded) nativeMapApplyScatterAt(worldX, worldZ, atCameraTarget) else 0

    fun mapSetActiveMarkerAsset(assetId: String) {
        if (isLoaded) nativeMapSetActiveMarkerAsset(assetId)
    }

    fun mapGetModelPreviewTriangles(assetId: String, maxTris: Int = 96): FloatArray? =
        if (isLoaded) nativeMapGetModelPreviewTriangles(assetId, maxTris) else null

    fun mapSetWalkMode(enabled: Boolean, thirdPerson: Boolean = false) {
        if (isLoaded) nativeMapSetWalkMode(enabled, thirdPerson)
    }

    fun mapWalkMove(strafeX: Float, forwardY: Float, speedMps: Float = 14f, dt: Float = 0.025f) {
        if (isLoaded) nativeMapWalkMove(strafeX, forwardY, speedMps, dt)
    }

    fun mapGetWalkPlayerPos(): FloatArray {
        val out = FloatArray(4)
        if (isLoaded) nativeMapGetWalkPlayerPos(out)
        return out
    }

    fun mapSetPerfSettings(
        lowPoly: Boolean,
        lowRam: Boolean,
        cameraLock: Boolean,
        targetFps: Int,
        drawDistMeters: Float = 3600.0f
    ) {
        if (isLoaded) nativeMapSetPerfSettings(lowPoly, lowRam, cameraLock, targetFps, drawDistMeters)
    }

    fun mapSetVisualSettings(
        wireframe: Boolean,
        collisionHeatmap: Boolean,
        gridSnap: Boolean,
        gridSnapMeters: Float = 2.0f,
        maxSlopeDeg: Float = 42.0f,
        sunElevDeg: Float = 48.0f,
        sunAzimDeg: Float = 45.0f,
        fogDensity: Float = 1.0f
    ) {
        if (isLoaded) {
            nativeMapSetVisualSettings(
                wireframe, collisionHeatmap, gridSnap, gridSnapMeters,
                maxSlopeDeg, sunElevDeg, sunAzimDeg, fogDensity
            )
        }
    }

    fun mapImportHeightmap(
        normalizedHeights: FloatArray,
        width: Int,
        height: Int,
        worldSizeMeters: Float,
        minHeight: Float,
        maxHeight: Float,
        applyGaussianSmooth: Boolean = false
    ): Boolean {
        if (!isLoaded) return true
        return nativeMapImportHeightmap(
            normalizedHeights, width, height, worldSizeMeters, minHeight, maxHeight, applyGaussianSmooth
        )
    }

    fun mapResetSample(worldSizeMeters: Float = 2450.0f) {
        if (isLoaded) nativeMapResetSample(worldSizeMeters)
    }

    fun mapOrbitCamera(dYawDeg: Float, dPitchDeg: Float) { if (isLoaded) nativeMapOrbitCamera(dYawDeg, dPitchDeg) }
    fun mapPanCamera(dNormX: Float, dNormY: Float) { if (isLoaded) nativeMapPanCamera(dNormX, dNormY) }
    fun mapZoomCamera(scaleFactor: Float) { if (isLoaded) nativeMapZoomCamera(scaleFactor) }
    fun mapFocusCenter() { if (isLoaded) nativeMapFocusCenter() }
    fun mapFocusIslandOverview() { if (isLoaded) nativeMapFocusIslandOverview() }
    fun mapFocusSelected() { if (isLoaded) nativeMapFocusSelected() }
    fun mapDoubleTapFocus(normX: Float, normY: Float) { if (isLoaded) nativeMapDoubleTapFocus(normX, normY) }

    fun mapGetCamera(): FloatArray {
        val cam = FloatArray(6)
        if (isLoaded) nativeMapGetCamera(cam)
        return cam
    }

    fun mapSetCamera(cam: FloatArray) {
        if (isLoaded && cam.size >= 6) nativeMapSetCamera(cam)
    }

    fun mapTouchDown(normX: Float, normY: Float) { if (isLoaded) nativeMapTouchDown(normX, normY) }
    fun mapTouchMove(normX: Float, normY: Float, dNormX: Float, dNormY: Float, dt: Float) {
        if (isLoaded) nativeMapTouchMove(normX, normY, dNormX, dNormY, dt)
    }
    fun mapTouchUp() { if (isLoaded) nativeMapTouchUp() }
    fun mapTouchTap(normX: Float, normY: Float) { if (isLoaded) nativeMapTouchTap(normX, normY) }

    fun mapUndo(): Boolean = if (isLoaded) nativeMapUndo() else false
    fun mapRedo(): Boolean = if (isLoaded) nativeMapRedo() else false
    fun mapCanUndo(): Boolean = if (isLoaded) nativeMapCanUndo() else false
    fun mapCanRedo(): Boolean = if (isLoaded) nativeMapCanRedo() else false

    fun mapRegisterGltfModel(assetId: String, displayName: String, bytes: ByteArray, isGlb: Boolean): String {
        if (!isLoaded) return "OK"
        return nativeMapRegisterGltfModel(assetId, displayName, bytes, isGlb)
    }

    fun mapGetModelTextureCount(assetId: String): Int =
        if (isLoaded) nativeMapGetModelTextureCount(assetId) else 0

    fun mapGetModelTextureEncoded(assetId: String, texIdx: Int): ByteArray? =
        if (isLoaded) nativeMapGetModelTextureEncoded(assetId, texIdx) else null

    fun mapSetModelTextureRgba(assetId: String, texIdx: Int, width: Int, height: Int, rgba: ByteArray): Boolean =
        if (isLoaded) nativeMapSetModelTextureRgba(assetId, texIdx, width, height, rgba) else true

    fun mapGetModelAnimCount(assetId: String): Int =
        if (isLoaded) nativeMapGetModelAnimCount(assetId) else 0

    fun mapGetModelAnimName(assetId: String, animIdx: Int): String =
        if (isLoaded) nativeMapGetModelAnimName(assetId, animIdx) else ""

    fun mapGetModelAnimDuration(assetId: String, animIdx: Int): Float =
        if (isLoaded) nativeMapGetModelAnimDuration(assetId, animIdx) else 1.0f

    fun mapSetActivePlacementAsset(assetId: String) {
        if (isLoaded) nativeMapSetActivePlacementAsset(assetId)
    }

    fun mapPlacePropAt(assetId: String, x: Float, z: Float): Int =
        if (isLoaded) nativeMapPlacePropAt(assetId, x, z) else 0

    fun mapSelectProp(propId: Int): Boolean =
        if (isLoaded) nativeMapSelectProp(propId) else false

    fun mapGetSelectedPropId(): Int =
        if (isLoaded) nativeMapGetSelectedPropId() else 0

    fun mapSetPropVisible(propId: Int, visible: Boolean): Boolean =
        if (isLoaded) nativeMapSetPropVisible(propId, visible) else false

    fun mapSetPropLocked(propId: Int, locked: Boolean): Boolean =
        if (isLoaded) nativeMapSetPropLocked(propId, locked) else false

    fun mapRenameProp(propId: Int, newName: String): Boolean =
        if (isLoaded) nativeMapRenameProp(propId, newName) else false

    fun mapDuplicateProp(propId: Int): Int =
        if (isLoaded) nativeMapDuplicateProp(propId) else 0

    fun mapDeletePropById(propId: Int): Boolean =
        if (isLoaded) nativeMapDeletePropById(propId) else false

    fun mapUpdateSelectedPropTransform(
        px: Float, py: Float, pz: Float,
        rx: Float, ry: Float, rz: Float,
        sx: Float, sy: Float, sz: Float
    ): Boolean = if (isLoaded) nativeMapUpdateSelectedPropTransform(px, py, pz, rx, ry, rz, sx, sy, sz) else false

    fun mapSnapSelectedPropToTerrain(): Boolean =
        if (isLoaded) nativeMapSnapSelectedPropToTerrain() else false

    fun mapDeleteSelectedProp(): Boolean =
        if (isLoaded) nativeMapDeleteSelectedProp() else false

    fun mapSetSelectedPropAnim(animIdx: Int, playing: Boolean, loop: Boolean, timeSec: Float = -1.0f): Boolean =
        if (isLoaded) nativeMapSetSelectedPropAnim(animIdx, playing, loop, timeSec) else false

    fun mapGetPropsJson(): String =
        if (isLoaded) nativeMapGetPropsJson() else "[]"

    fun mapClearProps() { if (isLoaded) nativeMapClearProps() }

    fun mapAddRestoredProp(
        id: Int, parentId: Int = 0, assetId: String, name: String, category: String = "Props",
        visible: Boolean = true, locked: Boolean = false,
        px: Float, py: Float, pz: Float,
        rx: Float, ry: Float, rz: Float,
        sx: Float, sy: Float, sz: Float,
        animIdx: Int, animPlaying: Boolean, animLoop: Boolean, animTime: Float
    ) {
        if (isLoaded) {
            nativeMapAddRestoredProp(
                id, parentId, assetId, name, category, visible, locked,
                px, py, pz, rx, ry, rz, sx, sy, sz, animIdx, animPlaying, animLoop, animTime
            )
        }
    }

    fun mapExportCompactTerrain(
        gridRes: Int,
        splatRes: Int,
        outHeights: ShortArray,
        outSplats: ByteArray,
        outMeta: FloatArray
    ): Boolean = if (isLoaded) nativeMapExportCompactTerrain(gridRes, splatRes, outHeights, outSplats, outMeta) else false

    fun mapImportCompactTerrain(
        gridRes: Int,
        splatRes: Int,
        heights: ShortArray,
        splats: ByteArray,
        worldSize: Float,
        minH: Float,
        maxH: Float
    ): Boolean = if (isLoaded) nativeMapImportCompactTerrain(gridRes, splatRes, heights, splats, worldSize, minH, maxH) else false

    fun mapExportObj(path: String, lodStep: Int, includeVertexColors: Boolean): Boolean =
        if (isLoaded) nativeMapExportObj(path, lodStep, includeVertexColors) else false

    fun mapExportGlb(path: String, lodStep: Int, includeVertexColors: Boolean): Boolean =
        if (isLoaded) nativeMapExportGlb(path, lodStep, includeVertexColors) else false

    fun mapClearRuler() { if (isLoaded) nativeMapClearRuler() }

    /**
     * Returns [hasA, ax, ay, az, hasB, bx, by, bz, midNormX, midNormY, midVisible].
     */
    fun mapGetRulerState(): FloatArray {
        val out = FloatArray(11)
        if (isLoaded) nativeMapGetRulerState(out)
        return out
    }

    // Phase 2: Multi-Select, Snap & Align, Random Placement, Group Copy-Paste & Prefabs
    fun mapSetPlacementOptions(randomRotScale: Boolean, autoAlignSlope: Boolean, multiSelectMode: Boolean) {
        if (isLoaded) nativeMapSetPlacementOptions(randomRotScale, autoAlignSlope, multiSelectMode)
    }

    fun mapSelectPropsByIds(ids: IntArray) {
        if (isLoaded) nativeMapSelectPropsByIds(ids)
    }

    fun mapTogglePropSelection(propId: Int): Boolean =
        if (isLoaded) nativeMapTogglePropSelection(propId) else false

    fun mapSelectPropsInRect(minX: Float, minY: Float, maxX: Float, maxY: Float, additive: Boolean): Int =
        if (isLoaded) nativeMapSelectPropsInRect(minX, minY, maxX, maxY, additive) else 0

    fun mapClearPropSelection() {
        if (isLoaded) nativeMapClearPropSelection()
    }

    fun mapGetSelectedPropIds(): List<Int> =
        if (isLoaded) nativeMapGetSelectedPropIds().toList() else emptyList()

    fun mapDuplicateSelectedGroup(offsetX: Float = 8.0f, offsetZ: Float = 8.0f): Int =
        if (isLoaded) nativeMapDuplicateSelectedGroup(offsetX, offsetZ) else 0

    fun mapDeleteSelectedGroup(): Int =
        if (isLoaded) nativeMapDeleteSelectedGroup() else 0

    fun mapSnapSelectedPropsToTerrain(alignToSlope: Boolean = false): Boolean =
        if (isLoaded) nativeMapSnapSelectedPropsToTerrain(alignToSlope) else false

    fun mapRotateSelectedGroupY(deltaDeg: Float): Boolean =
        if (isLoaded) nativeMapRotateSelectedGroupY(deltaDeg) else false

    fun mapScaleSelectedGroup(factor: Float): Boolean =
        if (isLoaded) nativeMapScaleSelectedGroup(factor) else false

    fun mapSaveSelectionAsPrefab(prefabId: String, prefabName: String): Boolean =
        if (isLoaded) nativeMapSaveSelectionAsPrefab(prefabId, prefabName) else false

    fun mapPlacePrefabAt(prefabId: String, worldX: Float = 0f, worldZ: Float = 0f, atCameraTarget: Boolean = true): Int =
        if (isLoaded) nativeMapPlacePrefabAt(prefabId, worldX, worldZ, atCameraTarget) else 0

    fun mapGetPrefabsJson(): String =
        if (isLoaded) nativeMapGetPrefabsJson() else "[]"

    fun mapClearPrefabs() {
        if (isLoaded) nativeMapClearPrefabs()
    }

    fun mapAddRestoredPrefab(
        prefabId: String, prefabName: String,
        assetIds: Array<String>, names: Array<String>, categories: Array<String>,
        relPos3: FloatArray, rots3: FloatArray, scales3: FloatArray
    ) {
        if (isLoaded) {
            nativeMapAddRestoredPrefab(prefabId, prefabName, assetIds, names, categories, relPos3, rots3, scales3)
        }
    }

    fun mapDeletePrefab(prefabId: String): Boolean =
        if (isLoaded) nativeMapDeletePrefab(prefabId) else false

    // External native signatures
    private external fun nativeInit(appName: String, targetFps: Int, useVulkan: Boolean): Int
    private external fun nativeShutdown(): Int
    private external fun nativeOnSurfaceCreated(surface: Surface): Int
    private external fun nativeOnSurfaceChanged(width: Int, height: Int): Int
    private external fun nativeOnSurfaceDestroyed(): Int
    private external fun nativeTick(deltaTime: Float): Int
    private external fun nativeGetFps(): Float
    private external fun nativeGetFrameMs(): Float
    private external fun nativeGetDrawCalls(): Int
    private external fun nativeGetTriangles(): Int
    private external fun nativePollNextEvent(outData: IntArray): Boolean

    private external fun nativeCreateActor(name: String, parentId: Int): Int
    private external fun nativeDestroyActor(actorId: Int): Boolean
    private external fun nativeUndo(): Boolean
    private external fun nativeRedo(): Boolean
    private external fun nativeGetActorCount(): Int

    private external fun nativeStartPlay(): Int
    private external fun nativePausePlay(): Int
    private external fun nativeStopPlay(): Int
    private external fun nativeIsPlaying(): Boolean
    private external fun nativeIsPaused(): Boolean
    private external fun nativeSetVehicleInput(throttle: Float, steer: Float, brake: Float, handbrake: Boolean)
    private external fun nativeGetVehicleSpeedKmh(): Float
    private external fun nativeGetVehicleRpm(): Float
    private external fun nativeRaycast(
        ox: Float, oy: Float, oz: Float,
        dx: Float, dy: Float, dz: Float,
        maxDist: Float,
        outHitData: FloatArray
    ): Boolean

    private external fun nativeCompileScript(scriptSource: String, outDiagnostics: Array<String>?): Boolean
    private external fun nativeAttachScript(actorId: Int, scriptSource: String): Boolean
    private external fun nativeHotReloadScript(actorId: Int, newSource: String): Boolean
    private external fun nativeGetScriptFieldValue(actorId: Int, fieldName: String): Double
    private external fun nativeSetScriptFieldValue(actorId: Int, fieldName: String, value: Double)

    private external fun nativeMapInitDefault()
    private external fun nativeMapOnGlSurfaceCreated()
    private external fun nativeMapOnGlSurfaceChanged(width: Int, height: Int)
    private external fun nativeMapOnGlSurfaceDestroyed()
    private external fun nativeMapOnGlDrawFrame(deltaTime: Float)
    private external fun nativeMapGetStats(outFloats: FloatArray, outInts: IntArray)
    private external fun nativeMapSetToolMode(mode: Int)
    private external fun nativeMapSetBrush(sculptTool: Int, radiusMeters: Float, strength: Float, falloff: Int, paintLayer: Int, brushShape: Int)
    private external fun nativeMapSetPerfSettings(lowPoly: Boolean, lowRam: Boolean, cameraLock: Boolean, targetFps: Int, drawDistMeters: Float)
    private external fun nativeMapSetVisualSettings(
        wireframe: Boolean, collisionHeatmap: Boolean, gridSnap: Boolean,
        gridSnapMeters: Float, maxSlopeDeg: Float, sunElevDeg: Float, sunAzimDeg: Float, fogDensity: Float
    )
    private external fun nativeMapImportHeightmap(
        normalizedHeights: FloatArray, width: Int, height: Int,
        worldSizeMeters: Float, minHeight: Float, maxHeight: Float, applyGaussianSmooth: Boolean
    ): Boolean
    private external fun nativeMapResetSample(worldSizeMeters: Float)
    private external fun nativeMapOrbitCamera(dYawDeg: Float, dPitchDeg: Float)
    private external fun nativeMapPanCamera(dNormX: Float, dNormY: Float)
    private external fun nativeMapZoomCamera(scaleFactor: Float)
    private external fun nativeMapFocusCenter()
    private external fun nativeMapFocusIslandOverview()
    private external fun nativeMapFocusSelected()
    private external fun nativeMapDoubleTapFocus(normX: Float, normY: Float)
    private external fun nativeMapGetCamera(outCam: FloatArray)
    private external fun nativeMapSetCamera(camParams: FloatArray)
    private external fun nativeMapTouchDown(normX: Float, normY: Float)
    private external fun nativeMapTouchMove(normX: Float, normY: Float, dNormX: Float, dNormY: Float, dt: Float)
    private external fun nativeMapTouchUp()
    private external fun nativeMapTouchTap(normX: Float, normY: Float)
    private external fun nativeMapUndo(): Boolean
    private external fun nativeMapRedo(): Boolean
    private external fun nativeMapCanUndo(): Boolean
    private external fun nativeMapCanRedo(): Boolean
    private external fun nativeMapRegisterGltfModel(assetId: String, displayName: String, bytes: ByteArray, isGlb: Boolean): String
    private external fun nativeMapGetModelTextureCount(assetId: String): Int
    private external fun nativeMapGetModelTextureEncoded(assetId: String, texIdx: Int): ByteArray?
    private external fun nativeMapSetModelTextureRgba(assetId: String, texIdx: Int, width: Int, height: Int, rgbaBytes: ByteArray): Boolean
    private external fun nativeMapGetModelAnimCount(assetId: String): Int
    private external fun nativeMapGetModelAnimName(assetId: String, animIdx: Int): String
    private external fun nativeMapGetModelAnimDuration(assetId: String, animIdx: Int): Float
    private external fun nativeMapSetActivePlacementAsset(assetId: String)
    private external fun nativeMapPlacePropAt(assetId: String, x: Float, z: Float): Int
    private external fun nativeMapSelectProp(propId: Int): Boolean
    private external fun nativeMapGetSelectedPropId(): Int
    private external fun nativeMapSetPropVisible(propId: Int, visible: Boolean): Boolean
    private external fun nativeMapSetPropLocked(propId: Int, locked: Boolean): Boolean
    private external fun nativeMapRenameProp(propId: Int, newName: String): Boolean
    private external fun nativeMapDuplicateProp(propId: Int): Int
    private external fun nativeMapDeletePropById(propId: Int): Boolean
    private external fun nativeMapUpdateSelectedPropTransform(
        px: Float, py: Float, pz: Float,
        rx: Float, ry: Float, rz: Float,
        sx: Float, sy: Float, sz: Float
    ): Boolean
    private external fun nativeMapSnapSelectedPropToTerrain(): Boolean
    private external fun nativeMapDeleteSelectedProp(): Boolean
    private external fun nativeMapSetSelectedPropAnim(animIdx: Int, playing: Boolean, loop: Boolean, timeSec: Float): Boolean
    private external fun nativeMapGetPropsJson(): String
    private external fun nativeMapClearProps()
    private external fun nativeMapAddRestoredProp(
        id: Int, parentId: Int, assetId: String, name: String, category: String,
        visible: Boolean, locked: Boolean,
        px: Float, py: Float, pz: Float,
        rx: Float, ry: Float, rz: Float,
        sx: Float, sy: Float, sz: Float,
        animIdx: Int, animPlaying: Boolean, animLoop: Boolean, animTime: Float
    )
    private external fun nativeMapExportCompactTerrain(
        gridRes: Int, splatRes: Int, outHeights: ShortArray, outSplats: ByteArray, outMeta: FloatArray
    ): Boolean
    private external fun nativeMapImportCompactTerrain(
        gridRes: Int, splatRes: Int, heights: ShortArray, splats: ByteArray,
        worldSize: Float, minH: Float, maxH: Float
    ): Boolean
    private external fun nativeMapExportObj(path: String, lodStep: Int, includeVertexColors: Boolean): Boolean
    private external fun nativeMapExportGlb(path: String, lodStep: Int, includeVertexColors: Boolean): Boolean
    private external fun nativeMapClearRuler()
    private external fun nativeMapGetRulerState(outData: FloatArray)
    private external fun nativeMapSetPlacementOptions(randomRotScale: Boolean, autoAlignSlope: Boolean, multiSelectMode: Boolean)
    private external fun nativeMapSelectPropsByIds(ids: IntArray)
    private external fun nativeMapTogglePropSelection(propId: Int): Boolean
    private external fun nativeMapSelectPropsInRect(minX: Float, minY: Float, maxX: Float, maxY: Float, additive: Boolean): Int
    private external fun nativeMapClearPropSelection()
    private external fun nativeMapGetSelectedPropIds(): IntArray
    private external fun nativeMapDuplicateSelectedGroup(offsetX: Float, offsetZ: Float): Int
    private external fun nativeMapDeleteSelectedGroup(): Int
    private external fun nativeMapSnapSelectedPropsToTerrain(alignToSlope: Boolean): Boolean
    private external fun nativeMapRotateSelectedGroupY(deltaDeg: Float): Boolean
    private external fun nativeMapScaleSelectedGroup(factor: Float): Boolean
    private external fun nativeMapSaveSelectionAsPrefab(prefabId: String, prefabName: String): Boolean
    private external fun nativeMapPlacePrefabAt(prefabId: String, worldX: Float, worldZ: Float, atCameraTarget: Boolean): Int
    private external fun nativeMapGetPrefabsJson(): String
    private external fun nativeMapClearPrefabs()
    private external fun nativeMapAddRestoredPrefab(
        prefabId: String, prefabName: String,
        assetIds: Array<String>, names: Array<String>, categories: Array<String>,
        relPos3: FloatArray, rots3: FloatArray, scales3: FloatArray
    )
    private external fun nativeMapDeletePrefab(prefabId: String): Boolean
    private external fun nativeMapSetStampSettings(stampShape: Int, radiusMeters: Float, heightMeters: Float, rotationDeg: Float)
    private external fun nativeMapSmoothTerrainGaussian(passes: Int): Boolean
    private external fun nativeMapApplyStampAt(worldX: Float, worldZ: Float, atCameraTarget: Boolean): Boolean
    private external fun nativeMapSetLayerCustomTextureRgba(layerIdx: Int, width: Int, height: Int, rgba: ByteArray): Boolean
    private external fun nativeMapResetLayerCustomTexture(layerIdx: Int)
    private external fun nativeMapHasCustomLayerTexture(layerIdx: Int): Boolean
    private external fun nativeMapSetRoadSettings(widthMeters: Float, autoFlatten: Boolean)
    private external fun nativeMapStartNewRoad()
    private external fun nativeMapUndoLastRoadPoint(): Boolean
    private external fun nativeMapFlattenActiveRoad(): Boolean
    private external fun nativeMapClearRoads()
    private external fun nativeMapGetRoadsJson(): String
    private external fun nativeMapAddRestoredRoad(id: Int, name: String, widthMeters: Float, autoFlatten: Boolean, ptsXYZ: FloatArray)
    private external fun nativeMapSetWaterSettings(enabled: Boolean, waterLevelMeters: Float)
    private external fun nativeMapSetScatterSettings(
        assetIds: Array<String>, density: Float, randomScale: Boolean, randomRot: Boolean,
        minScale: Float, maxScale: Float
    )
    private external fun nativeMapApplyScatterAt(worldX: Float, worldZ: Float, atCameraTarget: Boolean): Int
    private external fun nativeMapSetActiveMarkerAsset(assetId: String)
    private external fun nativeMapGetModelPreviewTriangles(assetId: String, maxTris: Int): FloatArray?
    private external fun nativeMapSetWalkMode(enabled: Boolean, thirdPerson: Boolean)
    private external fun nativeMapWalkMove(strafeX: Float, forwardY: Float, speedMps: Float, dt: Float)
    private external fun nativeMapGetWalkPlayerPos(outPos: FloatArray)
}
