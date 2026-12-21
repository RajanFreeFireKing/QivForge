package io.qivora.qivforge.mapeditor

import android.app.ActivityManager
import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.text.font.FontWeight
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

enum class MapTopMode(val label: String) {
    CAM("Cam"),
    SCULPT("Sculpt"),
    PAINT("Paint"),
    PROPS("Props")
}

enum class MapSculptBrush(val nativeId: Int, val label: String) {
    RAISE(0, "Raise"),
    LOWER(1, "Lower"),
    SMOOTH(2, "Smooth"),
    FLATTEN(3, "Flatten")
}

enum class MapPropSubTool(val nativeMode: Int, val label: String) {
    PLACE(3, "Tap Place"),
    SELECT(4, "Select"),
    MOVE(5, "Move"),
    ROTATE(6, "Rotate"),
    SCALE(7, "Scale")
}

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

    var topMode by remember { mutableStateOf(MapTopMode.CAM) }
    var sculptBrush by remember { mutableStateOf(MapSculptBrush.RAISE) }
    var propSubTool by remember { mutableStateOf(MapPropSubTool.PLACE) }
    var brushSizeMeters by remember { mutableFloatStateOf(35.0f) }
    var brushStrength by remember { mutableFloatStateOf(0.55f) }
    var brushFalloff by remember { mutableIntStateOf(0) } // 0=Smooth, 1=Linear, 2=Sharp
    var selectedSplatLayer by remember { mutableIntStateOf(0) } // 0=Grass, 1=Sand, 2=Rock, 3=Road

    var lowPolyPreview by remember { mutableStateOf(isLowRamDevice) }
    var lowRamSafeMode by remember { mutableStateOf(isLowRamDevice) }
    var cameraLockDuringPaint by remember { mutableStateOf(true) }

    var isDirty by remember { mutableStateOf(false) }
    var canUndo by remember { mutableStateOf(false) }
    var canRedo by remember { mutableStateOf(false) }
    var autoSaveLabel by remember { mutableStateOf("Ready") }
    var isBusy by remember { mutableStateOf(false) }
    var busyMessage by remember { mutableStateOf("") }

    var worldSizeMeters by remember { mutableFloatStateOf(2450.0f) }
    var minHeightMeters by remember { mutableFloatStateOf(-20.0f) }
    var maxHeightMeters by remember { mutableFloatStateOf(200.0f) }

    var stats by remember { mutableStateOf(NativeBridge.MapStats()) }
    var propsList by remember { mutableStateOf<List<MapPropUiItem>>(emptyList()) }
    var selectedPropId by remember { mutableIntStateOf(0) }
    var activePlacementAsset by remember { mutableStateOf("house") }
    var customAssets by remember { mutableStateOf<List<CustomModelEntry>>(emptyList()) }
    var showBottomDock by remember { mutableStateOf(true) }
    var showInspector by remember { mutableStateOf(true) }

    // Modals
    var showHeightmapModal by remember { mutableStateOf(false) }
    var showJsonModal by remember { mutableStateOf(false) }
    var showExportModal by remember { mutableStateOf(false) }
    var showRecoveryDialog by remember { mutableStateOf(false) }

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
        selectedPropId = NativeBridge.mapGetSelectedPropId()
        propsList = MapLayoutSerializer.parsePropsJson(NativeBridge.mapGetPropsJson())
    }

    fun applyNativeToolAndBrush() {
        val nativeMode = when (topMode) {
            MapTopMode.CAM -> 0
            MapTopMode.SCULPT -> 1
            MapTopMode.PAINT -> 2
            MapTopMode.PROPS -> propSubTool.nativeMode
        }
        NativeBridge.mapSetToolMode(nativeMode)
        val nativeSculpt = if (topMode == MapTopMode.PAINT) 7 else sculptBrush.nativeId
        NativeBridge.mapSetBrush(nativeSculpt, brushSizeMeters, brushStrength, brushFalloff, selectedSplatLayer)
        NativeBridge.mapSetPerfSettings(
            lowPoly = lowPolyPreview,
            lowRam = lowRamSafeMode,
            cameraLock = cameraLockDuringPaint,
            targetFps = if (lowRamSafeMode) 30 else 60
        )
    }

    // Initialize Map Editor Native Runtime on first enter
    LaunchedEffect(Unit) {
        NativeBridge.mapInitDefault()
        applyNativeToolAndBrush()
        syncStateFromNative()
        if (MapLayoutSerializer.hasAutoSave(workspaceDir)) {
            showRecoveryDialog = true
        }
    }

    LaunchedEffect(topMode, sculptBrush, propSubTool, brushSizeMeters, brushStrength, brushFalloff, selectedSplatLayer, lowPolyPreview, lowRamSafeMode, cameraLockDuringPaint) {
        applyNativeToolAndBrush()
    }

    // Stats & Periodic Auto-Save Loop (15s)
    LaunchedEffect(Unit) {
        var ticks = 0
        while (isActive) {
            stats = NativeBridge.mapGetStats()
            delay(250)
            ticks++
            if (ticks % 60 == 0 && isDirty && !isBusy) {
                val ok = withContext(Dispatchers.IO) {
                    MapLayoutSerializer.saveAutoSave(
                        workspaceDir = workspaceDir,
                        lowPolyPreview = lowPolyPreview,
                        lowRamSafeMode = lowRamSafeMode,
                        cameraLock = cameraLockDuringPaint,
                        customModels = customAssets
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
                        customModels = customAssets
                    )
                }
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
    }

    // -------------------------------------------------------------------------
    // Android SAF Launchers (Heightmap PNG, GLB/GLTF, JSON Save/Load, Mesh Export)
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
                        pendingImportMaxH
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
                    withContext(Dispatchers.IO) {
                        val cachedName = "$assetId.${if (isGlb) "glb" else "gltf"}"
                        File(File(workspaceDir, "assets"), cachedName).writeBytes(bytes)
                        MapLayoutSerializer.uploadDecodedModelTextures(assetId, lowRamSafeMode)
                        val newEntry = CustomModelEntry(assetId, cleanName, isGlb, cachedName)
                        customAssets = customAssets + newEntry
                    }
                    activePlacementAsset = assetId
                    NativeBridge.mapSetActivePlacementAsset(assetId)
                    topMode = MapTopMode.PROPS
                    propSubTool = MapPropSubTool.PLACE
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
                    splatRes = if (lowRamSafeMode) 128 else 256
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
            busyMessage = "Streaming terrain .${pendingExportFormat.uppercase()} mesh..."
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

    // -------------------------------------------------------------------------
    // Main UI Scaffold
    // -------------------------------------------------------------------------
    val selectedProp = remember(propsList, selectedPropId) {
        propsList.firstOrNull { it.id == selectedPropId }
    }

    Scaffold(
        topBar = {
            Surface(
                color = theme.panel,
                modifier = Modifier
                    .fillMaxWidth()
                    .height(48.dp)
                    .border(1.dp, theme.outline)
            ) {
                Row(
                    modifier = Modifier
                        .fillMaxSize()
                        .horizontalScroll(rememberScrollState())
                        .padding(horizontal = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    IconButton(onClick = onOpenHub, modifier = Modifier.size(34.dp)) {
                        Icon(Icons.Default.Apps, contentDescription = "Project Hub", tint = theme.onSurface)
                    }

                    Text("Map Editor", color = theme.onSurface, fontWeight = FontWeight.Bold, fontSize = 14.sp)
                    if (isDirty) {
                        Box(
                            modifier = Modifier
                                .size(7.dp)
                                .clip(CircleShape)
                                .background(theme.warning)
                        )
                    }

                    IconButton(
                        onClick = {
                            if (NativeBridge.mapUndo()) {
                                isDirty = true
                                syncStateFromNative()
                            }
                        },
                        enabled = canUndo,
                        modifier = Modifier.size(30.dp)
                    ) {
                        Icon(Icons.Default.Undo, contentDescription = "Undo", tint = if (canUndo) theme.onSurface else theme.outline)
                    }

                    IconButton(
                        onClick = {
                            if (NativeBridge.mapRedo()) {
                                isDirty = true
                                syncStateFromNative()
                            }
                        },
                        enabled = canRedo,
                        modifier = Modifier.size(30.dp)
                    ) {
                        Icon(Icons.Default.Redo, contentDescription = "Redo", tint = if (canRedo) theme.onSurface else theme.outline)
                    }

                    // 4 Primary Modes
                    Row(
                        modifier = Modifier
                            .background(theme.panelAlt, RoundedCornerShape(8.dp))
                            .padding(2.dp),
                        horizontalArrangement = Arrangement.spacedBy(2.dp)
                    ) {
                        MapTopMode.entries.forEach { m ->
                            val active = topMode == m
                            Surface(
                                color = if (active) theme.primary else Color.Transparent,
                                shape = RoundedCornerShape(6.dp),
                                modifier = Modifier.clickable { topMode = m }
                            ) {
                                Text(
                                    text = m.label,
                                    color = if (active) theme.onPrimary else theme.onSurfaceMuted,
                                    fontSize = 12.sp,
                                    fontWeight = if (active) FontWeight.Bold else FontWeight.Normal,
                                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp)
                                )
                            }
                        }
                    }

                    // Low-Poly Preview Toggle
                    FilterChip(
                        selected = lowPolyPreview,
                        onClick = { lowPolyPreview = !lowPolyPreview },
                        label = { Text("Low-Poly", fontSize = 11.sp) },
                        modifier = Modifier.height(30.dp)
                    )

                    // Low-RAM Safe Toggle
                    FilterChip(
                        selected = lowRamSafeMode,
                        onClick = {
                            lowRamSafeMode = !lowRamSafeMode
                            Toast.makeText(
                                context,
                                if (lowRamSafeMode) "Safe RAM Mode ON (30fps / light textures)" else "Standard Quality Mode",
                                Toast.LENGTH_SHORT
                            ).show()
                        },
                        label = { Text("Safe RAM", fontSize = 11.sp) },
                        modifier = Modifier.height(30.dp)
                    )

                    // Heightmap 23399.png / PNG Import
                    FilledTonalButton(
                        onClick = { showHeightmapModal = true },
                        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
                        modifier = Modifier.height(30.dp)
                    ) {
                        Icon(Icons.Default.Landscape, contentDescription = null, modifier = Modifier.size(15.dp))
                        Spacer(Modifier.width(4.dp))
                        Text("23399.png", fontSize = 11.sp)
                    }

                    // JSON Save/Load
                    FilledTonalButton(
                        onClick = { showJsonModal = true },
                        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
                        modifier = Modifier.height(30.dp)
                    ) {
                        Icon(Icons.Default.Save, contentDescription = null, modifier = Modifier.size(15.dp))
                        Spacer(Modifier.width(4.dp))
                        Text("JSON", fontSize = 11.sp)
                    }

                    // Export .GLB / .OBJ
                    Button(
                        onClick = { showExportModal = true },
                        colors = ButtonDefaults.buttonColors(containerColor = theme.accent),
                        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
                        modifier = Modifier.height(30.dp)
                    ) {
                        Icon(Icons.Default.Download, contentDescription = null, tint = Color.Black, modifier = Modifier.size(15.dp))
                        Spacer(Modifier.width(4.dp))
                        Text("Export", color = Color.Black, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                    }

                    IconButton(onClick = onOpenSettings, modifier = Modifier.size(30.dp)) {
                        Icon(Icons.Default.Settings, contentDescription = "Settings", tint = theme.onSurfaceMuted)
                    }
                }
            }
        },
        containerColor = theme.surface
    ) { padding ->
        Box(
            modifier = Modifier
                .fillMaxSize()
                .padding(padding)
        ) {
            // 1. Live OpenGL ES 3.0 3D Map Viewport
            MapGlViewport(
                lowRamSafeMode = lowRamSafeMode,
                onInteractionFinished = {
                    isDirty = true
                    syncStateFromNative()
                },
                modifier = Modifier.fillMaxSize()
            )

            // 2. Top-Left Stats Overlay
            Column(
                modifier = Modifier
                    .align(Alignment.TopStart)
                    .padding(10.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                StatsBadge(
                    stats = EngineStats(
                        fps = stats.fps,
                        frameMs = stats.frameMs,
                        drawCalls = stats.drawCalls,
                        triangles = stats.triangleCount
                    )
                )

                Surface(
                    color = Color(0xBF121418),
                    shape = RoundedCornerShape(6.dp),
                    modifier = Modifier.border(1.dp, theme.outline.copy(alpha = 0.4f), RoundedCornerShape(6.dp))
                ) {
                    Text(
                        text = "${worldSizeMeters.toInt()}m² · ${stats.loadedChunks} Chunks · ${stats.propCount} Props · $autoSaveLabel",
                        color = theme.onSurfaceMuted,
                        fontSize = 10.sp,
                        modifier = Modifier.padding(horizontal = 8.dp, vertical = 4.dp)
                    )
                }
            }

            // 3. Top-Right Quick Viewport Controls (Center Cam + Toggle Dock + Toggle Inspector)
            Row(
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .padding(10.dp),
                horizontalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                if (topMode == MapTopMode.SCULPT || topMode == MapTopMode.PAINT) {
                    FilterChip(
                        selected = cameraLockDuringPaint,
                        onClick = { cameraLockDuringPaint = !cameraLockDuringPaint },
                        label = { Text(if (cameraLockDuringPaint) "1F Brush" else "1F Orbit", fontSize = 11.sp) }
                    )
                }
                FilledTonalIconButton(
                    onClick = { NativeBridge.mapFocusCenter() },
                    modifier = Modifier.size(34.dp)
                ) {
                    Icon(Icons.Default.MyLocation, contentDescription = "Center Camera", modifier = Modifier.size(18.dp))
                }
                FilledTonalIconButton(
                    onClick = { showBottomDock = !showBottomDock },
                    modifier = Modifier.size(34.dp)
                ) {
                    Icon(
                        if (showBottomDock) Icons.Default.KeyboardArrowDown else Icons.Default.KeyboardArrowUp,
                        contentDescription = "Toggle Tools",
                        modifier = Modifier.size(18.dp)
                    )
                }
                if (selectedProp != null) {
                    FilledTonalIconButton(
                        onClick = { showInspector = !showInspector },
                        modifier = Modifier.size(34.dp)
                    ) {
                        Icon(Icons.Default.Tune, contentDescription = "Inspector", modifier = Modifier.size(18.dp))
                    }
                }
            }

            // 4. Right Floating Selected Prop & Animation Preview Panel
            if (selectedProp != null && showInspector) {
                SelectedPropInspectorCard(
                    prop = selectedProp,
                    theme = theme,
                    onClose = { showInspector = false },
                    onSnapToGround = {
                        if (NativeBridge.mapSnapSelectedPropToTerrain()) {
                            isDirty = true
                            syncStateFromNative()
                        }
                    },
                    onTransformUpdate = { px, py, pz, rx, ry, rz, sx, sy, sz ->
                        NativeBridge.mapUpdateSelectedPropTransform(px, py, pz, rx, ry, rz, sx, sy, sz)
                        isDirty = true
                        syncStateFromNative()
                    },
                    onAnimChange = { animIdx, playing, loop, resetTime ->
                        NativeBridge.mapSetSelectedPropAnim(
                            animIdx = animIdx,
                            playing = playing,
                            loop = loop,
                            timeSec = if (resetTime) 0.0f else -1.0f
                        )
                        isDirty = true
                        syncStateFromNative()
                    },
                    onDelete = {
                        if (NativeBridge.mapDeleteSelectedProp()) {
                            isDirty = true
                            syncStateFromNative()
                        }
                    },
                    modifier = Modifier
                        .align(Alignment.CenterEnd)
                        .padding(end = 10.dp, top = 46.dp, bottom = if (showBottomDock) 126.dp else 12.dp)
                )
            }

            // 5. Bottom Context-Sensitive Tool Dock
            if (showBottomDock) {
                Surface(
                    color = Color(0xEB151820),
                    shape = RoundedCornerShape(topStart = 14.dp, topEnd = 14.dp),
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .border(1.dp, theme.outline.copy(alpha = 0.7f), RoundedCornerShape(topStart = 14.dp, topEnd = 14.dp))
                ) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 12.dp, vertical = 8.dp),
                        verticalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        when (topMode) {
                            MapTopMode.CAM -> {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.SpaceBetween
                                ) {
                                    Text(
                                        text = "1-finger drag: Orbit · 2-finger pinch/drag: Zoom & Pan · Tap prop to inspect/animate",
                                        color = theme.onSurfaceMuted,
                                        fontSize = 11.sp,
                                        modifier = Modifier.weight(1f)
                                    )
                                    Spacer(Modifier.width(8.dp))
                                    OutlinedButton(
                                        onClick = { NativeBridge.mapFocusCenter() },
                                        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 2.dp),
                                        modifier = Modifier.height(30.dp)
                                    ) {
                                        Text("Center Map", fontSize = 11.sp)
                                    }
                                }
                            }

                            MapTopMode.SCULPT -> {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .horizontalScroll(rememberScrollState()),
                                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    MapSculptBrush.entries.forEach { b ->
                                        FilterChip(
                                            selected = sculptBrush == b,
                                            onClick = { sculptBrush = b },
                                            label = { Text(b.label, fontSize = 11.sp) },
                                            modifier = Modifier.height(28.dp)
                                        )
                                    }
                                    Spacer(Modifier.width(4.dp))
                                    listOf(0 to "Smooth", 1 to "Linear", 2 to "Sharp").forEach { (id, lbl) ->
                                        FilterChip(
                                            selected = brushFalloff == id,
                                            onClick = { brushFalloff = id },
                                            label = { Text(lbl, fontSize = 10.sp) },
                                            modifier = Modifier.height(28.dp)
                                        )
                                    }
                                }
                                BrushSlidersRow(
                                    sizeMeters = brushSizeMeters,
                                    strength = brushStrength,
                                    theme = theme,
                                    onSizeChange = { brushSizeMeters = it },
                                    onStrengthChange = { brushStrength = it }
                                )
                            }

                            MapTopMode.PAINT -> {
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
                                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Text("Splat:", color = theme.onSurfaceMuted, fontSize = 11.sp)
                                    layers.forEach { (idx, label, col) ->
                                        val sel = selectedSplatLayer == idx
                                        Row(
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                                            modifier = Modifier
                                                .clip(RoundedCornerShape(16.dp))
                                                .background(if (sel) theme.primary.copy(alpha = 0.25f) else theme.panelAlt)
                                                .border(
                                                    1.5.dp,
                                                    if (sel) theme.primary else theme.outline,
                                                    RoundedCornerShape(16.dp)
                                                )
                                                .clickable { selectedSplatLayer = idx }
                                                .padding(horizontal = 10.dp, vertical = 4.dp)
                                        ) {
                                            Box(
                                                modifier = Modifier
                                                    .size(14.dp)
                                                    .clip(CircleShape)
                                                    .background(col)
                                            )
                                            Text(label, color = theme.onSurface, fontSize = 11.sp, fontWeight = if (sel) FontWeight.Bold else FontWeight.Normal)
                                        }
                                    }
                                }
                                BrushSlidersRow(
                                    sizeMeters = brushSizeMeters,
                                    strength = brushStrength,
                                    theme = theme,
                                    onSizeChange = { brushSizeMeters = it },
                                    onStrengthChange = { brushStrength = it }
                                )
                            }

                            MapTopMode.PROPS -> {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .horizontalScroll(rememberScrollState()),
                                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    MapPropSubTool.entries.forEach { st ->
                                        FilterChip(
                                            selected = propSubTool == st,
                                            onClick = { propSubTool = st },
                                            label = { Text(st.label, fontSize = 11.sp) },
                                            modifier = Modifier.height(28.dp)
                                        )
                                    }
                                    if (selectedProp != null) {
                                        FilledTonalButton(
                                            onClick = {
                                                if (NativeBridge.mapDeleteSelectedProp()) {
                                                    isDirty = true
                                                    syncStateFromNative()
                                                }
                                            },
                                            colors = ButtonDefaults.filledTonalButtonColors(
                                                containerColor = theme.error.copy(alpha = 0.2f),
                                                contentColor = theme.error
                                            ),
                                            contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
                                            modifier = Modifier.height(28.dp)
                                        ) {
                                            Icon(Icons.Default.Delete, contentDescription = null, modifier = Modifier.size(14.dp))
                                            Spacer(Modifier.width(4.dp))
                                            Text("Delete", fontSize = 11.sp)
                                        }
                                    }
                                }

                                val allPaletteItems = buildList {
                                    add("house" to "House")
                                    add("tree" to "Tree")
                                    add("grass" to "Grass")
                                    add("rock" to "Rock")
                                    add("character" to "Character (Anim)")
                                    customAssets.forEach { add(it.assetId to it.displayName) }
                                }
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .horizontalScroll(rememberScrollState()),
                                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    FilledTonalButton(
                                        onClick = { pickGltfLauncher.launch(arrayOf("*/*")) },
                                        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
                                        modifier = Modifier.height(30.dp)
                                    ) {
                                        Icon(Icons.Default.Add, contentDescription = null, modifier = Modifier.size(15.dp))
                                        Spacer(Modifier.width(4.dp))
                                        Text("Import .GLB/.GLTF", fontSize = 11.sp)
                                    }
                                    allPaletteItems.forEach { (id, title) ->
                                        val isAssetSelected = activePlacementAsset == id
                                        FilterChip(
                                            selected = isAssetSelected,
                                            onClick = {
                                                activePlacementAsset = id
                                                NativeBridge.mapSetActivePlacementAsset(id)
                                                propSubTool = MapPropSubTool.PLACE
                                            },
                                            label = { Text(title, fontSize = 11.sp) },
                                            modifier = Modifier.height(30.dp)
                                        )
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 6. Loading / Exporting Non-Blocking Progress Overlay
            if (isBusy) {
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(Color.Black.copy(alpha = 0.65f))
                        .clickable(enabled = false) {},
                    contentAlignment = Alignment.Center
                ) {
                    Surface(
                        color = theme.panel,
                        shape = RoundedCornerShape(12.dp),
                        modifier = Modifier.border(1.dp, theme.outline, RoundedCornerShape(12.dp))
                    ) {
                        Row(
                            modifier = Modifier.padding(20.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(14.dp)
                        ) {
                            CircularProgressIndicator(color = theme.primary, modifier = Modifier.size(28.dp))
                            Text(busyMessage, color = theme.onSurface, fontSize = 13.sp)
                        }
                    }
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // Dialogs
    // -------------------------------------------------------------------------
    if (showHeightmapModal) {
        HeightmapImportDialog(
            theme = theme,
            currentWorldSize = worldSizeMeters,
            currentMinHeight = minHeightMeters,
            currentMaxHeight = maxHeightMeters,
            onPickPng = { ws, minH, maxH ->
                pendingImportWorldSize = ws
                pendingImportMinH = minH
                pendingImportMaxH = maxH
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
                        workspaceDir, lowPolyPreview, lowRamSafeMode, cameraLockDuringPaint, customAssets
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
                exportMeshLauncher.launch("qivforge_terrain_${worldSizeMeters.toInt()}m.$fmt")
            },
            onDismiss = { showExportModal = false }
        )
    }

    if (showRecoveryDialog) {
        AlertDialog(
            onDismissRequest = { showRecoveryDialog = false },
            containerColor = theme.panel,
            title = { Text("Recover Auto-Saved Map?", color = theme.onSurface, fontWeight = FontWeight.Bold) },
            text = {
                Text(
                    "An auto-saved map layout was found on this device. Would you like to restore it or start with a fresh 2450m sample map?",
                    color = theme.onSurfaceMuted,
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
                    colors = ButtonDefaults.buttonColors(containerColor = theme.primary)
                ) {
                    Text("Recover Map", color = theme.onPrimary)
                }
            },
            dismissButton = {
                TextButton(
                    onClick = {
                        MapLayoutSerializer.clearAutoSave(workspaceDir)
                        showRecoveryDialog = false
                    }
                ) {
                    Text("Start Fresh", color = theme.error)
                }
            }
        )
    }
}

@Composable
private fun BrushSlidersRow(
    sizeMeters: Float,
    strength: Float,
    theme: io.qivora.qivforge.theme.ThemeTokens,
    onSizeChange: (Float) -> Unit,
    onStrengthChange: (Float) -> Unit
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        Row(modifier = Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
            Text("Size ${sizeMeters.toInt()}m", color = theme.onSurface, fontSize = 11.sp, modifier = Modifier.width(62.dp))
            Slider(
                value = sizeMeters,
                onValueChange = onSizeChange,
                valueRange = 4f..160f,
                modifier = Modifier.weight(1f).height(26.dp)
            )
        }
        Row(modifier = Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
            Text("Str ${(strength * 100).toInt()}%", color = theme.onSurface, fontSize = 11.sp, modifier = Modifier.width(56.dp))
            Slider(
                value = strength,
                onValueChange = onStrengthChange,
                valueRange = 0.05f..1.0f,
                modifier = Modifier.weight(1f).height(26.dp)
            )
        }
    }
}

@Composable
private fun SelectedPropInspectorCard(
    prop: MapPropUiItem,
    theme: io.qivora.qivforge.theme.ThemeTokens,
    onClose: () -> Unit,
    onSnapToGround: () -> Unit,
    onTransformUpdate: (Float, Float, Float, Float, Float, Float, Float, Float, Float) -> Unit,
    onAnimChange: (animIdx: Int, playing: Boolean, loop: Boolean, resetTime: Boolean) -> Unit,
    onDelete: () -> Unit,
    modifier: Modifier = Modifier
) {
    val animCount = remember(prop.assetId) { NativeBridge.mapGetModelAnimCount(prop.assetId) }
    val animNames = remember(prop.assetId, animCount) {
        (0 until animCount).map { idx ->
            NativeBridge.mapGetModelAnimName(prop.assetId, idx).ifBlank { "Clip $idx" }
        }
    }

    Surface(
        color = Color(0xEC161A22),
        shape = RoundedCornerShape(12.dp),
        modifier = modifier
            .width(235.dp)
            .border(1.dp, theme.outline, RoundedCornerShape(12.dp))
    ) {
        Column(
            modifier = Modifier
                .padding(10.dp)
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(prop.name, color = theme.onSurface, fontWeight = FontWeight.Bold, fontSize = 13.sp, maxLines = 1)
                    Text(
                        "X: ${prop.posX.toInt()}m · Z: ${prop.posZ.toInt()}m",
                        color = theme.accent,
                        fontSize = 10.sp
                    )
                }
                IconButton(onClick = onClose, modifier = Modifier.size(24.dp)) {
                    Icon(Icons.Default.Close, contentDescription = "Close", tint = theme.onSurfaceMuted, modifier = Modifier.size(16.dp))
                }
            }

            // Ground Snap + Y Offset
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(6.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                OutlinedButton(
                    onClick = onSnapToGround,
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 2.dp),
                    modifier = Modifier.weight(1f).height(28.dp)
                ) {
                    Text("Snap Ground", fontSize = 10.sp)
                }
                OutlinedButton(
                    onClick = {
                        onTransformUpdate(prop.posX, prop.posY - 0.5f, prop.posZ, prop.rotX, prop.rotY, prop.rotZ, prop.scaleX, prop.scaleY, prop.scaleZ)
                    },
                    contentPadding = PaddingValues(horizontal = 6.dp, vertical = 0.dp),
                    modifier = Modifier.height(28.dp)
                ) { Text("Y-", fontSize = 10.sp) }
                OutlinedButton(
                    onClick = {
                        onTransformUpdate(prop.posX, prop.posY + 0.5f, prop.posZ, prop.rotX, prop.rotY, prop.rotZ, prop.scaleX, prop.scaleY, prop.scaleZ)
                    },
                    contentPadding = PaddingValues(horizontal = 6.dp, vertical = 0.dp),
                    modifier = Modifier.height(28.dp)
                ) { Text("Y+", fontSize = 10.sp) }
            }

            // Rotation Y Slider
            Column {
                Text("Rotate Y: ${prop.rotY.toInt()}°", color = theme.onSurfaceMuted, fontSize = 11.sp)
                Slider(
                    value = prop.rotY.coerceIn(0f, 360f),
                    onValueChange = { ry ->
                        onTransformUpdate(prop.posX, prop.posY, prop.posZ, prop.rotX, ry, prop.rotZ, prop.scaleX, prop.scaleY, prop.scaleZ)
                    },
                    valueRange = 0f..360f,
                    modifier = Modifier.height(26.dp)
                )
            }

            // Uniform Scale Slider
            Column {
                Text("Scale: ${"%.2f".format(prop.scaleX)}x", color = theme.onSurfaceMuted, fontSize = 11.sp)
                Slider(
                    value = prop.scaleX.coerceIn(0.2f, 8.0f),
                    onValueChange = { sc ->
                        onTransformUpdate(prop.posX, prop.posY, prop.posZ, prop.rotX, prop.rotY, prop.rotZ, sc, sc, sc)
                    },
                    valueRange = 0.2f..8.0f,
                    modifier = Modifier.height(26.dp)
                )
            }

            // Embedded Animation Preview Controls
            if (animCount > 0) {
                HorizontalDivider(color = theme.outline)
                Text("Animation Preview ($animCount)", color = theme.accent, fontWeight = FontWeight.SemiBold, fontSize = 11.sp)

                Row(
                    modifier = Modifier.horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    animNames.forEachIndexed { idx, clipName ->
                        FilterChip(
                            selected = prop.animIndex == idx,
                            onClick = { onAnimChange(idx, prop.animPlaying, prop.animLoop, true) },
                            label = { Text(clipName, fontSize = 10.sp) },
                            modifier = Modifier.height(26.dp)
                        )
                    }
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Button(
                        onClick = { onAnimChange(prop.animIndex, !prop.animPlaying, prop.animLoop, false) },
                        colors = ButtonDefaults.buttonColors(
                            containerColor = if (prop.animPlaying) theme.warning else theme.success
                        ),
                        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 2.dp),
                        modifier = Modifier.weight(1f).height(30.dp)
                    ) {
                        Icon(
                            if (prop.animPlaying) Icons.Default.Pause else Icons.Default.PlayArrow,
                            contentDescription = null,
                            tint = Color.Black,
                            modifier = Modifier.size(15.dp)
                        )
                        Spacer(Modifier.width(4.dp))
                        Text(if (prop.animPlaying) "Pause" else "Play", color = Color.Black, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                    }

                    IconButton(
                        onClick = { onAnimChange(prop.animIndex, prop.animPlaying, prop.animLoop, true) },
                        modifier = Modifier.size(28.dp)
                    ) {
                        Icon(Icons.Default.Replay, contentDescription = "Reset Anim", tint = theme.onSurface, modifier = Modifier.size(16.dp))
                    }

                    FilterChip(
                        selected = prop.animLoop,
                        onClick = { onAnimChange(prop.animIndex, prop.animPlaying, !prop.animLoop, false) },
                        label = { Text("Loop", fontSize = 10.sp) },
                        modifier = Modifier.height(26.dp)
                    )
                }
            }

            OutlinedButton(
                onClick = onDelete,
                colors = ButtonDefaults.outlinedButtonColors(contentColor = theme.error),
                contentPadding = PaddingValues(horizontal = 10.dp, vertical = 2.dp),
                modifier = Modifier.fillMaxWidth().height(30.dp)
            ) {
                Icon(Icons.Default.Delete, contentDescription = null, modifier = Modifier.size(14.dp))
                Spacer(Modifier.width(4.dp))
                Text("Delete Prop", fontSize = 11.sp)
            }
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
