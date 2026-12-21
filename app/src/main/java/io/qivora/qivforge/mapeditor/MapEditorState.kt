package io.qivora.qivforge.mapeditor

import androidx.compose.ui.graphics.Color
import kotlin.math.sqrt

/**
 * Godot-inspired Mobile Glass HUD palette (#121212 dark charcoal + cyan/blue glow accents).
 */
object GodotHudColors {
    val CharcoalBg = Color(0xFF121212)
    val CharcoalSurface = Color(0xFF181B22)
    val CharcoalElevated = Color(0xFF1F242E)
    val CyanGlow = Color(0xFF22D3EE)
    val BlueAccent = Color(0xFF38BDF8)
    val BorderGlow = Color(0xFF2B4C5E)
    val BorderSubtle = Color(0xFF2A303C)
    val TextPrimary = Color(0xFFF3F6FA)
    val TextMuted = Color(0xFF9CA3AF)
    val SuccessGreen = Color(0xFF34D399)
    val WarningAmber = Color(0xFFFBBF24)
    val DangerRed = Color(0xFFF87171)
}

enum class MapToolMode(val nativeId: Int, val label: String) {
    CAMERA(0, "Orbit"),
    SCULPT(1, "Sculpt"),
    PAINT(2, "Paint"),
    PLACE(3, "Place"),
    SELECT(4, "Select"),
    MOVE(5, "Move"),
    ROTATE(6, "Rotate"),
    SCALE(7, "Scale"),
    STAMP(8, "Stamp"),
    ROAD_SPLINE(9, "Road"),
    RULER(12, "Ruler"),
    WALK(13, "Play")
}

enum class BrushShapeMode(val nativeId: Int, val label: String) {
    SOFT_CIRCLE(0, "Soft Circle"),
    NOISE_BRUSH(1, "Hard / Noise")
}

enum class StampPreset(val nativeId: Int, val label: String) {
    HILL(0, "Hill"),
    RIDGE(1, "Ridge"),
    CRATER(2, "Crater"),
    PLATEAU(3, "Plateau")
}

enum class MapSculptBrush(val nativeId: Int, val label: String) {
    RAISE(0, "Raise"),
    LOWER(1, "Lower"),
    SMOOTH(2, "Smooth"),
    FLATTEN(3, "Flatten")
}

enum class MapBottomSection(val label: String) {
    CAMERA("Cam"),
    SCULPT("Sculpt"),
    PAINT("Paint"),
    ASSETS("Assets")
}

data class SceneTabWorkspace(
    val id: String,
    val title: String,
    val snapshotJson: String? = null,
    val worldSizeMeters: Float = 2450.0f,
    val minHeight: Float = -20.0f,
    val maxHeight: Float = 220.0f
)

data class MapVisualSettingsUi(
    val wireframe: Boolean = false,
    val collisionHeatmap: Boolean = false,
    val gridSnap: Boolean = false,
    val gridSnapMeters: Float = 2.0f,
    val maxWalkableSlopeDeg: Float = 42.0f,
    val sunElevDeg: Float = 48.0f,
    val sunAzimDeg: Float = 45.0f,
    val fogDensity: Float = 1.0f
)

data class RulerReadout(
    val hasA: Boolean = false,
    val hasB: Boolean = false,
    val ax: Float = 0f,
    val ay: Float = 0f,
    val az: Float = 0f,
    val bx: Float = 0f,
    val by: Float = 0f,
    val bz: Float = 0f,
    val midNormX: Float = 0.5f,
    val midNormY: Float = 0.5f,
    val midVisible: Boolean = false
) {
    fun distance3dMeters(): Float {
        if (!hasA || !hasB) return 0f
        val dx = bx - ax
        val dy = by - ay
        val dz = bz - az
        return sqrt(dx * dx + dy * dy + dz * dz)
    }

    fun distanceHorizMeters(): Float {
        if (!hasA || !hasB) return 0f
        val dx = bx - ax
        val dz = bz - az
        return sqrt(dx * dx + dz * dz)
    }
}

fun parseRulerState(raw: FloatArray): RulerReadout {
    if (raw.size < 11) return RulerReadout()
    return RulerReadout(
        hasA = raw[0] > 0.5f,
        ax = raw[1], ay = raw[2], az = raw[3],
        hasB = raw[4] > 0.5f,
        bx = raw[5], by = raw[6], bz = raw[7],
        midNormX = raw[8],
        midNormY = raw[9],
        midVisible = raw[10] > 0.5f
    )
}

val SceneHierarchyCategories: List<String> = listOf(
    "Houses",
    "Trees",
    "Roads",
    "Props",
    "Markers"
)
