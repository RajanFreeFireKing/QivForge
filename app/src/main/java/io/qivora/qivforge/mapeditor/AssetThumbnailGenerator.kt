package io.qivora.qivforge.mapeditor

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Shader
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import io.qivora.qivforge.engine.NativeBridge
import java.util.concurrent.ConcurrentHashMap
import kotlin.math.max
import kotlin.math.roundToInt

/**
 * Generates and caches lightweight 3D isometric preview thumbnails directly from
 * Native glTF/GLB/preset triangle geometry without allocating extra EGL contexts.
 */
object AssetThumbnailGenerator {

    private const val THUMB_SIZE_PX = 96
    private const val FLOATS_PER_TRI = 12
    private const val MAX_CACHE_SIZE = 48

    private val cache = ConcurrentHashMap<String, ImageBitmap>()

    private data class ProjectedTri(
        val x0: Float, val y0: Float,
        val x1: Float, val y1: Float,
        val x2: Float, val y2: Float,
        val depth: Float,
        val argb: Int
    )

    fun invalidate(assetId: String) {
        cache.remove(assetId)
    }

    fun getOrCreateThumbnail(assetId: String): ImageBitmap? {
        cache[assetId]?.let { return it }
        return try {
            val rawTris = NativeBridge.mapGetModelPreviewTriangles(assetId, 96) ?: return null
            if (rawTris.size < FLOATS_PER_TRI) return null

            if (cache.size >= MAX_CACHE_SIZE) {
                cache.keys.take(12).forEach { cache.remove(it) }
            }

            val bmp = renderIsoBitmap(rawTris, THUMB_SIZE_PX) ?: return null
            val img = bmp.asImageBitmap()
            cache[assetId] = img
            img
        } catch (_: Throwable) {
            null
        }
    }

    /**
     * Pure math helper that projects normalized [-1, 1] 3D triangles onto a 2D isometric canvas.
     * Kept pure Kotlin so JVM unit tests can validate projection math cleanly.
     */
    internal fun projectPointIsometric(
        x: Float,
        y: Float,
        z: Float,
        sizePx: Float
    ): FloatArray {
        // Yaw ~38 deg, Pitch ~26 deg isometric-three-quarter view
        val cosYaw = 0.788f
        val sinYaw = 0.616f
        val cosPitch = 0.899f
        val sinPitch = 0.438f

        val rx = x * cosYaw - z * sinYaw
        val rzTmp = x * sinYaw + z * cosYaw
        val ry = y * cosPitch - rzTmp * sinPitch
        val rzDepth = y * sinPitch + rzTmp * cosPitch

        val scale = sizePx * 0.36f
        val sx = sizePx * 0.5f + rx * scale
        val sy = sizePx * 0.54f - ry * scale
        return floatArrayOf(sx, sy, rzDepth)
    }

    private fun renderIsoBitmap(triData: FloatArray, sizePx: Int): Bitmap? {
        val count = triData.size / FLOATS_PER_TRI
        if (count <= 0) return null

        val projected = ArrayList<ProjectedTri>(count)
        val s = sizePx.toFloat()

        for (i in 0 until count) {
            val b = i * FLOATS_PER_TRI
            val p0 = projectPointIsometric(triData[b + 0], triData[b + 1], triData[b + 2], s)
            val p1 = projectPointIsometric(triData[b + 3], triData[b + 4], triData[b + 5], s)
            val p2 = projectPointIsometric(triData[b + 6], triData[b + 7], triData[b + 8], s)

            val rf = (triData[b + 9].coerceIn(0f, 1f) * 255f).roundToInt()
            val gf = (triData[b + 10].coerceIn(0f, 1f) * 255f).roundToInt()
            val bf = (triData[b + 11].coerceIn(0f, 1f) * 255f).roundToInt()
            val color = (0xFF shl 24) or (rf shl 16) or (gf shl 8) or bf

            val avgDepth = (p0[2] + p1[2] + p2[2]) / 3f
            projected.add(ProjectedTri(p0[0], p0[1], p1[0], p1[1], p2[0], p2[1], avgDepth, color))
        }

        // Back-to-front painter's sort
        projected.sortBy { it.depth }

        val bmp = Bitmap.createBitmap(sizePx, sizePx, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bmp)

        val bgPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            shader = LinearGradient(
                0f, 0f, 0f, s,
                0xFF1E2633.toInt(),
                0xFF101319.toInt(),
                Shader.TileMode.CLAMP
            )
        }
        canvas.drawRect(0f, 0f, s, s, bgPaint)

        // Subtle studio base glow ring
        val gridPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = 0x3322D3EE
            style = Paint.Style.STROKE
            strokeWidth = max(1f, s * 0.015f)
        }
        canvas.drawOval(s * 0.16f, s * 0.64f, s * 0.84f, s * 0.88f, gridPaint)

        val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.FILL
        }
        val edgePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE
            strokeWidth = 0.7f
            color = 0x26000000
        }
        val path = Path()
        for (tri in projected) {
            path.reset()
            path.moveTo(tri.x0, tri.y0)
            path.lineTo(tri.x1, tri.y1)
            path.lineTo(tri.x2, tri.y2)
            path.close()
            fillPaint.color = tri.argb
            canvas.drawPath(path, fillPaint)
            canvas.drawPath(path, edgePaint)
        }
        return bmp
    }
}
