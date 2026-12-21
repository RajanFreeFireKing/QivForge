package io.qivora.qivforge.mapeditor

import android.app.ActivityManager
import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import io.qivora.qivforge.engine.EngineStats
import io.qivora.qivforge.engine.NativeBridge
import io.qivora.qivforge.theme.LocalQivTheme
import io.qivora.qivforge.ui.viewport.StatsBadge
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import kotlin.math.hypot
import kotlin.math.roundToInt

@Composable
fun MapEditorScreen(
    onOpenHub: () -> Unit,
    onOpenSettings: () -> Unit
) {
    val theme = LocalQivTheme.current
    val context = LocalContext.current
    val lifecycleOwner = LocalLifecycleOwner.current
    val scope = rememberCoroutineScope()

    val workspaceDir = remember {
        File(context.filesDir, "map_editor_workspace").apply {
            mkdirs()
            File(this, "assets").mkdirs()
        }
    }

    // Detect device RAM safely to pre-configure low-RAM safe settings
    val isLowRamDevice = remember {
        try {
            val am = context.getSystemService(Context.ACTIVITY_SERVICE) as? ActivityManager
            val mi = ActivityManager.MemoryInfo()
            am?.getMemoryInfo(mi)
            (mi.lowMemory) || (mi.totalMem in 1L..3_800_000_000L)
        } catch (_: Throwable) {
            false
        }
    }

    // Scene Tabs Workspace State
    var sceneTabs by remember {
        mutableStateOf(listOf(SceneTabWorkspace(id = "scene_1", title = "Island_Main")))
    }
    var activeSceneTabId by remember { mutableStateOf("scene_1") }
    var nextSceneCounter by remember { mutableIntStateOf(2) }

    // Core Tool & Brush State
    var toolMode by remember { mutableStateOf(MapToolMode.CAMERA) }
    var sculptBrush by remember { mutableStateOf(MapSculptBrush.RAISE) }
    var brushSizeMeters by remember { mutableFloatStateOf(35.0f) }
    var brushStrength by remember { mutableFloatStateOf(0.55f) }
    var brushFalloff by remember { mutableIntStateOf(0) } // 0=Smooth, 1=Linear, 2=Sharp
    var selectedSplatLayer by remember { mutableIntStateOf(0) } // 0=Grass, 1=Sand, 2=Rock, 3=Road

    // Performance & Godot Visual Settings
    var lowPolyPreview by remember { mutableStateOf(isLowRamDevice) }
    var lowRamSafeMode by remember { mutableStateOf(isLowRamDevice) }
    var drawDistanceMeters by remember { mutableFloatStateOf(if (isLowRamDevice) 1600f else 3600f) }
    var cameraLockDuringPaint by remember { mutableStateOf(true) }
    var visualSettings by remember { mutableStateOf(MapVisualSettingsUi()) }
    var isPreviewPlaying by remember { mutableStateOf(false) }
    var walkThirdPerson by remember { mutableStateOf(false) }
    var walkSprint by remember { mutableStateOf(false) }
    var walkPlayerPos by remember { mutableStateOf(FloatArray(4)) }
    var viewportSizePx by remember { mutableStateOf(IntSize(1280, 720)) }

    // Mobile Glass HUD Dock States
    var leftDockOpen by remember { mutableStateOf(false) }
    var rightDockOpen by remember { mutableStateOf(false) }
    var leftDockMini by remember { mutableStateOf(false) }
    var rightDockMini by remember { mutableStateOf(false) }
    var leftDockOpacity by remember { mutableFloatStateOf(0.82f) }
    var rightDockOpacity by remember { mutableFloatStateOf(0.82f) }
    var showBottomDock by remember { mutableStateOf(true) }

    // Map & Scene Live State
    var isDirty by remember { mutableStateOf(false) }
    var canUndo by remember { mutableStateOf(false) }
    var canRedo by remember { mutableStateOf(false) }
    var autoSaveLabel by remember { mutableStateOf("Ready") }
    var isBusy by remember { mutableStateOf(false) }
    var busyMessage by remember { mutableStateOf("") }

    var worldSizeMeters by remember { mutableFloatStateOf(2450.0f) }
    var minHeightMeters by remember { mutableFloatStateOf(-20.0f) }
    var maxHeightMeters by remember { mutableFloatStateOf(220.0f) }

    var stats by remember { mutableStateOf(NativeBridge.MapStats()) }
    var propsList by remember { mutableStateOf<List<MapPropUiItem>>(emptyList()) }
    var selectedPropId by remember { mutableIntStateOf(0) }
    var selectedPropIds by remember { mutableStateOf<List<Int>>(emptyList()) }
    var activePlacementAsset by remember { mutableStateOf("house") }
    var customAssets by remember { mutableStateOf<List<CustomModelEntry>>(emptyList()) }
    var prefabsList by remember { mutableStateOf<List<MapPrefabUiItem>>(emptyList()) }
    var rulerReadout by remember { mutableStateOf(RulerReadout()) }

    // Phase 2 Multi-Select, Snap/Align & Compound Builder State
    var multiSelectMode by remember { mutableStateOf(false) }
    var marqueeBoxMode by remember { mutableStateOf(false) }
    var randomRotScaleOnPlace by remember { mutableStateOf(false) }
    var autoAlignSlope by remember { mutableStateOf(false) }

    // Phase 3 Stamp, Brush Shape & Custom Layer Texture State
    var brushShapeMode by remember { mutableStateOf(BrushShapeMode.SOFT_CIRCLE) }
    var stampPreset by remember { mutableStateOf(StampPreset.HILL) }
    var stampSizeMeters by remember { mutableFloatStateOf(95.0f) }
    var stampHeightMeters by remember { mutableFloatStateOf(48.0f) }
    var stampRotationDeg by remember { mutableFloatStateOf(0.0f) }
    var pendingImportSmooth by remember { mutableStateOf(true) }
    var pendingCustomTexLayer by remember { mutableIntStateOf(0) }
    var customLayerFlags by remember { mutableStateOf(List(4) { false }) }

    // Phase 4 Road Spline & Ocean Water Plane State
    var roadWidthMeters by remember { mutableFloatStateOf(10.0f) }
    var roadAutoFlatten by remember { mutableStateOf(true) }
    var waterEnabled by remember { mutableStateOf(true) }
    var waterLevelMeters by remember { mutableFloatStateOf(2.0f) }
    var showWaterBar by remember { mutableStateOf(false) }

    // Phase 5 Foliage Scatter Brush, Asset Thumbnails, Favorites & Battle Royale Marker Pins
    val mapPrefs = remember(context) {
        context.getSharedPreferences("qivforge_map_prefs", Context.MODE_PRIVATE)
    }
    var favoriteAssetIds by remember {
        mutableStateOf(
            mapPrefs.getStringSet("favorite_assets", setOf("house", "tree"))?.toSet()
                ?: setOf("house", "tree")
        )
    }
    var assetFilterTab by remember { mutableStateOf(AssetLibraryFilter.ALL) }
    var scatterBiome by remember { mutableStateOf(ScatterBiomeMode.GRASS_AND_TREES) }
    var scatterDensity by remember { mutableFloatStateOf(0.55f) }
    var scatterRandomScale by remember { mutableStateOf(true) }
    var scatterRandomRot by remember { mutableStateOf(true) }
    var activeMarkerType by remember { mutableStateOf(BrMarkerType.PLAYER_SPAWN) }

    fun toggleFavoriteAsset(assetId: String) {
        val updated = if (favoriteAssetIds.contains(assetId)) {
            favoriteAssetIds - assetId
        } else {
            favoriteAssetIds + assetId
        }
        favoriteAssetIds = updated
        mapPrefs.edit().putStringSet("favorite_assets", updated).apply()
    }

    // Modals
    var showHeightmapModal by remember { mutableStateOf(false) }
    var showJsonModal by remember { mutableStateOf(false) }
    var showExportModal by remember { mutableStateOf(false) }
    var showRecoveryDialog by remember { mutableStateOf(false) }
    var showSavePrefabDialog by remember { mutableStateOf(false) }

    // Pending parameters for SAF callbacks
    var pendingImportWorldSize by remember { mutableFloatStateOf(2450.0f) }
    var pendingImportMinH by remember { mutableFloatStateOf(-20.0f) }
    var pendingImportMaxH by remember { mutableFloatStateOf(220.0f) }
    var pendingExportFormat by remember { mutableStateOf("glb") }
    var pendingExportLodStep by remember { mutableIntStateOf(8) }
    var pendingExportColors by remember { mutableStateOf(true) }

    fun syncStateFromNative() {
        canUndo = NativeBridge.mapCanUndo()
        canRedo = NativeBridge.mapCanRedo()
        val prevSel = selectedPropId
        selectedPropId = NativeBridge.mapGetSelectedPropId()
        selectedPropIds = NativeBridge.mapGetSelectedPropIds()
        propsList = MapLayoutSerializer.parsePropsJson(NativeBridge.mapGetPropsJson())
        prefabsList = MapLayoutSerializer.parsePrefabsJson(NativeBridge.mapGetPrefabsJson())
        if ((selectedPropId != 0 && selectedPropId != prevSel || selectedPropIds.size > 1) && !isPreviewPlaying) {
            rightDockOpen = true
        }
        if (toolMode == MapToolMode.RULER) {
            rulerReadout = parseRulerState(NativeBridge.mapGetRulerState())
        }
    }

    fun pushNativeSettings() {
        NativeBridge.mapSetToolMode(if (isPreviewPlaying) MapToolMode.CAMERA.nativeId else toolMode.nativeId)
        val nativeSculpt = if (toolMode == MapToolMode.PAINT) 7 else sculptBrush.nativeId
        NativeBridge.mapSetBrush(
            nativeSculpt, brushSizeMeters, brushStrength, brushFalloff,
            selectedSplatLayer, brushShapeMode.nativeId
        )
        NativeBridge.mapSetStampSettings(
            stampPreset.nativeId, stampSizeMeters, stampHeightMeters, stampRotationDeg
        )
        NativeBridge.mapSetRoadSettings(roadWidthMeters, roadAutoFlatten)
        NativeBridge.mapSetWaterSettings(waterEnabled, waterLevelMeters)
        val scatterList = if (activePlacementAsset.startsWith("custom_") && toolMode == MapToolMode.SCATTER) {
            (scatterBiome.assetIds + activePlacementAsset).toTypedArray()
        } else {
            scatterBiome.assetIds.toTypedArray()
        }
        NativeBridge.mapSetScatterSettings(
            assetIds = scatterList,
            density = scatterDensity,
            randomScale = scatterRandomScale,
            randomRot = scatterRandomRot,
            minScale = 0.78f,
            maxScale = 1.48f
        )
        NativeBridge.mapSetActiveMarkerAsset(activeMarkerType.assetId)
        NativeBridge.mapSetWalkMode(isPreviewPlaying, walkThirdPerson)
        NativeBridge.mapSetPlacementOptions(randomRotScaleOnPlace, autoAlignSlope, multiSelectMode)
        NativeBridge.mapSetPerfSettings(
            lowPoly = lowPolyPreview,
            lowRam = lowRamSafeMode,
            cameraLock = cameraLockDuringPaint,
            targetFps = if (lowRamSafeMode) 30 else 60,
            drawDistMeters = drawDistanceMeters
        )
        NativeBridge.mapSetVisualSettings(
            wireframe = visualSettings.wireframe,
            collisionHeatmap = visualSettings.collisionHeatmap,
            gridSnap = visualSettings.gridSnap,
            gridSnapMeters = visualSettings.gridSnapMeters,
            maxSlopeDeg = visualSettings.maxWalkableSlopeDeg,
            sunElevDeg = visualSettings.sunElevDeg,
            sunAzimDeg = visualSettings.sunAzimDeg,
            fogDensity = visualSettings.fogDensity
        )
    }

    fun switchOrCreateSceneTab(targetId: String?, createNew: Boolean) {
        if (isBusy) return
        if (!createNew && targetId == activeSceneTabId) return
        scope.launch {
            isBusy = true
            busyMessage = if (createNew) "Creating scene tab..." else "Switching scene tab..."
            try {
                // Save current scene snapshot in memory
                val snapRes = withContext(Dispatchers.IO) {
                    MapLayoutSerializer.buildSceneJson(
                        lowPolyPreview = lowPolyPreview,
                        lowRamSafeMode = lowRamSafeMode,
                        cameraLock = cameraLockDuringPaint,
                        customModels = customAssets,
                        gridRes = if (lowRamSafeMode) 97 else 129,
                        splatRes = if (lowRamSafeMode) 96 else 128,
                        waterEnabled = waterEnabled,
                        waterLevelMeters = waterLevelMeters
                    )
                }
                val savedJson = snapRes.getOrNull()
                val updatedTabs = sceneTabs.map { tab ->
                    if (tab.id == activeSceneTabId) {
                        tab.copy(
                            snapshotJson = savedJson ?: tab.snapshotJson,
                            worldSizeMeters = worldSizeMeters,
                            minHeight = minHeightMeters,
                            maxHeight = maxHeightMeters
                        )
                    } else tab
                }

                if (createNew) {
                    val newId = "scene_$nextSceneCounter"
                    val newTitle = "Scene_$nextSceneCounter"
                    nextSceneCounter++
                    val newTab = SceneTabWorkspace(id = newId, title = newTitle, worldSizeMeters = 2450f)
                    sceneTabs = updatedTabs + newTab
                    activeSceneTabId = newId
                    withContext(Dispatchers.Default) {
                        NativeBridge.mapClearProps()
                        NativeBridge.mapResetSample(2450.0f)
                    }
                    worldSizeMeters = 2450.0f
                    minHeightMeters = -20.0f
                    maxHeightMeters = 220.0f
                } else if (targetId != null) {
                    sceneTabs = updatedTabs
                    val targetTab = updatedTabs.firstOrNull { it.id == targetId }
                    if (targetTab != null) {
                        activeSceneTabId = targetTab.id
                        if (targetTab.snapshotJson != null) {
                            val loaded = withContext(Dispatchers.IO) {
                                MapLayoutSerializer.applySceneJson(
                                    context, workspaceDir, targetTab.snapshotJson, lowRamSafeMode
                                )
                            }
                            loaded.onSuccess { st ->
                                worldSizeMeters = st.worldSizeMeters
                                minHeightMeters = st.minHeight
                                maxHeightMeters = st.maxHeight
                                waterEnabled = st.waterEnabled
                                waterLevelMeters = st.waterLevelMeters
                            }
                        } else {
                            withContext(Dispatchers.Default) {
                                NativeBridge.mapClearProps()
                                NativeBridge.mapResetSample(targetTab.worldSizeMeters)
                            }
                            worldSizeMeters = targetTab.worldSizeMeters
                        }
                    }
                }
                isDirty = false
                syncStateFromNative()
            } catch (t: Throwable) {
                Toast.makeText(context, "Tab switch error: ${t.message}", Toast.LENGTH_SHORT).show()
            }
            isBusy = false
        }
    }

    // Initialize Map Editor Native Runtime on first enter
    LaunchedEffect(Unit) {
        NativeBridge.mapInitDefault()
        pushNativeSettings()
        syncStateFromNative()
        if (MapLayoutSerializer.hasAutoSave(workspaceDir)) {
            showRecoveryDialog = true
        }
    }

    LaunchedEffect(
        toolMode, sculptBrush, brushSizeMeters, brushStrength, brushFalloff, brushShapeMode,
        selectedSplatLayer, stampPreset, stampSizeMeters, stampHeightMeters, stampRotationDeg,
        roadWidthMeters, roadAutoFlatten, waterEnabled, waterLevelMeters,
        scatterBiome, scatterDensity, scatterRandomScale, scatterRandomRot, activeMarkerType,
        lowPolyPreview, lowRamSafeMode, drawDistanceMeters, cameraLockDuringPaint,
        visualSettings, isPreviewPlaying, walkThirdPerson, randomRotScaleOnPlace, autoAlignSlope, multiSelectMode
    ) {
        pushNativeSettings()
    }

    // Stats & Periodic Auto-Save Loop (every ~60s on dirty)
    LaunchedEffect(Unit) {
        var ticks = 0
        while (isActive) {
            stats = NativeBridge.mapGetStats()
            if (toolMode == MapToolMode.RULER || rulerReadout.hasA) {
                rulerReadout = parseRulerState(NativeBridge.mapGetRulerState())
            }
            if (isPreviewPlaying) {
                walkPlayerPos = NativeBridge.mapGetWalkPlayerPos()
            } else if (rightDockOpen && selectedPropId != 0 && propsList.any { it.id == selectedPropId && it.animPlaying }) {
                propsList = MapLayoutSerializer.parsePropsJson(NativeBridge.mapGetPropsJson())
            }
            delay(250)
            ticks++
            if (ticks % 240 == 0 && isDirty && !isBusy) {
                val ok = withContext(Dispatchers.IO) {
                    MapLayoutSerializer.saveAutoSave(
                        workspaceDir = workspaceDir,
                        lowPolyPreview = lowPolyPreview,
                        lowRamSafeMode = lowRamSafeMode,
                        cameraLock = cameraLockDuringPaint,
                        customModels = customAssets,
                        waterEnabled = waterEnabled,
                        waterLevelMeters = waterLevelMeters
                    )
                }
                if (ok) {
                    autoSaveLabel = "Auto-saved"
                }
            }
        }
    }

    // Crash-proof Auto-Save on App Background / Pause
    DisposableEffect(lifecycleOwner) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_PAUSE && isDirty) {
                scope.launch(Dispatchers.IO) {
                    MapLayoutSerializer.saveAutoSave(
                        workspaceDir = workspaceDir,
                        lowPolyPreview = lowPolyPreview,
                        lowRamSafeMode = lowRamSafeMode,
                        cameraLock = cameraLockDuringPaint,
                        customModels = customAssets,
                        waterEnabled = waterEnabled,
                        waterLevelMeters = waterLevelMeters
                    )
                }
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
    }

    // -------------------------------------------------------------------------
    // Android SAF Launchers
    // -------------------------------------------------------------------------
    val pickHeightmapLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            isBusy = true
            busyMessage = "Decoding heightmap PNG..."
            val maxDim = if (lowRamSafeMode) 513 else 1025
            val res = withContext(Dispatchers.IO) {
                HeightmapDecoder.decodeFromUri(context, uri, maxDim)
            }
            res.onSuccess { decoded ->
                val ok = withContext(Dispatchers.Default) {
                    NativeBridge.mapImportHeightmap(
                        decoded.normalizedHeights,
                        decoded.width,
                        decoded.height,
                        pendingImportWorldSize,
                        pendingImportMinH,
                        pendingImportMaxH,
                        pendingImportSmooth
                    )
                }
                if (ok) {
                    worldSizeMeters = pendingImportWorldSize
                    minHeightMeters = pendingImportMinH
                    maxHeightMeters = pendingImportMaxH
                    isDirty = true
                    syncStateFromNative()
                    val bitLabel = if (decoded.was16BitPng) "16-bit" else "8-bit"
                    Toast.makeText(
                        context,
                        "Loaded $bitLabel PNG (${decoded.sourceWidth}×${decoded.sourceHeight}) → ${pendingImportWorldSize.toInt()}m map",
                        Toast.LENGTH_LONG
                    ).show()
                } else {
                    Toast.makeText(context, "Failed to apply heightmap to terrain", Toast.LENGTH_LONG).show()
                }
            }.onFailure { err ->
                Toast.makeText(context, "Heightmap error: ${err.message}", Toast.LENGTH_LONG).show()
            }
            isBusy = false
        }
    }

    val pickLayerTextureLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            isBusy = true
            busyMessage = "Loading custom seamless texture..."
            try {
                val bytes = withContext(Dispatchers.IO) {
                    context.contentResolver.openInputStream(uri)?.use { it.readBytes() }
                        ?: throw IllegalStateException("Cannot read image file")
                }
                if (bytes.size > 24 * 1024 * 1024) {
                    throw IllegalStateException("Texture > 24 MB blocked for low-RAM safety")
                }
                val maxTexDim = if (lowRamSafeMode) 256 else 512
                val decoded = withContext(Dispatchers.Default) {
                    HeightmapDecoder.decodeEmbeddedTextureToRgba(bytes, maxTexDim)
                } ?: throw IllegalStateException("Unsupported PNG/JPG image")

                val layerIdx = pendingCustomTexLayer.coerceIn(0, 3)
                val ok = NativeBridge.mapSetLayerCustomTextureRgba(
                    layerIdx, decoded.width, decoded.height, decoded.rgba
                )
                if (ok) {
                    customLayerFlags = customLayerFlags.mapIndexed { i, v -> if (i == layerIdx) true else v }
                    selectedSplatLayer = layerIdx
                    val slotNames = listOf("Grass", "Sand", "Rock", "Road")
                    Toast.makeText(
                        context,
                        "Custom texture applied to ${slotNames[layerIdx]} (${decoded.width}×${decoded.height})",
                        Toast.LENGTH_SHORT
                    ).show()
                }
            } catch (oom: OutOfMemoryError) {
                System.gc()
                Toast.makeText(context, "Image too large for device RAM", Toast.LENGTH_LONG).show()
            } catch (t: Throwable) {
                Toast.makeText(context, "Texture error: ${t.message}", Toast.LENGTH_LONG).show()
            }
            isBusy = false
        }
    }

    val pickGltfLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            isBusy = true
            busyMessage = "Importing .glb / .gltf asset..."
            try {
                val fileName = queryDisplayName(context, uri) ?: "prop_${System.currentTimeMillis()}.glb"
                val bytes = withContext(Dispatchers.IO) {
                    context.contentResolver.openInputStream(uri)?.use { stream ->
                        val out = stream.readBytes()
                        if (out.size > 48 * 1024 * 1024) {
                            throw IllegalStateException("File > 48 MB blocked to protect mobile RAM")
                        }
                        out
                    } ?: throw IllegalStateException("Could not read model file")
                }

                val isGlb = fileName.endsWith(".glb", ignoreCase = true) ||
                    (bytes.size >= 4 && bytes[0] == 'g'.code.toByte() && bytes[1] == 'l'.code.toByte())
                val assetId = "custom_${System.currentTimeMillis()}"
                val cleanName = fileName.substringBeforeLast('.').take(24).ifBlank { "CustomProp" }

                val regResult = withContext(Dispatchers.Default) {
                    NativeBridge.mapRegisterGltfModel(assetId, cleanName, bytes, isGlb)
                }

                if (regResult == "OK") {
                    AssetThumbnailGenerator.invalidate(assetId)
                    withContext(Dispatchers.IO) {
                        val cachedName = "$assetId.${if (isGlb) "glb" else "gltf"}"
                        File(File(workspaceDir, "assets"), cachedName).writeBytes(bytes)
                        MapLayoutSerializer.uploadDecodedModelTextures(assetId, lowRamSafeMode)
                        val newEntry = CustomModelEntry(assetId, cleanName, isGlb, cachedName)
                        customAssets = customAssets + newEntry
                    }
                    activePlacementAsset = assetId
                    NativeBridge.mapSetActivePlacementAsset(assetId)
                    toolMode = MapToolMode.PLACE
                    val animCnt = NativeBridge.mapGetModelAnimCount(assetId)
                    val animMsg = if (animCnt > 0) " ($animCnt anims)" else ""
                    Toast.makeText(context, "Imported '$cleanName'$animMsg — Tap map to place!", Toast.LENGTH_LONG).show()
                } else {
                    Toast.makeText(context, "Import failed: $regResult", Toast.LENGTH_LONG).show()
                }
            } catch (oom: OutOfMemoryError) {
                System.gc()
                Toast.makeText(context, "Model too large for device RAM", Toast.LENGTH_LONG).show()
            } catch (t: Throwable) {
                Toast.makeText(context, "Model error: ${t.message}", Toast.LENGTH_LONG).show()
            }
            isBusy = false
        }
    }

    val saveJsonLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.CreateDocument("application/json")
    ) { uri: Uri? ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            isBusy = true
            busyMessage = "Saving layout JSON..."
            val res = withContext(Dispatchers.IO) {
                MapLayoutSerializer.buildSceneJson(
                    lowPolyPreview = lowPolyPreview,
                    lowRamSafeMode = lowRamSafeMode,
                    cameraLock = cameraLockDuringPaint,
                    customModels = customAssets,
                    gridRes = if (lowRamSafeMode) 129 else 257,
                    splatRes = if (lowRamSafeMode) 128 else 256,
                    waterEnabled = waterEnabled,
                    waterLevelMeters = waterLevelMeters
                ).mapCatching { json ->
                    context.contentResolver.openOutputStream(uri)?.use { out ->
                        out.write(json.toByteArray(Charsets.UTF_8))
                    } ?: throw IllegalStateException("Unable to open output stream")
                    json.length
                }
            }
            res.onSuccess { bytesLen ->
                isDirty = false
                autoSaveLabel = "Saved JSON"
                Toast.makeText(context, "Saved map layout JSON (${bytesLen / 1024} KB)", Toast.LENGTH_SHORT).show()
            }.onFailure { err ->
                Toast.makeText(context, "Save failed: ${err.message}", Toast.LENGTH_LONG).show()
            }
            isBusy = false
        }
    }

    val loadJsonLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            isBusy = true
            busyMessage = "Loading map layout JSON..."
            val res = withContext(Dispatchers.IO) {
                try {
                    val text = context.contentResolver.openInputStream(uri)?.bufferedReader()?.use { it.readText() }
                        ?: throw IllegalStateException("Unable to read JSON file")
                    MapLayoutSerializer.applySceneJson(context, workspaceDir, text, lowRamSafeMode)
                } catch (t: Throwable) {
                    Result.failure(t)
                }
            }
            res.onSuccess { loaded ->
                worldSizeMeters = loaded.worldSizeMeters
                minHeightMeters = loaded.minHeight
                maxHeightMeters = loaded.maxHeight
                lowPolyPreview = loaded.lowPolyPreview
                lowRamSafeMode = loaded.lowRamSafeMode
                waterEnabled = loaded.waterEnabled
                waterLevelMeters = loaded.waterLevelMeters
                if (loaded.customModels.isNotEmpty()) {
                    customAssets = (customAssets + loaded.customModels).distinctBy { it.assetId }
                }
                isDirty = false
                syncStateFromNative()
                Toast.makeText(context, "Map layout loaded!", Toast.LENGTH_SHORT).show()
            }.onFailure { err ->
                Toast.makeText(context, "Load failed: ${err.message}", Toast.LENGTH_LONG).show()
            }
            isBusy = false
        }
    }

    val exportMeshLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.CreateDocument("application/octet-stream")
    ) { uri: Uri? ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            isBusy = true
            busyMessage = "Streaming complete scene .${pendingExportFormat.uppercase()}..."
            val res = withContext(Dispatchers.IO) {
                try {
                    val tmpFile = File(context.cacheDir, "qiv_export_mesh.${pendingExportFormat}")
                    if (tmpFile.exists()) tmpFile.delete()
                    val ok = if (pendingExportFormat == "glb") {
                        NativeBridge.mapExportGlb(tmpFile.absolutePath, pendingExportLodStep, pendingExportColors)
                    } else {
                        NativeBridge.mapExportObj(tmpFile.absolutePath, pendingExportLodStep, pendingExportColors)
                    }
                    if (!ok || !tmpFile.exists()) {
                        throw IllegalStateException("Native mesh export failed")
                    }
                    context.contentResolver.openOutputStream(uri)?.use { out ->
                        tmpFile.inputStream().use { input -> input.copyTo(out, 65536) }
                    } ?: throw IllegalStateException("Cannot write to selected destination")
                    val sizeKb = tmpFile.length() / 1024L
                    tmpFile.delete()
                    Result.success(sizeKb)
                } catch (oom: OutOfMemoryError) {
                    System.gc()
                    Result.failure(RuntimeException("Export hit memory limit — try Low-Poly export", oom))
                } catch (t: Throwable) {
                    Result.failure(t)
                }
            }
            res.onSuccess { sizeKb ->
                Toast.makeText(context, "Exported .${pendingExportFormat.uppercase()} (${sizeKb} KB)", Toast.LENGTH_LONG).show()
            }.onFailure { err ->
                Toast.makeText(context, "Export error: ${err.message}", Toast.LENGTH_LONG).show()
            }
            isBusy = false
        }
    }

    val selectedProp = remember(propsList, selectedPropId) {
        propsList.firstOrNull { it.id == selectedPropId }
    }

    Scaffold(
        topBar = {
            if (!isPreviewPlaying) {
                MapTopBar(
                    sceneTabs = sceneTabs,
                    activeSceneTabId = activeSceneTabId,
                    isDirty = isDirty,
                    toolMode = toolMode,
                    isPreviewPlaying = isPreviewPlaying,
                    canUndo = canUndo,
                    canRedo = canRedo,
                    visualSettings = visualSettings,
                    lowPolyPreview = lowPolyPreview,
                    lowRamSafeMode = lowRamSafeMode,
                    leftDockOpen = leftDockOpen,
                    rightDockOpen = rightDockOpen,
                    onToggleLeftDock = { leftDockOpen = !leftDockOpen },
                    onToggleRightDock = { rightDockOpen = !rightDockOpen },
                    onSelectSceneTab = { id -> switchOrCreateSceneTab(id, createNew = false) },
                    onAddSceneTab = { switchOrCreateSceneTab(null, createNew = true) },
                    onCloseSceneTab = { id ->
                        if (sceneTabs.size > 1) {
                            val remaining = sceneTabs.filter { it.id != id }
                            if (activeSceneTabId == id && remaining.isNotEmpty()) {
                                switchOrCreateSceneTab(remaining.first().id, createNew = false)
                            }
                            sceneTabs = remaining
                        }
                    },
                    onTogglePreview = { isPreviewPlaying = !isPreviewPlaying },
                    onSelectToolMode = { mode ->
                        toolMode = mode
                        if (mode != MapToolMode.SELECT) marqueeBoxMode = false
                    },
                    onUndo = {
                        if (NativeBridge.mapUndo()) {
                            isDirty = true
                            syncStateFromNative()
                        }
                    },
                    onRedo = {
                        if (NativeBridge.mapRedo()) {
                            isDirty = true
                            syncStateFromNative()
                        }
                    },
                    onToggleGridSnap = {
                        visualSettings = visualSettings.copy(gridSnap = !visualSettings.gridSnap)
                    },
                    onToggleCollisionHeatmap = {
                        visualSettings = visualSettings.copy(collisionHeatmap = !visualSettings.collisionHeatmap)
                    },
                    onToggleRuler = {
                        if (toolMode == MapToolMode.RULER) {
                            toolMode = MapToolMode.CAMERA
                        } else {
                            NativeBridge.mapClearRuler()
                            rulerReadout = RulerReadout()
                            toolMode = MapToolMode.RULER
                        }
                    },
                    onToggleWireframe = {
                        visualSettings = visualSettings.copy(wireframe = !visualSettings.wireframe)
                    },
                    onToggleLowPoly = { lowPolyPreview = !lowPolyPreview },
                    onToggleLowRam = {
                        lowRamSafeMode = !lowRamSafeMode
                        Toast.makeText(
                            context,
                            if (lowRamSafeMode) "Safe RAM Mode ON (30fps)" else "Standard Quality Mode",
                            Toast.LENGTH_SHORT
                        ).show()
                    },
                    onOpenHeightmapModal = { showHeightmapModal = true },
                    onOpenJsonModal = { showJsonModal = true },
                    onOpenExportModal = { showExportModal = true },
                    onFocusIslandOverview = { NativeBridge.mapFocusIslandOverview() },
                    onOpenHub = onOpenHub,
                    onOpenSettings = onOpenSettings
                )
            }
        },
        containerColor = GodotHudColors.CharcoalBg
    ) { padding ->
        Box(
            modifier = Modifier
                .fillMaxSize()
                .padding(padding)
        ) {
            // 1. Live OpenGL ES 3.0 3D Map Viewport (Full Area Behind Translucent Glass HUD)
            MapGlViewport(
                lowRamSafeMode = lowRamSafeMode,
                doubleTapFocusEnabled = isPreviewPlaying || (
                    toolMode != MapToolMode.PLACE &&
                        toolMode != MapToolMode.STAMP &&
                        toolMode != MapToolMode.ROAD_SPLINE &&
                        toolMode != MapToolMode.SCATTER &&
                        toolMode != MapToolMode.MARKER_PIN &&
                        toolMode != MapToolMode.RULER &&
                        !marqueeBoxMode
                    ),
                marqueeBoxMode = !isPreviewPlaying && marqueeBoxMode,
                onInteractionFinished = {
                    isDirty = true
                    syncStateFromNative()
                },
                modifier = Modifier
                    .fillMaxSize()
                    .onSizeChanged { viewportSizePx = it }
            )

            // Floating 3D Projected Distance Badge ("180.5 m") above Ruler Line Midpoint
            if (!isPreviewPlaying && rulerReadout.hasA && rulerReadout.hasB && rulerReadout.midVisible) {
                val px = (rulerReadout.midNormX * viewportSizePx.width).roundToInt()
                    .coerceIn(72, (viewportSizePx.width - 90).coerceAtLeast(72))
                val py = (rulerReadout.midNormY * viewportSizePx.height).roundToInt()
                    .coerceIn(48, (viewportSizePx.height - 64).coerceAtLeast(48))
                Surface(
                    color = Color(0xE612151C),
                    shape = RoundedCornerShape(8.dp),
                    modifier = Modifier
                        .offset { IntOffset(px - 44, py - 20) }
                        .border(1.2.dp, GodotHudColors.CyanGlow, RoundedCornerShape(8.dp))
                ) {
                    Text(
                        text = "${"%.1f".format(rulerReadout.distance3dMeters())} m",
                        color = GodotHudColors.CyanGlow,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp)
                    )
                }
            }

            // 2. HUD Overlay Grid (Left Dock + Center Viewport Controls + Right Dock + Bottom Tool Bar)
            Column(modifier = Modifier.fillMaxSize()) {
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .padding(8.dp)
                ) {
                    // Center-Top Viewport Stats & Quick Camera Focus Pills
                    Column(
                        modifier = Modifier
                            .align(Alignment.TopCenter),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(5.dp)
                    ) {
                        Row(
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            StatsBadge(
                                stats = EngineStats(
                                    fps = stats.fps,
                                    frameMs = stats.frameMs,
                                    drawCalls = stats.drawCalls,
                                    triangles = stats.triangles
                                )
                            )
                            Surface(
                                color = GodotHudColors.CharcoalBg.copy(alpha = 0.78f),
                                shape = RoundedCornerShape(6.dp),
                                modifier = Modifier.border(
                                    1.dp,
                                    GodotHudColors.BorderGlow.copy(alpha = 0.7f),
                                    RoundedCornerShape(6.dp)
                                )
                            ) {
                                Text(
                                    text = "${worldSizeMeters.toInt()}m · ${stats.propCount} Props · $autoSaveLabel",
                                    color = GodotHudColors.TextMuted,
                                    fontSize = 10.sp,
                                    modifier = Modifier.padding(horizontal = 7.dp, vertical = 4.dp)
                                )
                            }
                        }

                        // Quick Focus & Selection Controls Pill
                        Row(
                            modifier = Modifier.horizontalScroll(rememberScrollState()),
                            horizontalArrangement = Arrangement.spacedBy(5.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            ViewportQuickPill(
                                label = "Island View",
                                icon = Icons.Default.Terrain,
                                accent = GodotHudColors.CyanGlow,
                                onClick = { NativeBridge.mapFocusIslandOverview() }
                            )
                            if (selectedProp != null) {
                                ViewportQuickPill(
                                    label = "Focus ${selectedProp.name.take(8)}",
                                    icon = Icons.Default.CenterFocusStrong,
                                    accent = GodotHudColors.BlueAccent,
                                    onClick = { NativeBridge.mapFocusSelected() }
                                )
                            }
                            if (!isPreviewPlaying) {
                                ViewportQuickPill(
                                    label = if (marqueeBoxMode) "Box Select ON" else "Box Select",
                                    icon = Icons.Default.SelectAll,
                                    accent = if (marqueeBoxMode) GodotHudColors.CyanGlow else GodotHudColors.TextMuted,
                                    onClick = {
                                        marqueeBoxMode = !marqueeBoxMode
                                        if (marqueeBoxMode) {
                                            multiSelectMode = true
                                            if (toolMode == MapToolMode.SCULPT || toolMode == MapToolMode.PAINT) {
                                                toolMode = MapToolMode.SELECT
                                            }
                                        }
                                    }
                                )
                                ViewportQuickPill(
                                    label = if (selectedPropIds.size > 1) "Multi (${selectedPropIds.size})" else if (multiSelectMode) "Multi ON" else "Multi",
                                    icon = Icons.Default.Layers,
                                    accent = if (multiSelectMode) GodotHudColors.CyanGlow else GodotHudColors.TextMuted,
                                    onClick = { multiSelectMode = !multiSelectMode }
                                )
                                if (selectedPropIds.size > 1) {
                                    ViewportQuickPill(
                                        label = "Copy Group",
                                        icon = Icons.Default.ContentCopy,
                                        accent = GodotHudColors.SuccessGreen,
                                        onClick = {
                                            if (NativeBridge.mapDuplicateSelectedGroup(8f, 8f) > 0) {
                                                isDirty = true
                                                syncStateFromNative()
                                            }
                                        }
                                    )
                                }
                            }
                            if (toolMode == MapToolMode.SCULPT || toolMode == MapToolMode.PAINT) {
                                ViewportQuickPill(
                                    label = if (cameraLockDuringPaint) "1F Brush" else "1F Orbit",
                                    icon = if (cameraLockDuringPaint) Icons.Default.Brush else Icons.Default.Visibility,
                                    accent = if (cameraLockDuringPaint) GodotHudColors.WarningAmber else GodotHudColors.TextMuted,
                                    onClick = { cameraLockDuringPaint = !cameraLockDuringPaint }
                                )
                            }
                            if (isPreviewPlaying) {
                                Button(
                                    onClick = { isPreviewPlaying = false },
                                    colors = ButtonDefaults.buttonColors(containerColor = GodotHudColors.DangerRed),
                                    contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
                                    modifier = Modifier.height(26.dp)
                                ) {
                                    Icon(Icons.Default.Stop, null, tint = Color.Black, modifier = Modifier.size(14.dp))
                                    Spacer(Modifier.width(4.dp))
                                    Text("Exit Play", color = Color.Black, fontSize = 10.sp, fontWeight = FontWeight.Bold)
                                }
                            } else {
                                ViewportQuickPill(
                                    label = if (showBottomDock) "Hide Bar" else "Tools",
                                    icon = if (showBottomDock) Icons.Default.KeyboardArrowDown else Icons.Default.KeyboardArrowUp,
                                    accent = GodotHudColors.TextMuted,
                                    onClick = { showBottomDock = !showBottomDock }
                                )
                            }
                        }

                        // Active Ruler HUD Readout (stays visible while B exists or Ruler active)
                        if (!isPreviewPlaying && (toolMode == MapToolMode.RULER || rulerReadout.hasB)) {
                            Surface(
                                color = GodotHudColors.CharcoalBg.copy(alpha = 0.88f),
                                shape = RoundedCornerShape(8.dp),
                                modifier = Modifier.border(
                                    1.dp,
                                    GodotHudColors.WarningAmber.copy(alpha = 0.75f),
                                    RoundedCornerShape(8.dp)
                                )
                            ) {
                                Row(
                                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                                ) {
                                    Icon(Icons.Default.Straighten, null, tint = GodotHudColors.WarningAmber, modifier = Modifier.size(15.dp))
                                    val msg = when {
                                        !rulerReadout.hasA -> "Ruler: Tap Point A on terrain"
                                        !rulerReadout.hasB -> "Point A (${rulerReadout.ax.toInt()}, ${rulerReadout.az.toInt()}) — Tap Point B"
                                        else -> "Distance: ${"%.1f".format(rulerReadout.distance3dMeters())} m (Horiz ${"%.1f".format(rulerReadout.distanceHorizMeters())} m)"
                                    }
                                    Text(msg, color = GodotHudColors.TextPrimary, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
                                    if (rulerReadout.hasA) {
                                        Text(
                                            text = "Reset",
                                            color = GodotHudColors.CyanGlow,
                                            fontSize = 10.sp,
                                            fontWeight = FontWeight.Bold,
                                            modifier = Modifier.clickable {
                                                NativeBridge.mapClearRuler()
                                                rulerReadout = RulerReadout()
                                            }
                                        )
                                    }
                                }
                            }
                        }

                        // Collision Slope Heatmap Legend Strip
                        if (visualSettings.collisionHeatmap) {
                            Surface(
                                color = GodotHudColors.CharcoalBg.copy(alpha = 0.84f),
                                shape = RoundedCornerShape(6.dp),
                                modifier = Modifier.border(1.dp, GodotHudColors.BorderGlow, RoundedCornerShape(6.dp))
                            ) {
                                Row(
                                    modifier = Modifier.padding(horizontal = 8.dp, vertical = 3.dp),
                                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Box(Modifier.size(8.dp).clip(CircleShape).background(GodotHudColors.SuccessGreen))
                                    Text("Walkable <= ${visualSettings.maxWalkableSlopeDeg.toInt()}°", color = GodotHudColors.SuccessGreen, fontSize = 9.sp)
                                    Box(Modifier.size(8.dp).clip(CircleShape).background(GodotHudColors.DangerRed))
                                    Text("Steep / Unclimbable", color = GodotHudColors.DangerRed, fontSize = 9.sp)
                                }
                            }
                        }
                    }

                    // Test Play Walk Mode On-Screen Joystick & Controls
                    if (isPreviewPlaying) {
                        VirtualWalkJoystick(
                            sprintEnabled = walkSprint,
                            onMoveInput = { sx, fy ->
                                val spd = if (walkSprint) 34.0f else 14.0f
                                NativeBridge.mapWalkMove(sx, fy, spd, 0.025f)
                            },
                            modifier = Modifier
                                .align(Alignment.BottomStart)
                                .padding(start = 10.dp, bottom = 10.dp)
                        )
                        Surface(
                            color = GodotHudColors.CharcoalBg.copy(alpha = 0.84f),
                            shape = RoundedCornerShape(10.dp),
                            modifier = Modifier
                                .align(Alignment.BottomEnd)
                                .padding(end = 10.dp, bottom = 12.dp)
                                .border(1.dp, GodotHudColors.BorderGlow, RoundedCornerShape(10.dp))
                        ) {
                            Column(
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp),
                                verticalArrangement = Arrangement.spacedBy(5.dp),
                                horizontalAlignment = Alignment.End
                            ) {
                                Text(
                                    text = "Pos (${walkPlayerPos[0].toInt()}m, Alt ${"%.1f".format(walkPlayerPos[1])}m, ${walkPlayerPos[2].toInt()}m)",
                                    color = GodotHudColors.CyanGlow,
                                    fontSize = 10.sp,
                                    fontWeight = FontWeight.Medium
                                )
                                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                                    FilterChip(
                                        selected = walkThirdPerson,
                                        onClick = { walkThirdPerson = !walkThirdPerson },
                                        label = { Text(if (walkThirdPerson) "3rd Person" else "1st Person", fontSize = 10.sp) },
                                        modifier = Modifier.height(26.dp)
                                    )
                                    FilterChip(
                                        selected = walkSprint,
                                        onClick = { walkSprint = !walkSprint },
                                        label = { Text(if (walkSprint) "Sprint" else "Walk", fontSize = 10.sp) },
                                        modifier = Modifier.height(26.dp)
                                    )
                                }
                                Text(
                                    text = "Drag screen to look · Joystick to walk terrain",
                                    color = GodotHudColors.TextMuted,
                                    fontSize = 9.sp
                                )
                            }
                        }
                    }

                    // LEFT COLLAPSIBLE GLASS DOCK (Scene Tree)
                    if (!isPreviewPlaying) {
                        if (leftDockOpen) {
                            SceneTreeGlassDock(
                                propsList = propsList,
                                selectedPropId = selectedPropId,
                                selectedPropIds = selectedPropIds.toSet(),
                                multiSelectMode = multiSelectMode,
                                worldSizeMeters = worldSizeMeters,
                                opacity = leftDockOpacity,
                                miniMode = leftDockMini,
                                onOpacityChange = { leftDockOpacity = it },
                                onToggleMiniMode = { leftDockMini = !leftDockMini },
                                onToggleMultiSelectMode = { multiSelectMode = !multiSelectMode },
                                onCollapse = { leftDockOpen = false },
                                onFocusIslandOverview = { NativeBridge.mapFocusIslandOverview() },
                                onSelectProp = { id ->
                                    if (multiSelectMode) {
                                        NativeBridge.mapTogglePropSelection(id)
                                        syncStateFromNative()
                                    } else if (NativeBridge.mapSelectProp(id)) {
                                        syncStateFromNative()
                                    }
                                },
                                onFocusProp = { id ->
                                    NativeBridge.mapSelectProp(id)
                                    NativeBridge.mapFocusSelected()
                                    syncStateFromNative()
                                },
                                onToggleVisible = { id, vis ->
                                    if (NativeBridge.mapSetPropVisible(id, vis)) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onToggleLocked = { id, locked ->
                                    if (NativeBridge.mapSetPropLocked(id, locked)) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onDuplicateProp = { id ->
                                    val dupId = NativeBridge.mapDuplicateProp(id)
                                    if (dupId != 0) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onRenameProp = { id, name ->
                                    if (NativeBridge.mapRenameProp(id, name)) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onDeleteProp = { id ->
                                    if (NativeBridge.mapDeletePropById(id)) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                modifier = Modifier.align(Alignment.CenterStart)
                            )
                        } else {
                            CollapsedDockHandle(
                                icon = Icons.Default.AccountTree,
                                label = "Tree",
                                tint = GodotHudColors.CyanGlow,
                                onClick = { leftDockOpen = true },
                                modifier = Modifier.align(Alignment.CenterStart)
                            )
                        }

                        // RIGHT COLLAPSIBLE GLASS DOCK (Inspector)
                        if (rightDockOpen) {
                            InspectorGlassDock(
                                selectedProp = selectedProp,
                                selectedPropIds = selectedPropIds.toSet(),
                                brushSizeMeters = brushSizeMeters,
                                brushStrength = brushStrength,
                                brushFalloff = brushFalloff,
                                selectedSplatLayer = selectedSplatLayer,
                                visualSettings = visualSettings,
                                drawDistanceMeters = drawDistanceMeters,
                                opacity = rightDockOpacity,
                                miniMode = rightDockMini,
                                onOpacityChange = { rightDockOpacity = it },
                                onToggleMiniMode = { rightDockMini = !rightDockMini },
                                onCollapse = { rightDockOpen = false },
                                onBrushSizeChange = { brushSizeMeters = it },
                                onBrushStrengthChange = { brushStrength = it },
                                onBrushFalloffChange = { brushFalloff = it },
                                onSelectSplatLayer = { layerIdx ->
                                    selectedSplatLayer = layerIdx
                                    toolMode = MapToolMode.PAINT
                                },
                                onGridSnapStepChange = { step ->
                                    visualSettings = visualSettings.copy(gridSnapMeters = step)
                                },
                                onDrawDistanceChange = { drawDistanceMeters = it },
                                onVisualSettingsChange = { visualSettings = it },
                                onFocusSelected = { NativeBridge.mapFocusSelected() },
                                onSnapToGround = {
                                    if (NativeBridge.mapSnapSelectedPropsToTerrain(alignToSlope = false)) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onSnapAndAlignSelected = {
                                    if (NativeBridge.mapSnapSelectedPropsToTerrain(alignToSlope = true)) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onToggleLocked = { id, locked ->
                                    if (NativeBridge.mapSetPropLocked(id, locked)) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onDuplicateProp = { id ->
                                    if (NativeBridge.mapDuplicateProp(id) != 0) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onDuplicateGroup = {
                                    if (NativeBridge.mapDuplicateSelectedGroup(8f, 8f) > 0) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onSaveSelectionAsPrefab = { showSavePrefabDialog = true },
                                onRotateGroupY = { deg ->
                                    if (NativeBridge.mapRotateSelectedGroupY(deg)) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onScaleGroup = { factor ->
                                    if (NativeBridge.mapScaleSelectedGroup(factor)) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onDeleteGroup = {
                                    if (NativeBridge.mapDeleteSelectedGroup() > 0) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                onClearSelection = {
                                    NativeBridge.mapClearPropSelection()
                                    syncStateFromNative()
                                },
                                onTransformUpdate = { px, py, pz, rx, ry, rz, sx, sy, sz ->
                                    NativeBridge.mapUpdateSelectedPropTransform(px, py, pz, rx, ry, rz, sx, sy, sz)
                                    isDirty = true
                                    syncStateFromNative()
                                },
                                onAnimChange = { animIdx, playing, loop, timeSec ->
                                    NativeBridge.mapSetSelectedPropAnim(
                                        animIdx = animIdx,
                                        playing = playing,
                                        loop = loop,
                                        timeSec = timeSec
                                    )
                                    isDirty = true
                                    syncStateFromNative()
                                },
                                onDeleteProp = { id ->
                                    if (NativeBridge.mapDeletePropById(id)) {
                                        isDirty = true
                                        syncStateFromNative()
                                    }
                                },
                                modifier = Modifier.align(Alignment.CenterEnd)
                            )
                        } else {
                            CollapsedDockHandle(
                                icon = Icons.Default.Tune,
                                label = "Insp",
                                tint = GodotHudColors.BlueAccent,
                                onClick = { rightDockOpen = true },
                                modifier = Modifier.align(Alignment.CenterEnd)
                            )
                        }
                    }
                }

                // 3. Bottom Glass Mode & Context Tool Dock
                if (showBottomDock && !isPreviewPlaying) {
                    BottomGlassToolBar(
                        toolMode = toolMode,
                        sculptBrush = sculptBrush,
                        brushShapeMode = brushShapeMode,
                        brushFalloff = brushFalloff,
                        brushSizeMeters = brushSizeMeters,
                        brushStrength = brushStrength,
                        selectedSplatLayer = selectedSplatLayer,
                        customLayerFlags = customLayerFlags,
                        stampPreset = stampPreset,
                        stampSizeMeters = stampSizeMeters,
                        stampHeightMeters = stampHeightMeters,
                        stampRotationDeg = stampRotationDeg,
                        roadWidthMeters = roadWidthMeters,
                        roadAutoFlatten = roadAutoFlatten,
                        waterEnabled = waterEnabled,
                        waterLevelMeters = waterLevelMeters,
                        showWaterBar = showWaterBar,
                        cameraLockDuringPaint = cameraLockDuringPaint,
                        scatterBiome = scatterBiome,
                        scatterDensity = scatterDensity,
                        scatterRandomScale = scatterRandomScale,
                        scatterRandomRot = scatterRandomRot,
                        activeMarkerType = activeMarkerType,
                        propsList = propsList,
                        assetFilterTab = assetFilterTab,
                        favoriteAssetIds = favoriteAssetIds,
                        activePlacementAsset = activePlacementAsset,
                        customAssets = customAssets,
                        prefabsList = prefabsList,
                        selectedCount = selectedPropIds.size,
                        randomRotScaleOnPlace = randomRotScaleOnPlace,
                        autoAlignSlope = autoAlignSlope,
                        onSelectToolMode = { mode ->
                            toolMode = mode
                            marqueeBoxMode = false
                        },
                        onSelectSculptBrush = { sculptBrush = it },
                        onSelectBrushShape = { brushShapeMode = it },
                        onBrushFalloffChange = { brushFalloff = it },
                        onBrushSizeChange = { brushSizeMeters = it },
                        onBrushStrengthChange = { brushStrength = it },
                        onGaussianSmoothMap = {
                            if (NativeBridge.mapSmoothTerrainGaussian(1)) {
                                isDirty = true
                                syncStateFromNative()
                                Toast.makeText(context, "Applied Gaussian smooth pass", Toast.LENGTH_SHORT).show()
                            }
                        },
                        onSelectStampPreset = { stampPreset = it },
                        onStampSizeChange = { stampSizeMeters = it },
                        onStampHeightChange = { stampHeightMeters = it },
                        onStampRotationChange = { stampRotationDeg = it },
                        onStampAtCenter = {
                            if (NativeBridge.mapApplyStampAt(0f, 0f, atCameraTarget = true)) {
                                isDirty = true
                                syncStateFromNative()
                            }
                        },
                        onRoadWidthChange = { roadWidthMeters = it },
                        onToggleRoadAutoFlatten = { roadAutoFlatten = !roadAutoFlatten },
                        onStartNewRoad = { NativeBridge.mapStartNewRoad() },
                        onUndoRoadPoint = {
                            if (NativeBridge.mapUndoLastRoadPoint()) {
                                isDirty = true
                                syncStateFromNative()
                            }
                        },
                        onFlattenActiveRoad = {
                            if (NativeBridge.mapFlattenActiveRoad()) {
                                isDirty = true
                                syncStateFromNative()
                                Toast.makeText(context, "Terrain flattened along road spline!", Toast.LENGTH_SHORT).show()
                            }
                        },
                        onClearAllRoads = {
                            NativeBridge.mapClearRoads()
                            isDirty = true
                        },
                        onToggleWaterBar = { showWaterBar = !showWaterBar },
                        onToggleWaterEnabled = { waterEnabled = !waterEnabled; isDirty = true },
                        onWaterLevelChange = { waterLevelMeters = it; isDirty = true },
                        onToggleCameraLock = { cameraLockDuringPaint = !cameraLockDuringPaint },
                        onSelectScatterBiome = { scatterBiome = it },
                        onScatterDensityChange = { scatterDensity = it },
                        onToggleScatterRandomScale = { scatterRandomScale = !scatterRandomScale },
                        onToggleScatterRandomRot = { scatterRandomRot = !scatterRandomRot },
                        onScatterBurstCenter = {
                            val cnt = NativeBridge.mapApplyScatterAt(0f, 0f, atCameraTarget = true)
                            if (cnt > 0) {
                                isDirty = true
                                syncStateFromNative()
                                Toast.makeText(context, "Scattered $cnt foliage props!", Toast.LENGTH_SHORT).show()
                            }
                        },
                        onSelectMarkerType = { m ->
                            activeMarkerType = m
                            NativeBridge.mapSetActiveMarkerAsset(m.assetId)
                        },
                        onDropMarkerCenter = {
                            val cam = NativeBridge.mapGetCamera()
                            val pid = NativeBridge.mapPlacePropAt(activeMarkerType.assetId, cam[0], cam[2])
                            if (pid > 0) {
                                isDirty = true
                                syncStateFromNative()
                                Toast.makeText(
                                    context,
                                    "Pinned ${activeMarkerType.label} @ (${cam[0].toInt()}m, ${cam[2].toInt()}m)",
                                    Toast.LENGTH_SHORT
                                ).show()
                            }
                        },
                        onSelectAssetFilter = { assetFilterTab = it },
                        onToggleFavoriteAsset = { id -> toggleFavoriteAsset(id) },
                        onSelectSplatLayer = { selectedSplatLayer = it },
                        onImportLayerTexture = { layerIdx ->
                            pendingCustomTexLayer = layerIdx
                            pickLayerTextureLauncher.launch(arrayOf("image/*"))
                        },
                        onResetLayerTexture = { layerIdx ->
                            NativeBridge.mapResetLayerCustomTexture(layerIdx)
                            customLayerFlags = customLayerFlags.mapIndexed { i, v -> if (i == layerIdx) false else v }
                        },
                        onToggleRandomRotScale = { randomRotScaleOnPlace = !randomRotScaleOnPlace },
                        onToggleAutoAlignSlope = { autoAlignSlope = !autoAlignSlope },
                        onSaveGroupPrefab = { showSavePrefabDialog = true },
                        onDeletePrefab = { id ->
                            if (NativeBridge.mapDeletePrefab(id)) {
                                if (activePlacementAsset == "prefab:$id") activePlacementAsset = "house"
                                isDirty = true
                                syncStateFromNative()
                            }
                        },
                        onSelectPlacementAsset = { assetId ->
                            activePlacementAsset = assetId
                            NativeBridge.mapSetActivePlacementAsset(assetId)
                            toolMode = MapToolMode.PLACE
                            marqueeBoxMode = false
                        },
                        onPickGltf = { pickGltfLauncher.launch(arrayOf("*/*")) },
                        onPickHeightmap = { showHeightmapModal = true },
                        onOpenJsonModal = { showJsonModal = true },
                        onOpenExportModal = { showExportModal = true },
                        onFocusCenter = { NativeBridge.mapFocusCenter() }
                    )
                }
            }

            // Non-blocking Busy Progress Overlay
            if (isBusy) {
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(Color.Black.copy(alpha = 0.65f))
                        .clickable(enabled = false) {},
                    contentAlignment = Alignment.Center
                ) {
                    Surface(
                        color = GodotHudColors.CharcoalSurface,
                        shape = RoundedCornerShape(12.dp),
                        modifier = Modifier.border(1.dp, GodotHudColors.CyanGlow, RoundedCornerShape(12.dp))
                    ) {
                        Row(
                            modifier = Modifier.padding(20.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(14.dp)
                        ) {
                            CircularProgressIndicator(color = GodotHudColors.CyanGlow, modifier = Modifier.size(28.dp))
                            Text(busyMessage, color = GodotHudColors.TextPrimary, fontSize = 13.sp)
                        }
                    }
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // Dialogs (Heightmap 23399.png, Scene JSON, Export .GLB/.OBJ, Auto-Save Recovery)
    // -------------------------------------------------------------------------
    if (showHeightmapModal) {
        HeightmapImportDialog(
            theme = theme,
            currentWorldSize = worldSizeMeters,
            currentMinHeight = minHeightMeters,
            currentMaxHeight = maxHeightMeters,
            onPickPng = { ws, minH, maxH, smooth ->
                pendingImportWorldSize = ws
                pendingImportMinH = minH
                pendingImportMaxH = maxH
                pendingImportSmooth = smooth
                showHeightmapModal = false
                pickHeightmapLauncher.launch(arrayOf("image/png", "image/*"))
            },
            onLoadSample = { ws ->
                showHeightmapModal = false
                NativeBridge.mapResetSample(ws)
                worldSizeMeters = ws
                isDirty = true
                syncStateFromNative()
                Toast.makeText(context, "Generated sample ${ws.toInt()}m × ${ws.toInt()}m map", Toast.LENGTH_SHORT).show()
            },
            onSmoothCurrent = {
                showHeightmapModal = false
                scope.launch {
                    isBusy = true
                    busyMessage = "Applying Gaussian terrain smoothing..."
                    val ok = withContext(Dispatchers.Default) {
                        NativeBridge.mapSmoothTerrainGaussian(1)
                    }
                    if (ok) {
                        isDirty = true
                        syncStateFromNative()
                        Toast.makeText(context, "Gaussian smooth pass applied!", Toast.LENGTH_SHORT).show()
                    }
                    isBusy = false
                }
            },
            onDismiss = { showHeightmapModal = false }
        )
    }

    if (showJsonModal) {
        SceneJsonDialog(
            theme = theme,
            hasAutoSave = MapLayoutSerializer.hasAutoSave(workspaceDir),
            onExportJson = {
                showJsonModal = false
                saveJsonLauncher.launch("qivforge_map_layout.json")
            },
            onImportJson = {
                showJsonModal = false
                loadJsonLauncher.launch(arrayOf("application/json", "*/*"))
            },
            onSaveAutoSaveNow = {
                showJsonModal = false
                scope.launch(Dispatchers.IO) {
                    val ok = MapLayoutSerializer.saveAutoSave(
                        workspaceDir, lowPolyPreview, lowRamSafeMode, cameraLockDuringPaint,
                        customAssets, waterEnabled, waterLevelMeters
                    )
                    withContext(Dispatchers.Main) {
                        autoSaveLabel = if (ok) "Auto-saved" else "Save err"
                        Toast.makeText(context, if (ok) "Auto-save checkpoint written" else "Auto-save failed", Toast.LENGTH_SHORT).show()
                    }
                }
            },
            onRestoreAutoSave = {
                showJsonModal = false
                scope.launch {
                    isBusy = true
                    busyMessage = "Restoring auto-save..."
                    val json = withContext(Dispatchers.IO) { MapLayoutSerializer.readAutoSaveJson(workspaceDir) }
                    if (json != null) {
                        val res = withContext(Dispatchers.IO) {
                            MapLayoutSerializer.applySceneJson(context, workspaceDir, json, lowRamSafeMode)
                        }
                        res.onSuccess { loaded ->
                            worldSizeMeters = loaded.worldSizeMeters
                            minHeightMeters = loaded.minHeight
                            maxHeightMeters = loaded.maxHeight
                            lowPolyPreview = loaded.lowPolyPreview
                            lowRamSafeMode = loaded.lowRamSafeMode
                            waterEnabled = loaded.waterEnabled
                            waterLevelMeters = loaded.waterLevelMeters
                            if (loaded.customModels.isNotEmpty()) {
                                customAssets = (customAssets + loaded.customModels).distinctBy { it.assetId }
                            }
                            syncStateFromNative()
                            Toast.makeText(context, "Auto-save restored", Toast.LENGTH_SHORT).show()
                        }.onFailure { err ->
                            Toast.makeText(context, "Restore failed: ${err.message}", Toast.LENGTH_LONG).show()
                        }
                    }
                    isBusy = false
                }
            },
            onDismiss = { showJsonModal = false }
        )
    }

    if (showExportModal) {
        MeshExportDialog(
            theme = theme,
            onExportMesh = { fmt, lodStep, includeColors ->
                pendingExportFormat = fmt
                pendingExportLodStep = lodStep
                pendingExportColors = includeColors
                showExportModal = false
                exportMeshLauncher.launch("qivforge_scene_${worldSizeMeters.toInt()}m.$fmt")
            },
            onDismiss = { showExportModal = false }
        )
    }

    if (showRecoveryDialog) {
        AlertDialog(
            onDismissRequest = { showRecoveryDialog = false },
            containerColor = GodotHudColors.CharcoalSurface,
            title = { Text("Last Auto-Save Restore Karein?", color = GodotHudColors.TextPrimary, fontWeight = FontWeight.Bold) },
            text = {
                Text(
                    "An auto-saved scene backup (terrain, props, roads & water) was found on this device. Would you like to restore it or start fresh?",
                    color = GodotHudColors.TextMuted,
                    fontSize = 13.sp
                )
            },
            confirmButton = {
                Button(
                    onClick = {
                        showRecoveryDialog = false
                        scope.launch {
                            isBusy = true
                            busyMessage = "Restoring auto-saved map..."
                            val json = withContext(Dispatchers.IO) { MapLayoutSerializer.readAutoSaveJson(workspaceDir) }
                            if (json != null) {
                                val res = withContext(Dispatchers.IO) {
                                    MapLayoutSerializer.applySceneJson(context, workspaceDir, json, lowRamSafeMode)
                                }
                                res.onSuccess { loaded ->
                                    worldSizeMeters = loaded.worldSizeMeters
                                    minHeightMeters = loaded.minHeight
                                    maxHeightMeters = loaded.maxHeight
                                    lowPolyPreview = loaded.lowPolyPreview
                                    waterEnabled = loaded.waterEnabled
                                    waterLevelMeters = loaded.waterLevelMeters
                                    if (loaded.customModels.isNotEmpty()) {
                                        customAssets = (customAssets + loaded.customModels).distinctBy { it.assetId }
                                    }
                                    syncStateFromNative()
                                    Toast.makeText(context, "Restored auto-saved map", Toast.LENGTH_SHORT).show()
                                }
                            }
                            isBusy = false
                        }
                    },
                    colors = ButtonDefaults.buttonColors(containerColor = GodotHudColors.CyanGlow)
                ) {
                    Text("Recover Map", color = Color.Black, fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = {
                TextButton(
                    onClick = {
                        MapLayoutSerializer.clearAutoSave(workspaceDir)
                        showRecoveryDialog = false
                    }
                ) {
                    Text("Start Fresh", color = GodotHudColors.DangerRed)
                }
            }
        )
    }

    if (showSavePrefabDialog) {
        var prefabTitle by remember { mutableStateOf("Compound_${prefabsList.size + 1}") }
        AlertDialog(
            onDismissRequest = { showSavePrefabDialog = false },
            containerColor = GodotHudColors.CharcoalSurface,
            title = { Text("Save Group as Prefab", color = GodotHudColors.TextPrimary, fontWeight = FontWeight.Bold) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text(
                        text = "Saves ${selectedPropIds.size.coerceAtLeast(1)} selected object(s) as a reusable town/compound prefab.",
                        color = GodotHudColors.TextMuted,
                        fontSize = 12.sp
                    )
                    OutlinedTextField(
                        value = prefabTitle,
                        onValueChange = { prefabTitle = it },
                        singleLine = true,
                        label = { Text("Prefab Name") }
                    )
                }
            },
            confirmButton = {
                Button(
                    onClick = {
                        val name = prefabTitle.trim().ifBlank { "Compound_${prefabsList.size + 1}" }
                        val id = "pf_${System.currentTimeMillis()}"
                        if (NativeBridge.mapSaveSelectionAsPrefab(id, name)) {
                            activePlacementAsset = "prefab:$id"
                            NativeBridge.mapSetActivePlacementAsset("prefab:$id")
                            isDirty = true
                            syncStateFromNative()
                            Toast.makeText(context, "Saved '$name' — tap Assets to place anytime!", Toast.LENGTH_SHORT).show()
                        }
                        showSavePrefabDialog = false
                    },
                    colors = ButtonDefaults.buttonColors(containerColor = GodotHudColors.CyanGlow)
                ) {
                    Text("Save Prefab", color = Color.Black, fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = {
                TextButton(onClick = { showSavePrefabDialog = false }) {
                    Text("Cancel", color = GodotHudColors.TextMuted)
                }
            }
        )
    }
}

@Composable
private fun CollapsedDockHandle(
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    label: String,
    tint: Color,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = modifier
            .clip(RoundedCornerShape(10.dp))
            .background(GodotHudColors.CharcoalBg.copy(alpha = 0.72f))
            .border(1.dp, tint.copy(alpha = 0.55f), RoundedCornerShape(10.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 6.dp, vertical = 10.dp)
    ) {
        Icon(icon, contentDescription = label, tint = tint, modifier = Modifier.size(16.dp))
        Spacer(Modifier.height(3.dp))
        Text(label, color = GodotHudColors.TextPrimary, fontSize = 9.sp, fontWeight = FontWeight.Medium)
    }
}

@Composable
private fun ViewportQuickPill(
    label: String,
    icon: androidx.compose.ui.graphics.vector.ImageVector,
    accent: Color,
    onClick: () -> Unit
) {
    Row(
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(4.dp),
        modifier = Modifier
            .height(26.dp)
            .clip(RoundedCornerShape(13.dp))
            .background(GodotHudColors.CharcoalBg.copy(alpha = 0.78f))
            .border(1.dp, accent.copy(alpha = 0.55f), RoundedCornerShape(13.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 8.dp)
    ) {
        Icon(icon, contentDescription = null, tint = accent, modifier = Modifier.size(13.dp))
        Text(label, color = GodotHudColors.TextPrimary, fontSize = 10.sp, fontWeight = FontWeight.Medium)
    }
}

@Composable
private fun BottomGlassToolBar(
    toolMode: MapToolMode,
    sculptBrush: MapSculptBrush,
    brushShapeMode: BrushShapeMode,
    brushFalloff: Int,
    brushSizeMeters: Float,
    brushStrength: Float,
    selectedSplatLayer: Int,
    customLayerFlags: List<Boolean>,
    stampPreset: StampPreset,
    stampSizeMeters: Float,
    stampHeightMeters: Float,
    stampRotationDeg: Float,
    activePlacementAsset: String,
    customAssets: List<CustomModelEntry>,
    prefabsList: List<MapPrefabUiItem>,
    selectedCount: Int,
    randomRotScaleOnPlace: Boolean,
    autoAlignSlope: Boolean,
    onSelectToolMode: (MapToolMode) -> Unit,
    onSelectSculptBrush: (MapSculptBrush) -> Unit,
    onSelectBrushShape: (BrushShapeMode) -> Unit,
    onBrushFalloffChange: (Int) -> Unit,
    onBrushSizeChange: (Float) -> Unit,
    onBrushStrengthChange: (Float) -> Unit,
    onGaussianSmoothMap: () -> Unit,
    onSelectStampPreset: (StampPreset) -> Unit,
    onStampSizeChange: (Float) -> Unit,
    onStampHeightChange: (Float) -> Unit,
    onStampRotationChange: (Float) -> Unit,
    onStampAtCenter: () -> Unit,
    onRoadWidthChange: (Float) -> Unit,
    onToggleRoadAutoFlatten: () -> Unit,
    onStartNewRoad: () -> Unit,
    onUndoRoadPoint: () -> Unit,
    onFlattenActiveRoad: () -> Unit,
    onClearAllRoads: () -> Unit,
    onToggleWaterBar: () -> Unit,
    onToggleWaterEnabled: () -> Unit,
    onWaterLevelChange: (Float) -> Unit,
    roadWidthMeters: Float,
    roadAutoFlatten: Boolean,
    waterEnabled: Boolean,
    waterLevelMeters: Float,
    showWaterBar: Boolean,
    cameraLockDuringPaint: Boolean,
    scatterBiome: ScatterBiomeMode,
    scatterDensity: Float,
    scatterRandomScale: Boolean,
    scatterRandomRot: Boolean,
    activeMarkerType: BrMarkerType,
    propsList: List<MapPropUiItem>,
    assetFilterTab: AssetLibraryFilter,
    favoriteAssetIds: Set<String>,
    onToggleCameraLock: () -> Unit,
    onSelectScatterBiome: (ScatterBiomeMode) -> Unit,
    onScatterDensityChange: (Float) -> Unit,
    onToggleScatterRandomScale: () -> Unit,
    onToggleScatterRandomRot: () -> Unit,
    onScatterBurstCenter: () -> Unit,
    onSelectMarkerType: (BrMarkerType) -> Unit,
    onDropMarkerCenter: () -> Unit,
    onSelectAssetFilter: (AssetLibraryFilter) -> Unit,
    onToggleFavoriteAsset: (String) -> Unit,
    onSelectSplatLayer: (Int) -> Unit,
    onImportLayerTexture: (Int) -> Unit,
    onResetLayerTexture: (Int) -> Unit,
    onToggleRandomRotScale: () -> Unit,
    onToggleAutoAlignSlope: () -> Unit,
    onSaveGroupPrefab: () -> Unit,
    onDeletePrefab: (String) -> Unit,
    onSelectPlacementAsset: (String) -> Unit,
    onPickGltf: () -> Unit,
    onPickHeightmap: () -> Unit,
    onOpenJsonModal: () -> Unit,
    onOpenExportModal: () -> Unit,
    onFocusCenter: () -> Unit
) {
    Surface(
        color = GodotHudColors.CharcoalBg.copy(alpha = 0.90f),
        shape = RoundedCornerShape(topStart = 14.dp, topEnd = 14.dp),
        modifier = Modifier
            .fillMaxWidth()
            .border(1.dp, GodotHudColors.BorderGlow, RoundedCornerShape(topStart = 14.dp, topEnd = 14.dp))
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 10.dp, vertical = 7.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            // Primary Mode Pills + Quick File Actions
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(6.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                listOf(
                    MapToolMode.CAMERA to "Orbit",
                    MapToolMode.SCULPT to "Sculpt",
                    MapToolMode.STAMP to "Stamp",
                    MapToolMode.PAINT to "Paint",
                    MapToolMode.ROAD_SPLINE to "Road",
                    MapToolMode.SCATTER to "Scatter",
                    MapToolMode.MARKER_PIN to "Markers",
                    MapToolMode.PLACE to "Assets & Place"
                ).forEach { (mode, title) ->
                    val active = when (mode) {
                        MapToolMode.PLACE -> toolMode in listOf(
                            MapToolMode.PLACE, MapToolMode.SELECT, MapToolMode.MOVE,
                            MapToolMode.ROTATE, MapToolMode.SCALE
                        )
                        else -> toolMode == mode
                    }
                    FilterChip(
                        selected = active,
                        onClick = { onSelectToolMode(mode) },
                        label = { Text(title, fontSize = 11.sp, fontWeight = if (active) FontWeight.Bold else FontWeight.Normal) },
                        modifier = Modifier.height(28.dp)
                    )
                }

                FilterChip(
                    selected = showWaterBar,
                    onClick = onToggleWaterBar,
                    label = {
                        Text(
                            text = if (waterEnabled) "Ocean ${waterLevelMeters.toInt()}m" else "Ocean OFF",
                            fontSize = 10.sp,
                            color = if (waterEnabled) GodotHudColors.CyanGlow else GodotHudColors.TextMuted
                        )
                    },
                    modifier = Modifier.height(28.dp)
                )

                Spacer(Modifier.width(4.dp))
                OutlinedButton(
                    onClick = onPickHeightmap,
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                    modifier = Modifier.height(28.dp)
                ) {
                    Text("23399.png", fontSize = 10.sp, color = GodotHudColors.CyanGlow)
                }
                OutlinedButton(
                    onClick = onOpenJsonModal,
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                    modifier = Modifier.height(28.dp)
                ) {
                    Text("JSON", fontSize = 10.sp, color = GodotHudColors.BlueAccent)
                }
                Button(
                    onClick = onOpenExportModal,
                    colors = ButtonDefaults.buttonColors(containerColor = GodotHudColors.CyanGlow),
                    contentPadding = PaddingValues(horizontal = 9.dp, vertical = 0.dp),
                    modifier = Modifier.height(28.dp)
                ) {
                    Text("Export", color = Color.Black, fontSize = 10.sp, fontWeight = FontWeight.Bold)
                }
            }

            // Context Strip based on active mode
            when (toolMode) {
                MapToolMode.CAMERA, MapToolMode.WALK, MapToolMode.RULER -> {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Text(
                            text = "1F Drag: Orbit · 2F Pinch: Full-Map Zoom · 2F Drag: Pan · Double-Tap: Focus",
                            color = GodotHudColors.TextMuted,
                            fontSize = 10.sp,
                            modifier = Modifier.weight(1f)
                        )
                        Spacer(Modifier.width(6.dp))
                        OutlinedButton(
                            onClick = onFocusCenter,
                            contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                            modifier = Modifier.height(26.dp)
                        ) {
                            Text("Center Map", fontSize = 10.sp, color = GodotHudColors.CyanGlow)
                        }
                    }
                }

                MapToolMode.SCULPT -> {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(5.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        MapSculptBrush.entries.forEach { b ->
                            FilterChip(
                                selected = sculptBrush == b,
                                onClick = { onSelectSculptBrush(b) },
                                label = { Text(b.label, fontSize = 10.sp) },
                                modifier = Modifier.height(26.dp)
                            )
                        }
                        BrushShapeMode.entries.forEach { sh ->
                            FilterChip(
                                selected = brushShapeMode == sh,
                                onClick = { onSelectBrushShape(sh) },
                                label = { Text(sh.label, fontSize = 10.sp) },
                                modifier = Modifier.height(26.dp)
                            )
                        }
                        listOf(0 to "Smooth", 1 to "Linear", 2 to "Sharp").forEach { (id, lbl) ->
                            FilterChip(
                                selected = brushFalloff == id,
                                onClick = { onBrushFalloffChange(id) },
                                label = { Text(lbl, fontSize = 10.sp) },
                                modifier = Modifier.height(26.dp)
                            )
                        }
                        OutlinedButton(
                            onClick = onGaussianSmoothMap,
                            contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                            modifier = Modifier.height(26.dp)
                        ) {
                            Text("Smooth Map", fontSize = 10.sp, color = GodotHudColors.CyanGlow)
                        }
                    }
                    BrushSlidersRow(
                        sizeMeters = brushSizeMeters,
                        strength = brushStrength,
                        onSizeChange = onBrushSizeChange,
                        onStrengthChange = onBrushStrengthChange
                    )
                }

                MapToolMode.STAMP -> {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        StampPreset.entries.forEach { st ->
                            FilterChip(
                                selected = stampPreset == st,
                                onClick = { onSelectStampPreset(st) },
                                label = { Text(st.label, fontSize = 10.sp) },
                                modifier = Modifier.height(26.dp)
                            )
                        }
                        Button(
                            onClick = onStampAtCenter,
                            colors = ButtonDefaults.buttonColors(containerColor = GodotHudColors.WarningAmber),
                            contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
                            modifier = Modifier.height(26.dp)
                        ) {
                            Text("Stamp Here", color = Color.Black, fontSize = 10.sp, fontWeight = FontWeight.Bold)
                        }
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Row(modifier = Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
                            Text("Sz ${stampSizeMeters.toInt()}m", color = GodotHudColors.TextPrimary, fontSize = 9.sp, modifier = Modifier.width(44.dp))
                            Slider(value = stampSizeMeters, onValueChange = onStampSizeChange, valueRange = 12f..320f, modifier = Modifier.weight(1f).height(22.dp))
                        }
                        Row(modifier = Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
                            Text("Ht ${stampHeightMeters.toInt()}m", color = GodotHudColors.TextPrimary, fontSize = 9.sp, modifier = Modifier.width(42.dp))
                            Slider(value = stampHeightMeters, onValueChange = onStampHeightChange, valueRange = 4f..180f, modifier = Modifier.weight(1f).height(22.dp))
                        }
                        Row(modifier = Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
                            Text("${stampRotationDeg.toInt()}°", color = GodotHudColors.WarningAmber, fontSize = 9.sp, modifier = Modifier.width(30.dp))
                            Slider(value = stampRotationDeg, onValueChange = onStampRotationChange, valueRange = 0f..360f, modifier = Modifier.weight(1f).height(22.dp))
                        }
                    }
                }

                MapToolMode.PAINT -> {
                    val layers = listOf(
                        Triple(0, "Grass", Color(0xFF4CAF50)),
                        Triple(1, "Sand", Color(0xFFE5C158)),
                        Triple(2, "Rock", Color(0xFF787A7E)),
                        Triple(3, "Road", Color(0xFF34383F))
                    )
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        layers.forEach { (idx, label, col) ->
                            val sel = selectedSplatLayer == idx
                            val hasCustom = customLayerFlags.getOrElse(idx) { false }
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(5.dp),
                                modifier = Modifier
                                    .clip(RoundedCornerShape(14.dp))
                                    .background(if (sel) GodotHudColors.CyanGlow.copy(alpha = 0.22f) else GodotHudColors.CharcoalSurface)
                                    .border(1.dp, if (sel) GodotHudColors.CyanGlow else GodotHudColors.BorderSubtle, RoundedCornerShape(14.dp))
                                    .clickable { onSelectSplatLayer(idx) }
                                    .padding(horizontal = 8.dp, vertical = 4.dp)
                            ) {
                                Box(Modifier.size(11.dp).clip(CircleShape).background(col))
                                Text(if (hasCustom) "$label★" else label, color = GodotHudColors.TextPrimary, fontSize = 10.sp)
                            }
                        }
                        BrushShapeMode.entries.forEach { sh ->
                            FilterChip(
                                selected = brushShapeMode == sh,
                                onClick = { onSelectBrushShape(sh) },
                                label = { Text(sh.label, fontSize = 10.sp) },
                                modifier = Modifier.height(26.dp)
                            )
                        }
                        OutlinedButton(
                            onClick = { onImportLayerTexture(selectedSplatLayer) },
                            contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                            modifier = Modifier.height(26.dp)
                        ) {
                            Text("+Tex PNG/JPG", fontSize = 10.sp, color = GodotHudColors.CyanGlow)
                        }
                        if (customLayerFlags.getOrElse(selectedSplatLayer) { false }) {
                            OutlinedButton(
                                onClick = { onResetLayerTexture(selectedSplatLayer) },
                                contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                                modifier = Modifier.height(26.dp)
                            ) {
                                Text("Reset Tex", fontSize = 10.sp, color = GodotHudColors.WarningAmber)
                            }
                        }
                    }
                    BrushSlidersRow(
                        sizeMeters = brushSizeMeters,
                        strength = brushStrength,
                        onSizeChange = onBrushSizeChange,
                        onStrengthChange = onBrushStrengthChange
                    )
                }

                MapToolMode.ROAD_SPLINE -> {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(5.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        FilterChip(
                            selected = roadAutoFlatten,
                            onClick = onToggleRoadAutoFlatten,
                            label = { Text("Auto-Flatten", fontSize = 10.sp) },
                            modifier = Modifier.height(26.dp)
                        )
                        OutlinedButton(
                            onClick = onStartNewRoad,
                            contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                            modifier = Modifier.height(26.dp)
                        ) { Text("New Road", fontSize = 10.sp, color = GodotHudColors.CyanGlow) }
                        OutlinedButton(
                            onClick = onUndoRoadPoint,
                            contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                            modifier = Modifier.height(26.dp)
                        ) { Text("Undo Pt", fontSize = 10.sp) }
                        OutlinedButton(
                            onClick = onFlattenActiveRoad,
                            contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                            modifier = Modifier.height(26.dp)
                        ) { Text("Bake Flatten", fontSize = 10.sp, color = GodotHudColors.SuccessGreen) }
                        OutlinedButton(
                            onClick = onClearAllRoads,
                            contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                            modifier = Modifier.height(26.dp)
                        ) { Text("Clear", fontSize = 10.sp, color = GodotHudColors.DangerRed) }
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        Text("Tap terrain to add spline points", color = GodotHudColors.TextMuted, fontSize = 10.sp)
                        Spacer(Modifier.width(4.dp))
                        Text("Width ${roadWidthMeters.toInt()}m", color = GodotHudColors.CyanGlow, fontSize = 10.sp, modifier = Modifier.width(62.dp))
                        Slider(
                            value = roadWidthMeters,
                            onValueChange = onRoadWidthChange,
                            valueRange = 4f..28f,
                            modifier = Modifier.weight(1f).height(24.dp)
                        )
                    }
                }

                MapToolMode.SCATTER -> {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(5.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        ScatterBiomeMode.entries.forEach { b ->
                            FilterChip(
                                selected = scatterBiome == b,
                                onClick = { onSelectScatterBiome(b) },
                                label = { Text(b.label, fontSize = 10.sp) },
                                modifier = Modifier.height(26.dp)
                            )
                        }
                        FilterChip(
                            selected = scatterRandomScale,
                            onClick = onToggleScatterRandomScale,
                            label = { Text("Rnd Scale", fontSize = 10.sp) },
                            modifier = Modifier.height(26.dp)
                        )
                        FilterChip(
                            selected = scatterRandomRot,
                            onClick = onToggleScatterRandomRot,
                            label = { Text("Rnd Rot", fontSize = 10.sp) },
                            modifier = Modifier.height(26.dp)
                        )
                        FilterChip(
                            selected = cameraLockDuringPaint,
                            onClick = onToggleCameraLock,
                            label = { Text(if (cameraLockDuringPaint) "1F Scatter" else "1F Orbit", fontSize = 10.sp) },
                            modifier = Modifier.height(26.dp)
                        )
                        OutlinedButton(
                            onClick = onScatterBurstCenter,
                            contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                            modifier = Modifier.height(26.dp)
                        ) {
                            Text("Burst Here", fontSize = 10.sp, color = GodotHudColors.SuccessGreen)
                        }
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        Row(modifier = Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
                            Text("Density ${(scatterDensity * 100).toInt()}%", color = GodotHudColors.TextPrimary, fontSize = 10.sp, modifier = Modifier.width(74.dp))
                            Slider(
                                value = scatterDensity,
                                onValueChange = onScatterDensityChange,
                                valueRange = 0.1f..1.0f,
                                modifier = Modifier.weight(1f).height(24.dp)
                            )
                        }
                        Row(modifier = Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
                            Text("Radius ${brushSizeMeters.toInt()}m", color = GodotHudColors.TextPrimary, fontSize = 10.sp, modifier = Modifier.width(66.dp))
                            Slider(
                                value = brushSizeMeters,
                                onValueChange = onBrushSizeChange,
                                valueRange = 5f..120f,
                                modifier = Modifier.weight(1f).height(24.dp)
                            )
                        }
                    }
                }

                MapToolMode.MARKER_PIN -> {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        BrMarkerType.entries.forEach { marker ->
                            val cnt = propsList.count { it.assetId == marker.assetId }
                            val badgeColor = Color(marker.colorHex)
                            FilterChip(
                                selected = activeMarkerType == marker,
                                onClick = { onSelectMarkerType(marker) },
                                leadingIcon = {
                                    Box(
                                        modifier = Modifier
                                            .size(9.dp)
                                            .clip(CircleShape)
                                            .background(badgeColor)
                                    )
                                },
                                label = { Text("${marker.label} ($cnt)", fontSize = 10.sp) },
                                modifier = Modifier.height(28.dp)
                            )
                        }
                        FilledTonalButton(
                            onClick = onDropMarkerCenter,
                            contentPadding = PaddingValues(horizontal = 9.dp, vertical = 0.dp),
                            modifier = Modifier.height(28.dp)
                        ) {
                            Text("Drop @ Center", fontSize = 10.sp, color = GodotHudColors.CyanGlow)
                        }
                    }
                    Text(
                        text = "Battle Royale Pins: Tap terrain to place ${activeMarkerType.label}. Exact world X/Y/Z saved in JSON \"markers\".",
                        color = GodotHudColors.TextMuted,
                        fontSize = 10.sp
                    )
                }

                MapToolMode.PLACE, MapToolMode.SELECT, MapToolMode.MOVE, MapToolMode.ROTATE, MapToolMode.SCALE -> {
                    val allPaletteItems = buildList {
                        add(AssetPaletteItem("house", "House", isBuiltIn = true))
                        add(AssetPaletteItem("tree", "Pine Tree", isBuiltIn = true))
                        add(AssetPaletteItem("grass", "Grass Tuft", isBuiltIn = true))
                        add(AssetPaletteItem("rock", "Boulder", isBuiltIn = true))
                        add(AssetPaletteItem("character", "Character (Anim)", isBuiltIn = true))
                        customAssets.forEach { add(AssetPaletteItem(it.assetId, it.displayName, isBuiltIn = false)) }
                    }
                    val filteredPalette = when (assetFilterTab) {
                        AssetLibraryFilter.ALL -> allPaletteItems
                        AssetLibraryFilter.FAVORITES -> allPaletteItems.filter { favoriteAssetIds.contains(it.assetId) }
                        AssetLibraryFilter.BUILTIN -> allPaletteItems.filter { it.isBuiltIn }
                        AssetLibraryFilter.CUSTOM -> allPaletteItems.filter { !it.isBuiltIn }
                    }
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(5.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        AssetLibraryFilter.entries.forEach { tab ->
                            val title = if (tab == AssetLibraryFilter.FAVORITES) {
                                "★ Fav (${allPaletteItems.count { favoriteAssetIds.contains(it.assetId) }})"
                            } else tab.label
                            FilterChip(
                                selected = assetFilterTab == tab,
                                onClick = { onSelectAssetFilter(tab) },
                                label = { Text(title, fontSize = 10.sp) },
                                modifier = Modifier.height(26.dp)
                            )
                        }
                        FilterChip(
                            selected = randomRotScaleOnPlace,
                            onClick = onToggleRandomRotScale,
                            label = { Text("Rnd Rot/Scale", fontSize = 10.sp) },
                            modifier = Modifier.height(26.dp)
                        )
                        FilterChip(
                            selected = autoAlignSlope,
                            onClick = onToggleAutoAlignSlope,
                            label = { Text("Align Slope", fontSize = 10.sp) },
                            modifier = Modifier.height(26.dp)
                        )
                        if (selectedCount > 0) {
                            OutlinedButton(
                                onClick = onSaveGroupPrefab,
                                contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                                modifier = Modifier.height(26.dp)
                            ) {
                                Text("Save Prefab ($selectedCount)", fontSize = 10.sp, color = GodotHudColors.CyanGlow)
                            }
                        }
                        prefabsList.forEach { pf ->
                            val pfAssetId = "prefab:${pf.id}"
                            val active = activePlacementAsset == pfAssetId && toolMode == MapToolMode.PLACE
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(4.dp),
                                modifier = Modifier
                                    .height(26.dp)
                                    .clip(RoundedCornerShape(8.dp))
                                    .background(if (active) GodotHudColors.CyanGlow.copy(alpha = 0.22f) else GodotHudColors.CharcoalSurface)
                                    .border(1.dp, if (active) GodotHudColors.CyanGlow else GodotHudColors.BorderSubtle, RoundedCornerShape(8.dp))
                                    .clickable { onSelectPlacementAsset(pfAssetId) }
                                    .padding(horizontal = 7.dp)
                            ) {
                                Text("${pf.name} (${pf.itemCount})", color = GodotHudColors.CyanGlow, fontSize = 10.sp, fontWeight = FontWeight.SemiBold)
                                Icon(
                                    Icons.Default.Close,
                                    contentDescription = "Delete Prefab",
                                    tint = GodotHudColors.TextMuted,
                                    modifier = Modifier.size(12.dp).clickable { onDeletePrefab(pf.id) }
                                )
                            }
                        }
                    }
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column(
                            horizontalAlignment = Alignment.CenterHorizontally,
                            verticalArrangement = Arrangement.Center,
                            modifier = Modifier
                                .width(70.dp)
                                .height(68.dp)
                                .clip(RoundedCornerShape(8.dp))
                                .background(GodotHudColors.CharcoalElevated)
                                .border(1.dp, GodotHudColors.BorderGlow, RoundedCornerShape(8.dp))
                                .clickable(onClick = onPickGltf)
                                .padding(4.dp)
                        ) {
                            Icon(Icons.Default.Add, contentDescription = null, tint = GodotHudColors.CyanGlow, modifier = Modifier.size(20.dp))
                            Text("Import", color = GodotHudColors.CyanGlow, fontSize = 10.sp, fontWeight = FontWeight.SemiBold)
                            Text(".GLB/.GLTF", color = GodotHudColors.TextMuted, fontSize = 8.sp)
                        }
                        if (filteredPalette.isEmpty()) {
                            Text(
                                text = if (assetFilterTab == AssetLibraryFilter.FAVORITES) {
                                    "Tap ★ on any asset card to add Favorites"
                                } else "No custom .GLB models imported yet",
                                color = GodotHudColors.TextMuted,
                                fontSize = 10.sp,
                                modifier = Modifier.padding(horizontal = 8.dp)
                            )
                        }
                        filteredPalette.forEach { item ->
                            AssetThumbnailCard(
                                item = item,
                                selected = activePlacementAsset == item.assetId && toolMode == MapToolMode.PLACE,
                                isFavorite = favoriteAssetIds.contains(item.assetId),
                                onClick = { onSelectPlacementAsset(item.assetId) },
                                onToggleFavorite = { onToggleFavoriteAsset(item.assetId) }
                            )
                        }
                    }
                }
            }

            // Expandable Ocean Water Plane & Coastal Level Control Bar
            if (showWaterBar) {
                HorizontalDivider(color = GodotHudColors.BorderSubtle)
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    FilterChip(
                        selected = waterEnabled,
                        onClick = onToggleWaterEnabled,
                        label = { Text(if (waterEnabled) "Ocean ON" else "Ocean OFF", fontSize = 10.sp) },
                        modifier = Modifier.height(26.dp)
                    )
                    Text(
                        text = "Level ${"%.1f".format(waterLevelMeters)}m",
                        color = GodotHudColors.CyanGlow,
                        fontSize = 10.sp,
                        modifier = Modifier.width(66.dp)
                    )
                    Slider(
                        value = waterLevelMeters,
                        onValueChange = onWaterLevelChange,
                        valueRange = -25f..120f,
                        enabled = waterEnabled,
                        modifier = Modifier.weight(1f).height(24.dp)
                    )
                }
            }
        }
    }
}

@Composable
private fun AssetThumbnailCard(
    item: AssetPaletteItem,
    selected: Boolean,
    isFavorite: Boolean,
    onClick: () -> Unit,
    onToggleFavorite: () -> Unit
) {
    val thumb by produceState<ImageBitmap?>(initialValue = null, key1 = item.assetId) {
        value = withContext(Dispatchers.Default) {
            AssetThumbnailGenerator.getOrCreateThumbnail(item.assetId)
        }
    }

    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        modifier = Modifier
            .width(74.dp)
            .height(68.dp)
            .clip(RoundedCornerShape(8.dp))
            .background(if (selected) GodotHudColors.CyanGlow.copy(alpha = 0.18f) else GodotHudColors.CharcoalSurface)
            .border(
                width = if (selected) 1.5.dp else 1.dp,
                color = if (selected) GodotHudColors.CyanGlow else GodotHudColors.BorderSubtle,
                shape = RoundedCornerShape(8.dp)
            )
            .clickable(onClick = onClick)
            .padding(4.dp)
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f)
                .clip(RoundedCornerShape(6.dp))
                .background(Color(0xFF141820))
        ) {
            val bmp = thumb
            if (bmp != null) {
                Image(
                    bitmap = bmp,
                    contentDescription = item.displayName,
                    contentScale = ContentScale.Crop,
                    modifier = Modifier.fillMaxSize()
                )
            } else {
                Text(
                    text = item.displayName.take(2).uppercase(),
                    color = GodotHudColors.TextMuted,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold,
                    modifier = Modifier.align(Alignment.Center)
                )
            }
            Box(
                contentAlignment = Alignment.Center,
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .size(18.dp)
                    .clip(CircleShape)
                    .background(Color(0xAA0D1015))
                    .clickable(onClick = onToggleFavorite)
            ) {
                Text(
                    text = if (isFavorite) "★" else "☆",
                    color = if (isFavorite) GodotHudColors.WarningAmber else GodotHudColors.TextMuted,
                    fontSize = 11.sp
                )
            }
        }
        Spacer(Modifier.height(2.dp))
        Text(
            text = item.displayName,
            color = if (selected) GodotHudColors.CyanGlow else GodotHudColors.TextPrimary,
            fontSize = 9.sp,
            fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis
        )
    }
}

@Composable
private fun VirtualWalkJoystick(
    sprintEnabled: Boolean,
    onMoveInput: (strafeX: Float, forwardY: Float) -> Unit,
    modifier: Modifier = Modifier
) {
    var knobOffset by remember { mutableStateOf(Offset.Zero) }
    var padRadiusPx by remember { mutableFloatStateOf(120f) }
    val currentMove by rememberUpdatedState(onMoveInput)

    LaunchedEffect(Unit) {
        while (isActive) {
            val mag = hypot(knobOffset.x, knobOffset.y)
            if (mag > 4f) {
                val maxR = padRadiusPx.coerceAtLeast(24f)
                val sx = (knobOffset.x / maxR).coerceIn(-1f, 1f)
                val fy = (-knobOffset.y / maxR).coerceIn(-1f, 1f)
                currentMove(sx, fy)
            }
            delay(25)
        }
    }

    Box(
        contentAlignment = Alignment.Center,
        modifier = modifier
            .size(116.dp)
            .clip(CircleShape)
            .background(Color(0x8812151C))
            .border(1.5.dp, if (sprintEnabled) GodotHudColors.WarningAmber else GodotHudColors.CyanGlow.copy(alpha = 0.72f), CircleShape)
            .onSizeChanged { padRadiusPx = (it.width * 0.36f).coerceAtLeast(24f) }
            .pointerInput(Unit) {
                detectDragGestures(
                    onDragStart = { start ->
                        val c = Offset(size.width * 0.5f, size.height * 0.5f)
                        val d = start - c
                        val maxR = size.width * 0.36f
                        val l = hypot(d.x, d.y)
                        knobOffset = if (l > maxR && l > 1f) d * (maxR / l) else d
                    },
                    onDragEnd = { knobOffset = Offset.Zero },
                    onDragCancel = { knobOffset = Offset.Zero }
                ) { change, dragAmount ->
                    change.consume()
                    val next = knobOffset + dragAmount
                    val maxR = size.width * 0.36f
                    val l = hypot(next.x, next.y)
                    knobOffset = if (l > maxR && l > 1f) next * (maxR / l) else next
                }
            }
    ) {
        Canvas(modifier = Modifier.fillMaxSize()) {
            val c = Offset(size.width * 0.5f, size.height * 0.5f)
            drawCircle(
                color = Color.White.copy(alpha = 0.14f),
                radius = size.minDimension * 0.38f,
                center = c,
                style = Stroke(width = 2f)
            )
            drawCircle(
                color = if (sprintEnabled) GodotHudColors.WarningAmber else GodotHudColors.CyanGlow,
                radius = 18.dp.toPx(),
                center = c + knobOffset
            )
        }
    }
}

@Composable
private fun BrushSlidersRow(
    sizeMeters: Float,
    strength: Float,
    onSizeChange: (Float) -> Unit,
    onStrengthChange: (Float) -> Unit
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        Row(modifier = Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
            Text("Size ${sizeMeters.toInt()}m", color = GodotHudColors.TextPrimary, fontSize = 10.sp, modifier = Modifier.width(58.dp))
            Slider(
                value = sizeMeters,
                onValueChange = onSizeChange,
                valueRange = 4f..160f,
                modifier = Modifier.weight(1f).height(24.dp)
            )
        }
        Row(modifier = Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
            Text("Str ${(strength * 100).toInt()}%", color = GodotHudColors.TextPrimary, fontSize = 10.sp, modifier = Modifier.width(52.dp))
            Slider(
                value = strength,
                onValueChange = onStrengthChange,
                valueRange = 0.05f..1.0f,
                modifier = Modifier.weight(1f).height(24.dp)
            )
        }
    }
}

private fun queryDisplayName(context: Context, uri: Uri): String? {
    return try {
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
            if (cursor.moveToFirst()) {
                val idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                if (idx >= 0) cursor.getString(idx) else null
            } else null
        }
    } catch (_: Throwable) {
        null
    }
}
