package io.qivora.qivforge.mapeditor

import android.content.Context
import io.qivora.qivforge.engine.NativeBridge
import org.json.JSONArray
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.Base64
import java.util.zip.Deflater
import java.util.zip.Inflater

data class CustomModelEntry(
    val assetId: String,
    val displayName: String,
    val isGlb: Boolean,
    val cachedFileName: String
)

data class MapPropUiItem(
    val id: Int,
    val parentId: Int = 0,
    val assetId: String,
    val name: String,
    val category: String = "Props",
    val visible: Boolean = true,
    val locked: Boolean = false,
    val posX: Float,
    val posY: Float,
    val posZ: Float,
    val rotX: Float,
    val rotY: Float,
    val rotZ: Float,
    val scaleX: Float,
    val scaleY: Float,
    val scaleZ: Float,
    val animIndex: Int,
    val animPlaying: Boolean,
    val animLoop: Boolean,
    val animTime: Float
)

data class LoadedMapState(
    val worldSizeMeters: Float,
    val minHeight: Float,
    val maxHeight: Float,
    val lowPolyPreview: Boolean,
    val lowRamSafeMode: Boolean,
    val customModels: List<CustomModelEntry>,
    val waterEnabled: Boolean = true,
    val waterLevelMeters: Float = 2.0f
)

data class MapPrefabUiItem(
    val id: String,
    val name: String,
    val itemCount: Int
)

object MapLayoutSerializer {

    private const val AUTOSAVE_FILE = "map_autosave.qivmap.json"
    private const val AUTOSAVE_TMP = "map_autosave.qivmap.json.tmp"

    fun hasAutoSave(workspaceDir: File): Boolean {
        val file = File(workspaceDir, AUTOSAVE_FILE)
        return file.exists() && file.length() > 32L
    }

    fun clearAutoSave(workspaceDir: File) {
        val file = File(workspaceDir, AUTOSAVE_FILE)
        if (file.exists()) file.delete()
        val tmp = File(workspaceDir, AUTOSAVE_TMP)
        if (tmp.exists()) tmp.delete()
    }

    fun saveAutoSave(
        workspaceDir: File,
        lowPolyPreview: Boolean,
        lowRamSafeMode: Boolean,
        cameraLock: Boolean,
        customModels: List<CustomModelEntry>,
        waterEnabled: Boolean = true,
        waterLevelMeters: Float = 2.0f
    ): Boolean {
        return try {
            if (!workspaceDir.exists()) workspaceDir.mkdirs()
            val jsonRes = buildSceneJson(
                lowPolyPreview = lowPolyPreview,
                lowRamSafeMode = lowRamSafeMode,
                cameraLock = cameraLock,
                customModels = customModels,
                gridRes = if (lowRamSafeMode) 129 else 257,
                splatRes = if (lowRamSafeMode) 128 else 256,
                waterEnabled = waterEnabled,
                waterLevelMeters = waterLevelMeters
            )
            val json = jsonRes.getOrNull() ?: return false
            val tmpFile = File(workspaceDir, AUTOSAVE_TMP)
            val targetFile = File(workspaceDir, AUTOSAVE_FILE)
            tmpFile.writeText(json, Charsets.UTF_8)
            if (targetFile.exists()) targetFile.delete()
            tmpFile.renameTo(targetFile)
            true
        } catch (_: Throwable) {
            false
        }
    }

    fun readAutoSaveJson(workspaceDir: File): String? {
        return try {
            val file = File(workspaceDir, AUTOSAVE_FILE)
            if (file.exists()) file.readText(Charsets.UTF_8) else null
        } catch (_: Throwable) {
            null
        }
    }

    fun buildSceneJson(
        lowPolyPreview: Boolean,
        lowRamSafeMode: Boolean,
        cameraLock: Boolean,
        customModels: List<CustomModelEntry>,
        gridRes: Int = 257,
        splatRes: Int = 256,
        waterEnabled: Boolean = true,
        waterLevelMeters: Float = 2.0f
    ): Result<String> {
        return try {
            val heights = ShortArray(gridRes * gridRes)
            val splats = ByteArray(splatRes * splatRes * 4)
            val meta = FloatArray(3)
            val exported = NativeBridge.mapExportCompactTerrain(gridRes, splatRes, heights, splats, meta)

            val root = JSONObject()
            root.put("format", "qivforge-map-v1")
            root.put("savedAt", System.currentTimeMillis())

            if (exported) {
                root.put("worldSizeMeters", meta[0].toDouble())
                root.put("minHeight", meta[1].toDouble())
                root.put("maxHeight", meta[2].toDouble())
                root.put("gridRes", gridRes)
                root.put("splatRes", splatRes)

                val hBytes = ByteBuffer.allocate(heights.size * 2).order(ByteOrder.LITTLE_ENDIAN)
                for (h in heights) hBytes.putShort(h)
                root.put("heightR16Base64", compressToBase64(hBytes.array()))
                root.put("splatRgbaBase64", compressToBase64(splats))
            } else {
                root.put("worldSizeMeters", 2450.0)
                root.put("minHeight", -20.0)
                root.put("maxHeight", 200.0)
            }

            val cam = NativeBridge.mapGetCamera()
            val camArr = JSONArray()
            for (v in cam) camArr.put(v.toDouble())
            root.put("camera", camArr)

            val perfObj = JSONObject()
            perfObj.put("lowPolyPreview", lowPolyPreview)
            perfObj.put("lowRamSafeMode", lowRamSafeMode)
            perfObj.put("cameraLockDuringPaint", cameraLock)
            root.put("perfSettings", perfObj)

            val assetsArr = JSONArray()
            for (m in customModels) {
                val obj = JSONObject()
                obj.put("assetId", m.assetId)
                obj.put("displayName", m.displayName)
                obj.put("isGlb", m.isGlb)
                obj.put("cachedFileName", m.cachedFileName)
                assetsArr.put(obj)
            }
            root.put("customAssets", assetsArr)

            val propsJsonStr = NativeBridge.mapGetPropsJson()
            val propsArr = JSONArray(propsJsonStr)
            root.put("props", propsArr)

            // Phase 5: Explicit Battle Royale Marker Pins summary with exact world X/Y/Z
            val markersArr = JSONArray()
            for (i in 0 until propsArr.length()) {
                val pObj = propsArr.optJSONObject(i) ?: continue
                val aid = pObj.optString("assetId")
                val cat = pObj.optString("category")
                if (cat == "Markers" || aid.startsWith("marker_")) {
                    val pos = pObj.optJSONArray("pos")
                    val rot = pObj.optJSONArray("rot")
                    val mObj = JSONObject()
                    mObj.put("id", pObj.optInt("id", 0))
                    mObj.put(
                        "type",
                        BrMarkerType.entries.firstOrNull { it.assetId == aid }?.label
                            ?: pObj.optString("name", aid)
                    )
                    mObj.put("assetId", aid)
                    mObj.put("name", pObj.optString("name"))
                    mObj.put("x", pos?.optDouble(0, 0.0) ?: 0.0)
                    mObj.put("y", pos?.optDouble(1, 0.0) ?: 0.0)
                    mObj.put("z", pos?.optDouble(2, 0.0) ?: 0.0)
                    mObj.put("yawDeg", rot?.optDouble(1, 0.0) ?: 0.0)
                    markersArr.put(mObj)
                }
            }
            root.put("markers", markersArr)

            val prefabsJsonStr = NativeBridge.mapGetPrefabsJson()
            root.put("prefabs", JSONArray(prefabsJsonStr))

            val roadsJsonStr = NativeBridge.mapGetRoadsJson()
            root.put("roads", JSONArray(roadsJsonStr))

            val waterObj = JSONObject()
            waterObj.put("enabled", waterEnabled)
            waterObj.put("levelMeters", waterLevelMeters.toDouble())
            root.put("water", waterObj)

            Result.success(root.toString(2))
        } catch (t: Throwable) {
            Result.failure(t)
        }
    }

    fun applySceneJson(
        context: Context,
        workspaceDir: File,
        jsonStr: String,
        lowRamMode: Boolean
    ): Result<LoadedMapState> {
        return try {
            val root = JSONObject(jsonStr)
            if (!root.has("format") && !root.has("props") && !root.has("worldSizeMeters")) {
                return Result.failure(IllegalArgumentException("Not a valid QivForge map layout JSON"))
            }

            val worldSize = root.optDouble("worldSizeMeters", 2450.0).toFloat()
            val minH = root.optDouble("minHeight", -20.0).toFloat()
            val maxH = root.optDouble("maxHeight", 200.0).toFloat()

            // Restore custom glTF/GLB assets cached inside workspace/assets if present
            val restoredModels = mutableListOf<CustomModelEntry>()
            val assetsArr = root.optJSONArray("customAssets")
            if (assetsArr != null) {
                val assetsDir = File(workspaceDir, "assets")
                for (i in 0 until assetsArr.length()) {
                    val aObj = assetsArr.getJSONObject(i)
                    val assetId = aObj.optString("assetId")
                    val displayName = aObj.optString("displayName", assetId)
                    val isGlb = aObj.optBoolean("isGlb", true)
                    val cachedName = aObj.optString("cachedFileName")
                    if (assetId.isNotBlank() && cachedName.isNotBlank()) {
                        val file = File(assetsDir, cachedName)
                        if (file.exists() && file.length() > 0L) {
                            val bytes = file.readBytes()
                            val res = NativeBridge.mapRegisterGltfModel(assetId, displayName, bytes, isGlb)
                            if (res == "OK") {
                                uploadDecodedModelTextures(assetId, lowRamMode)
                                restoredModels.add(CustomModelEntry(assetId, displayName, isGlb, cachedName))
                            }
                        }
                    }
                }
            }

            // Restore terrain height & splat state
            if (root.has("heightR16Base64") && root.has("splatRgbaBase64")) {
                val gridRes = root.optInt("gridRes", 257)
                val splatRes = root.optInt("splatRes", 256)
                val hRaw = decompressFromBase64(root.getString("heightR16Base64"))
                val sRaw = decompressFromBase64(root.getString("splatRgbaBase64"))
                val shortBuf = ByteBuffer.wrap(hRaw).order(ByteOrder.LITTLE_ENDIAN).asShortBuffer()
                val heights = ShortArray(shortBuf.remaining())
                shortBuf.get(heights)
                NativeBridge.mapImportCompactTerrain(gridRes, splatRes, heights, sRaw, worldSize, minH, maxH)
            }

            // Restore props
            val propsArr = root.optJSONArray("props")
            val restoredIds = HashSet<Int>()
            if (propsArr != null) {
                NativeBridge.mapClearProps()
                for (i in 0 until propsArr.length()) {
                    val pObj = propsArr.getJSONObject(i)
                    val pId = pObj.optInt("id", i + 1)
                    restoredIds.add(pId)
                    val pos = pObj.optJSONArray("pos")
                    val rot = pObj.optJSONArray("rot")
                    val sc = pObj.optJSONArray("scale")
                    NativeBridge.mapAddRestoredProp(
                        id = pId,
                        parentId = pObj.optInt("parentId", 0),
                        assetId = pObj.optString("assetId", "house"),
                        name = pObj.optString("name", "Prop_${i + 1}"),
                        category = pObj.optString("category", "Props"),
                        visible = pObj.optBoolean("visible", true),
                        locked = pObj.optBoolean("locked", false),
                        px = pos?.optDouble(0, 0.0)?.toFloat() ?: 0f,
                        py = pos?.optDouble(1, 0.0)?.toFloat() ?: 0f,
                        pz = pos?.optDouble(2, 0.0)?.toFloat() ?: 0f,
                        rx = rot?.optDouble(0, 0.0)?.toFloat() ?: 0f,
                        ry = rot?.optDouble(1, 0.0)?.toFloat() ?: 0f,
                        rz = rot?.optDouble(2, 0.0)?.toFloat() ?: 0f,
                        sx = sc?.optDouble(0, 1.0)?.toFloat() ?: 1f,
                        sy = sc?.optDouble(1, 1.0)?.toFloat() ?: 1f,
                        sz = sc?.optDouble(2, 1.0)?.toFloat() ?: 1f,
                        animIdx = pObj.optInt("animIndex", 0),
                        animPlaying = pObj.optBoolean("animPlaying", true),
                        animLoop = pObj.optBoolean("animLoop", true),
                        animTime = pObj.optDouble("animTime", 0.0).toFloat()
                    )
                }
            }

            // Fallback: restore standalone marker pins from "markers" if absent from "props"
            val markersArr = root.optJSONArray("markers")
            if (markersArr != null) {
                for (i in 0 until markersArr.length()) {
                    val mObj = markersArr.optJSONObject(i) ?: continue
                    val mId = mObj.optInt("id", 90000 + i)
                    if (restoredIds.contains(mId)) continue
                    val aid = mObj.optString("assetId", "marker_player")
                    NativeBridge.mapAddRestoredProp(
                        id = mId,
                        parentId = 0,
                        assetId = aid,
                        name = mObj.optString("name", mObj.optString("type", "Marker_${i + 1}")),
                        category = "Markers",
                        visible = true,
                        locked = false,
                        px = mObj.optDouble("x", 0.0).toFloat(),
                        py = mObj.optDouble("y", 0.0).toFloat(),
                        pz = mObj.optDouble("z", 0.0).toFloat(),
                        rx = 0f,
                        ry = mObj.optDouble("yawDeg", 0.0).toFloat(),
                        rz = 0f,
                        sx = 1.8f,
                        sy = 1.8f,
                        sz = 1.8f,
                        animIdx = 0,
                        animPlaying = false,
                        animLoop = true,
                        animTime = 0f
                    )
                }
            }

            // Restore prefabs (compound groups)
            val prefabsArr = root.optJSONArray("prefabs")
            if (prefabsArr != null) {
                NativeBridge.mapClearPrefabs()
                for (i in 0 until prefabsArr.length()) {
                    val pfObj = prefabsArr.getJSONObject(i)
                    val itemsArr = pfObj.optJSONArray("items") ?: continue
                    val n = itemsArr.length()
                    if (n == 0) continue
                    val assetIds = Array(n) { "" }
                    val names = Array(n) { "" }
                    val cats = Array(n) { "Props" }
                    val relPos3 = FloatArray(n * 3)
                    val rots3 = FloatArray(n * 3)
                    val scales3 = FloatArray(n * 3) { 1f }
                    for (k in 0 until n) {
                        val itObj = itemsArr.getJSONObject(k)
                        assetIds[k] = itObj.optString("assetId", "house")
                        names[k] = itObj.optString("name", "Prop")
                        cats[k] = itObj.optString("category", "Props")
                        val rp = itObj.optJSONArray("relPos")
                        val rt = itObj.optJSONArray("rot")
                        val sc = itObj.optJSONArray("scale")
                        for (c in 0 until 3) {
                            relPos3[k * 3 + c] = rp?.optDouble(c, 0.0)?.toFloat() ?: 0f
                            rots3[k * 3 + c] = rt?.optDouble(c, 0.0)?.toFloat() ?: 0f
                            scales3[k * 3 + c] = sc?.optDouble(c, 1.0)?.toFloat() ?: 1f
                        }
                    }
                    NativeBridge.mapAddRestoredPrefab(
                        prefabId = pfObj.optString("id", "prefab_$i"),
                        prefabName = pfObj.optString("name", "Group_$i"),
                        assetIds = assetIds,
                        names = names,
                        categories = cats,
                        relPos3 = relPos3,
                        rots3 = rots3,
                        scales3 = scales3
                    )
                }
            }

            // Restore road splines
            val roadsArr = root.optJSONArray("roads")
            if (roadsArr != null) {
                NativeBridge.mapClearRoads()
                for (i in 0 until roadsArr.length()) {
                    val rObj = roadsArr.getJSONObject(i)
                    val ptsArr = rObj.optJSONArray("points") ?: continue
                    val ptsFloats = FloatArray(ptsArr.length()) { idx -> ptsArr.optDouble(idx, 0.0).toFloat() }
                    NativeBridge.mapAddRestoredRoad(
                        id = rObj.optInt("id", i + 1),
                        name = rObj.optString("name", "Road_${i + 1}"),
                        widthMeters = rObj.optDouble("width", 10.0).toFloat(),
                        autoFlatten = rObj.optBoolean("autoFlatten", true),
                        ptsXYZ = ptsFloats
                    )
                }
            }

            // Restore water settings
            val waterObj = root.optJSONObject("water")
            val wEnabled = waterObj?.optBoolean("enabled", true) ?: true
            val wLevel = waterObj?.optDouble("levelMeters", 2.0)?.toFloat() ?: 2.0f
            NativeBridge.mapSetWaterSettings(wEnabled, wLevel)

            // Restore camera
            val camArr = root.optJSONArray("camera")
            if (camArr != null && camArr.length() >= 6) {
                val cam = FloatArray(6) { idx -> camArr.optDouble(idx, 0.0).toFloat() }
                NativeBridge.mapSetCamera(cam)
            }

            val perfObj = root.optJSONObject("perfSettings")
            val lowPoly = perfObj?.optBoolean("lowPolyPreview", false) ?: false
            val lowRam = perfObj?.optBoolean("lowRamSafeMode", lowRamMode) ?: lowRamMode

            Result.success(
                LoadedMapState(
                    worldSizeMeters = worldSize,
                    minHeight = minH,
                    maxHeight = maxH,
                    lowPolyPreview = lowPoly,
                    lowRamSafeMode = lowRam,
                    customModels = restoredModels,
                    waterEnabled = wEnabled,
                    waterLevelMeters = wLevel
                )
            )
        } catch (t: Throwable) {
            Result.failure(t)
        }
    }

    fun parsePropsJson(jsonStr: String): List<MapPropUiItem> {
        return try {
            val arr = JSONArray(jsonStr)
            val list = ArrayList<MapPropUiItem>(arr.length())
            for (i in 0 until arr.length()) {
                val o = arr.getJSONObject(i)
                val pos = o.optJSONArray("pos")
                val rot = o.optJSONArray("rot")
                val sc = o.optJSONArray("scale")
                list.add(
                    MapPropUiItem(
                        id = o.optInt("id", 0),
                        parentId = o.optInt("parentId", 0),
                        assetId = o.optString("assetId", "house"),
                        name = o.optString("name", "Prop"),
                        category = o.optString("category", "Props"),
                        visible = o.optBoolean("visible", true),
                        locked = o.optBoolean("locked", false),
                        posX = pos?.optDouble(0, 0.0)?.toFloat() ?: 0f,
                        posY = pos?.optDouble(1, 0.0)?.toFloat() ?: 0f,
                        posZ = pos?.optDouble(2, 0.0)?.toFloat() ?: 0f,
                        rotX = rot?.optDouble(0, 0.0)?.toFloat() ?: 0f,
                        rotY = rot?.optDouble(1, 0.0)?.toFloat() ?: 0f,
                        rotZ = rot?.optDouble(2, 0.0)?.toFloat() ?: 0f,
                        scaleX = sc?.optDouble(0, 1.0)?.toFloat() ?: 1f,
                        scaleY = sc?.optDouble(1, 1.0)?.toFloat() ?: 1f,
                        scaleZ = sc?.optDouble(2, 1.0)?.toFloat() ?: 1f,
                        animIndex = o.optInt("animIndex", 0),
                        animPlaying = o.optBoolean("animPlaying", true),
                        animLoop = o.optBoolean("animLoop", true),
                        animTime = o.optDouble("animTime", 0.0).toFloat()
                    )
                )
            }
            list
        } catch (_: Throwable) {
            emptyList()
        }
    }

    fun parsePrefabsJson(jsonStr: String): List<MapPrefabUiItem> {
        return try {
            val arr = JSONArray(jsonStr)
            val list = ArrayList<MapPrefabUiItem>(arr.length())
            for (i in 0 until arr.length()) {
                val o = arr.getJSONObject(i)
                val items = o.optJSONArray("items")
                list.add(
                    MapPrefabUiItem(
                        id = o.optString("id", "prefab_$i"),
                        name = o.optString("name", "Group_$i"),
                        itemCount = items?.length() ?: 0
                    )
                )
            }
            list
        } catch (_: Throwable) {
            emptyList()
        }
    }

    fun uploadDecodedModelTextures(assetId: String, lowRamMode: Boolean) {
        val texCount = NativeBridge.mapGetModelTextureCount(assetId)
        val maxDim = if (lowRamMode) 256 else 512
        for (i in 0 until texCount) {
            val encoded = NativeBridge.mapGetModelTextureEncoded(assetId, i) ?: continue
            val decoded = HeightmapDecoder.decodeEmbeddedTextureToRgba(encoded, maxDim) ?: continue
            NativeBridge.mapSetModelTextureRgba(assetId, i, decoded.width, decoded.height, decoded.rgba)
        }
    }

    fun compressToBase64(raw: ByteArray): String {
        val deflater = Deflater(Deflater.DEFAULT_COMPRESSION)
        deflater.setInput(raw)
        deflater.finish()
        val out = ByteArrayOutputStream(raw.size / 2)
        val buf = ByteArray(8192)
        while (!deflater.finished()) {
            val n = deflater.deflate(buf)
            if (n > 0) out.write(buf, 0, n)
        }
        deflater.end()
        return Base64.getEncoder().encodeToString(out.toByteArray())
    }

    fun decompressFromBase64(b64: String): ByteArray {
        val compressed = Base64.getDecoder().decode(b64)
        val inflater = Inflater()
        inflater.setInput(compressed)
        val out = ByteArrayOutputStream(compressed.size * 2)
        val buf = ByteArray(8192)
        while (!inflater.finished()) {
            val n = inflater.inflate(buf)
            if (n == 0) {
                if (inflater.needsInput() || inflater.needsDictionary()) break
            } else {
                out.write(buf, 0, n)
            }
        }
        inflater.end()
        return out.toByteArray()
    }
}
