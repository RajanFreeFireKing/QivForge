package io.qivora.qivforge.mapeditor

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import java.io.BufferedInputStream
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.DataInputStream
import java.io.InputStream
import java.util.zip.Inflater
import kotlin.math.abs
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

data class DecodedHeightmap(
    val normalizedHeights: FloatArray,
    val width: Int,
    val height: Int,
    val sourceWidth: Int,
    val sourceHeight: Int,
    val was16BitPng: Boolean
)

data class DecodedRgbaImage(
    val width: Int,
    val height: Int,
    val rgba: ByteArray
)

object HeightmapDecoder {

    private val PNG_SIGNATURE = byteArrayOf(
        0x89.toByte(), 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A
    )

    fun decodeFromUri(
        context: Context,
        uri: Uri,
        maxGridDim: Int = 513
    ): Result<DecodedHeightmap> {
        return try {
            // 1. Inspect header to detect 16-bit grayscale PNGs without losing 16-bit precision
            val headerBytes = ByteArray(64)
            var headerLen = 0
            context.contentResolver.openInputStream(uri)?.use { stream ->
                headerLen = stream.read(headerBytes)
            } ?: return Result.failure(IllegalStateException("Unable to open selected file"))

            if (is16BitGrayscaleNonInterlacedPng(headerBytes, headerLen)) {
                context.contentResolver.openInputStream(uri)?.use { stream ->
                    val res16 = decode16BitGrayscalePng(stream, maxGridDim)
                    if (res16 != null) {
                        return Result.success(res16)
                    }
                }
            }

            // 2. General safe BitmapFactory path (8-bit PNG / RGB / RGBA / JPEG / interlaced PNG)
            val boundsOpts = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            context.contentResolver.openInputStream(uri)?.use { stream ->
                BitmapFactory.decodeStream(stream, null, boundsOpts)
            }
            val srcW = boundsOpts.outWidth
            val srcH = boundsOpts.outHeight
            if (srcW <= 0 || srcH <= 0) {
                return Result.failure(IllegalArgumentException("Unsupported or corrupt image file"))
            }

            var sampleSize = 1
            while ((srcW / sampleSize) > maxGridDim * 2 || (srcH / sampleSize) > maxGridDim * 2) {
                sampleSize *= 2
            }

            val decodeOpts = BitmapFactory.Options().apply {
                inSampleSize = sampleSize
                inPreferredConfig = Bitmap.Config.ARGB_8888
                inScaled = false
            }

            val bmp = context.contentResolver.openInputStream(uri)?.use { stream ->
                BitmapFactory.decodeStream(stream, null, decodeOpts)
            } ?: return Result.failure(IllegalStateException("Image decode returned null"))

            val finalBitmap = try {
                if (bmp.width > maxGridDim || bmp.height > maxGridDim) {
                    val scale = min(
                        maxGridDim.toFloat() / bmp.width.toFloat(),
                        maxGridDim.toFloat() / bmp.height.toFloat()
                    )
                    val targetW = max(2, (bmp.width * scale).roundToInt())
                    val targetH = max(2, (bmp.height * scale).roundToInt())
                    Bitmap.createScaledBitmap(bmp, targetW, targetH, true).also {
                        if (it !== bmp) bmp.recycle()
                    }
                } else {
                    bmp
                }
            } catch (t: Throwable) {
                bmp.recycle()
                return Result.failure(t)
            }

            val w = finalBitmap.width
            val h = finalBitmap.height
            val pixels = IntArray(w * h)
            finalBitmap.getPixels(pixels, 0, w, 0, 0, w, h)
            finalBitmap.recycle()

            val heights = FloatArray(w * h)
            for (i in pixels.indices) {
                val argb = pixels[i]
                val r = (argb ushr 16) and 0xFF
                val g = (argb ushr 8) and 0xFF
                val b = argb and 0xFF
                heights[i] = ((0.299f * r + 0.587f * g + 0.114f * b) / 255.0f).coerceIn(0.0f, 1.0f)
            }

            Result.success(
                DecodedHeightmap(
                    normalizedHeights = heights,
                    width = w,
                    height = h,
                    sourceWidth = srcW,
                    sourceHeight = srcH,
                    was16BitPng = false
                )
            )
        } catch (oom: OutOfMemoryError) {
            System.gc()
            Result.failure(RuntimeException("Image too large for device RAM. Enable Safe RAM mode and retry.", oom))
        } catch (t: Throwable) {
            Result.failure(t)
        }
    }

    fun decodeEmbeddedTextureToRgba(encodedBytes: ByteArray, maxDim: Int = 512): DecodedRgbaImage? {
        if (encodedBytes.isEmpty()) return null
        return try {
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeByteArray(encodedBytes, 0, encodedBytes.size, bounds)
            val w0 = bounds.outWidth
            val h0 = bounds.outHeight
            if (w0 <= 0 || h0 <= 0) return null

            var sample = 1
            while ((w0 / sample) > maxDim * 2 || (h0 / sample) > maxDim * 2) {
                sample *= 2
            }
            val opts = BitmapFactory.Options().apply {
                inSampleSize = sample
                inPreferredConfig = Bitmap.Config.ARGB_8888
            }
            val bmp = BitmapFactory.decodeByteArray(encodedBytes, 0, encodedBytes.size, opts) ?: return null
            val scaled = if (bmp.width > maxDim || bmp.height > maxDim) {
                val s = min(maxDim.toFloat() / bmp.width, maxDim.toFloat() / bmp.height)
                val nw = max(2, (bmp.width * s).roundToInt())
                val nh = max(2, (bmp.height * s).roundToInt())
                Bitmap.createScaledBitmap(bmp, nw, nh, true).also {
                    if (it !== bmp) bmp.recycle()
                }
            } else {
                bmp
            }

            val w = scaled.width
            val h = scaled.height
            val pixels = IntArray(w * h)
            scaled.getPixels(pixels, 0, w, 0, 0, w, h)
            scaled.recycle()

            val rgba = ByteArray(w * h * 4)
            for (i in pixels.indices) {
                val p = pixels[i]
                val o = i * 4
                rgba[o + 0] = ((p ushr 16) and 0xFF).toByte()
                rgba[o + 1] = ((p ushr 8) and 0xFF).toByte()
                rgba[o + 2] = (p and 0xFF).toByte()
                rgba[o + 3] = ((p ushr 24) and 0xFF).toByte()
            }
            DecodedRgbaImage(w, h, rgba)
        } catch (_: Throwable) {
            null
        }
    }

    private fun is16BitGrayscaleNonInterlacedPng(header: ByteArray, len: Int): Boolean {
        if (len < 33) return false
        for (i in PNG_SIGNATURE.indices) {
            if (header[i] != PNG_SIGNATURE[i]) return false
        }
        // Check IHDR chunk name at bytes 12..15
        if (header[12] != 'I'.code.toByte() || header[13] != 'H'.code.toByte() ||
            header[14] != 'D'.code.toByte() || header[15] != 'R'.code.toByte()) {
            return false
        }
        val bitDepth = header[24].toInt() and 0xFF
        val colorType = header[25].toInt() and 0xFF
        val interlace = header[28].toInt() and 0xFF
        return bitDepth == 16 && colorType == 0 && interlace == 0
    }

    private fun decode16BitGrayscalePng(rawStream: InputStream, maxGridDim: Int): DecodedHeightmap? {
        return try {
            val dis = DataInputStream(BufferedInputStream(rawStream, 65536))
            val sig = ByteArray(8)
            dis.readFully(sig)

            var width = 0
            var height = 0
            val idatOut = ByteArrayOutputStream()

            while (true) {
                val chunkLen = try {
                    dis.readInt()
                } catch (_: Throwable) {
                    break
                }
                if (chunkLen < 0 || chunkLen > 64 * 1024 * 1024) return null
                val typeBytes = ByteArray(4)
                dis.readFully(typeBytes)
                val type = String(typeBytes, Charsets.US_ASCII)

                if (type == "IHDR") {
                    if (chunkLen < 13) return null
                    width = dis.readInt()
                    height = dis.readInt()
                    val bitDepth = dis.readUnsignedByte()
                    val colorType = dis.readUnsignedByte()
                    val compression = dis.readUnsignedByte()
                    val filter = dis.readUnsignedByte()
                    val interlace = dis.readUnsignedByte()
                    if (chunkLen > 13) skipBytes(dis, chunkLen - 13)
                    dis.readInt() // CRC
                    if (width < 2 || height < 2 || width > 8192 || height > 8192 ||
                        bitDepth != 16 || colorType != 0 || compression != 0 || filter != 0 || interlace != 0) {
                        return null
                    }
                } else if (type == "IDAT") {
                    val buf = ByteArray(chunkLen)
                    dis.readFully(buf)
                    idatOut.write(buf)
                    dis.readInt() // CRC
                } else if (type == "IEND") {
                    if (chunkLen > 0) skipBytes(dis, chunkLen)
                    dis.readInt()
                    break
                } else {
                    if (chunkLen > 0) skipBytes(dis, chunkLen)
                    dis.readInt()
                }
            }

            if (width <= 0 || height <= 0) return null
            val compressed = idatOut.toByteArray()
            if (compressed.isEmpty()) return null

            val outW = min(width, maxGridDim)
            val outH = min(height, maxGridDim)
            val outHeights = FloatArray(outW * outH)

            val bpp = 2 // 16-bit single channel
            val rowBytes = width * bpp
            val prevRow = ByteArray(rowBytes)
            var curRow = ByteArray(rowBytes)
            var prevRowRef = prevRow

            val inflater = Inflater()
            inflater.setInput(compressed)

            val filterByte = ByteArray(1)
            var nextOutY = 0
            for (srcY in 0 until height) {
                if (!inflateExact(inflater, filterByte, 0, 1)) break
                val filterType = filterByte[0].toInt() and 0xFF
                if (!inflateExact(inflater, curRow, 0, rowBytes)) break

                unfilterScanline(filterType, curRow, prevRowRef, bpp)

                // Check if this source row maps to one or more output rows
                while (nextOutY < outH) {
                    val mappedSrcY = ((nextOutY.toLong() * (height - 1)) / max(1, outH - 1)).toInt()
                    if (mappedSrcY != srcY) break
                    for (ox in 0 until outW) {
                        val sx = ((ox.toLong() * (width - 1)) / max(1, outW - 1)).toInt()
                        val hi = curRow[sx * 2].toInt() and 0xFF
                        val lo = curRow[sx * 2 + 1].toInt() and 0xFF
                        val sample16 = (hi shl 8) or lo
                        outHeights[nextOutY * outW + ox] = sample16.toFloat() / 65535.0f
                    }
                    nextOutY++
                }

                // Swap row buffers
                val tmp = prevRowRef
                prevRowRef = curRow
                curRow = tmp
            }
            inflater.end()

            DecodedHeightmap(
                normalizedHeights = outHeights,
                width = outW,
                height = outH,
                sourceWidth = width,
                sourceHeight = height,
                was16BitPng = true
            )
        } catch (_: Throwable) {
            null
        }
    }

    private fun inflateExact(inflater: Inflater, dst: ByteArray, offset: Int, len: Int): Boolean {
        var filled = 0
        while (filled < len) {
            val n = inflater.inflate(dst, offset + filled, len - filled)
            if (n == 0) {
                if (inflater.finished() || inflater.needsInput() || inflater.needsDictionary()) {
                    return false
                }
            } else {
                filled += n
            }
        }
        return true
    }

    private fun unfilterScanline(filterType: Int, cur: ByteArray, prev: ByteArray, bpp: Int) {
        when (filterType) {
            0 -> Unit // None
            1 -> { // Sub
                for (i in bpp until cur.size) {
                    val a = cur[i - bpp].toInt() and 0xFF
                    cur[i] = ((cur[i].toInt() and 0xFF) + a).toByte()
                }
            }
            2 -> { // Up
                for (i in cur.indices) {
                    val b = prev[i].toInt() and 0xFF
                    cur[i] = ((cur[i].toInt() and 0xFF) + b).toByte()
                }
            }
            3 -> { // Average
                for (i in cur.indices) {
                    val a = if (i >= bpp) cur[i - bpp].toInt() and 0xFF else 0
                    val b = prev[i].toInt() and 0xFF
                    cur[i] = ((cur[i].toInt() and 0xFF) + ((a + b) ushr 1)).toByte()
                }
            }
            4 -> { // Paeth
                for (i in cur.indices) {
                    val a = if (i >= bpp) cur[i - bpp].toInt() and 0xFF else 0
                    val b = prev[i].toInt() and 0xFF
                    val c = if (i >= bpp) prev[i - bpp].toInt() and 0xFF else 0
                    cur[i] = ((cur[i].toInt() and 0xFF) + paethPredictor(a, b, c)).toByte()
                }
            }
        }
    }

    private fun paethPredictor(a: Int, b: Int, c: Int): Int {
        val p = a + b - c
        val pa = abs(p - a)
        val pb = abs(p - b)
        val pc = abs(p - c)
        return when {
            pa <= pb && pa <= pc -> a
            pb <= pc -> b
            else -> c
        }
    }

    private fun skipBytes(dis: DataInputStream, count: Int) {
        var rem = count.toLong()
        while (rem > 0) {
            val skipped = dis.skip(rem)
            if (skipped <= 0) {
                if (dis.read() == -1) break
                rem--
            } else {
                rem -= skipped
            }
        }
    }
}
