package io.qivora.qivforge.mapeditor

import android.opengl.GLSurfaceView
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.calculateCentroid
import androidx.compose.foundation.gestures.calculatePan
import androidx.compose.foundation.gestures.calculateZoom
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.viewinterop.AndroidView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import io.qivora.qivforge.engine.NativeBridge
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10
import kotlin.math.abs
import kotlin.math.hypot
import kotlin.math.min

@Composable
fun MapGlViewport(
    lowRamSafeMode: Boolean,
    doubleTapFocusEnabled: Boolean = true,
    marqueeBoxMode: Boolean = false,
    onInteractionFinished: () -> Unit,
    modifier: Modifier = Modifier
) {
    val lifecycleOwner = LocalLifecycleOwner.current
    var glViewRef by remember { mutableStateOf<GLSurfaceView?>(null) }
    var viewportSize by remember { mutableStateOf(IntSize(1280, 720)) }
    val currentLowRam by rememberUpdatedState(lowRamSafeMode)
    val currentDoubleTapEnabled by rememberUpdatedState(doubleTapFocusEnabled)
    val currentMarqueeMode by rememberUpdatedState(marqueeBoxMode)
    val currentOnFinish by rememberUpdatedState(onInteractionFinished)
    var marqueeDragRect by remember { mutableStateOf<Pair<Offset, Offset>?>(null) }

    DisposableEffect(lifecycleOwner, glViewRef) {
        val observer = LifecycleEventObserver { _, event ->
            when (event) {
                Lifecycle.Event.ON_RESUME -> glViewRef?.onResume()
                Lifecycle.Event.ON_PAUSE -> glViewRef?.onPause()
                else -> Unit
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose {
            lifecycleOwner.lifecycle.removeObserver(observer)
            glViewRef?.onPause()
        }
    }

    Box(
        modifier = modifier
            .fillMaxSize()
            .background(Color(0xFF1A2430))
            .onSizeChanged { viewportSize = it }
            .pointerInput(Unit) {
                val touchSlop = viewConfiguration.touchSlop
                var lastTapMs = 0L
                var lastTapPos = Offset.Zero
                awaitEachGesture {
                    val down = awaitFirstDown(requireUnconsumed = false)
                    val downPos = down.position
                    var lastSinglePos = downPos
                    var lastTimeNs = System.nanoTime()
                    var totalTravel = 0f
                    var singleDragStarted = false
                    var usedMultiTouch = false

                    while (true) {
                        val event = awaitPointerEvent()
                        val pressed = event.changes.filter { it.pressed }
                        if (pressed.isEmpty()) {
                            val activeRect = marqueeDragRect
                            if (activeRect != null) {
                                marqueeDragRect = null
                                val w = viewportSize.width.coerceAtLeast(1).toFloat()
                                val h = viewportSize.height.coerceAtLeast(1).toFloat()
                                NativeBridge.mapSelectPropsInRect(
                                    (min(activeRect.first.x, activeRect.second.x) / w).coerceIn(0f, 1f),
                                    (min(activeRect.first.y, activeRect.second.y) / h).coerceIn(0f, 1f),
                                    (kotlin.math.max(activeRect.first.x, activeRect.second.x) / w).coerceIn(0f, 1f),
                                    (kotlin.math.max(activeRect.first.y, activeRect.second.y) / h).coerceIn(0f, 1f),
                                    additive = true
                                )
                                currentOnFinish()
                            } else if (!usedMultiTouch) {
                                if (singleDragStarted) {
                                    NativeBridge.mapTouchUp()
                                    lastTapMs = 0L
                                    currentOnFinish()
                                } else {
                                    val w = viewportSize.width.coerceAtLeast(1).toFloat()
                                    val h = viewportSize.height.coerceAtLeast(1).toFloat()
                                    val nx = (downPos.x / w).coerceIn(0f, 1f)
                                    val ny = (downPos.y / h).coerceIn(0f, 1f)
                                    val nowMs = System.currentTimeMillis()
                                    val distSinceLastTap = hypot(
                                        downPos.x - lastTapPos.x,
                                        downPos.y - lastTapPos.y
                                    )
                                    if (currentDoubleTapEnabled &&
                                        lastTapMs > 0L &&
                                        (nowMs - lastTapMs) in 1L..320L &&
                                        distSinceLastTap <= touchSlop * 3.5f
                                    ) {
                                        lastTapMs = 0L
                                        NativeBridge.mapDoubleTapFocus(nx, ny)
                                    } else {
                                        lastTapMs = nowMs
                                        lastTapPos = downPos
                                        NativeBridge.mapTouchTap(nx, ny)
                                    }
                                    currentOnFinish()
                                }
                            }
                            break
                        }

                        val w = viewportSize.width.coerceAtLeast(1).toFloat()
                        val h = viewportSize.height.coerceAtLeast(1).toFloat()

                        if (pressed.size >= 2) {
                            marqueeDragRect = null
                            if (singleDragStarted) {
                                NativeBridge.mapTouchUp()
                                singleDragStarted = false
                                currentOnFinish()
                            }
                            usedMultiTouch = true
                            val zoom = event.calculateZoom()
                            val pan = event.calculatePan()
                            if (zoom != 1f && zoom.isFinite()) {
                                NativeBridge.mapZoomCamera(zoom)
                            }
                            if (pan.x != 0f || pan.y != 0f) {
                                NativeBridge.mapPanCamera(pan.x / w, pan.y / h)
                            }
                            event.changes.forEach { it.consume() }
                        } else if (!usedMultiTouch) {
                            val change = pressed.first()
                            val curPos = change.position
                            val dx = curPos.x - lastSinglePos.x
                            val dy = curPos.y - lastSinglePos.y
                            totalTravel += hypot(dx, dy)

                            if (!singleDragStarted && totalTravel > touchSlop) {
                                singleDragStarted = true
                                if (currentMarqueeMode) {
                                    marqueeDragRect = downPos to curPos
                                } else {
                                    NativeBridge.mapTouchDown(
                                        (downPos.x / w).coerceIn(0f, 1f),
                                        (downPos.y / h).coerceIn(0f, 1f)
                                    )
                                }
                            }

                            if (singleDragStarted) {
                                if (currentMarqueeMode) {
                                    marqueeDragRect = downPos to curPos
                                    change.consume()
                                } else {
                                    val now = System.nanoTime()
                                    val dt = ((now - lastTimeNs) / 1_000_000_000f).coerceIn(0.004f, 0.05f)
                                    lastTimeNs = now
                                    NativeBridge.mapTouchMove(
                                        (curPos.x / w).coerceIn(0f, 1f),
                                        (curPos.y / h).coerceIn(0f, 1f),
                                        dx / w,
                                        dy / h,
                                        dt
                                    )
                                    change.consume()
                                }
                            }
                            lastSinglePos = curPos
                        }
                    }
                }
            }
    ) {
        AndroidView(
            factory = { context ->
                GLSurfaceView(context).apply {
                    setEGLContextClientVersion(3)
                    setEGLConfigChooser(8, 8, 8, 8, 16, 0)
                    preserveEGLContextOnPause = true
                    setRenderer(object : GLSurfaceView.Renderer {
                        private var lastFrameNs = System.nanoTime()

                        override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
                            lastFrameNs = System.nanoTime()
                            NativeBridge.mapOnGlSurfaceCreated()
                        }

                        override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
                            NativeBridge.mapOnGlSurfaceChanged(width, height)
                        }

                        override fun onDrawFrame(gl: GL10?) {
                            val now = System.nanoTime()
                            val dt = ((now - lastFrameNs) / 1_000_000_000f).coerceIn(0.001f, 0.1f)
                            lastFrameNs = now
                            NativeBridge.mapOnGlDrawFrame(dt)
                            if (currentLowRam) {
                                // Gentle frame pacing on low-RAM devices to reduce thermal & memory churn
                                val elapsedMs = (System.nanoTime() - now) / 1_000_000L
                                val sleepMs = (33L - elapsedMs).coerceIn(0L, 28L)
                                if (sleepMs > 0L) {
                                    try { Thread.sleep(sleepMs) } catch (_: InterruptedException) {}
                                }
                            }
                        }
                    })
                    renderMode = GLSurfaceView.RENDERMODE_CONTINUOUSLY
                    glViewRef = this
                }
            },
            modifier = Modifier.fillMaxSize()
        )
        marqueeDragRect?.let { (start, end) ->
            Canvas(modifier = Modifier.fillMaxSize()) {
                val left = min(start.x, end.x)
                val top = min(start.y, end.y)
                val width = abs(end.x - start.x)
                val height = abs(end.y - start.y)
                drawRect(
                    color = Color(0x2822D3EE),
                    topLeft = Offset(left, top),
                    size = Size(width, height)
                )
                drawRect(
                    color = Color(0xFF22D3EE),
                    topLeft = Offset(left, top),
                    size = Size(width, height),
                    style = Stroke(width = 3f)
                )
            }
        }
    }
}
