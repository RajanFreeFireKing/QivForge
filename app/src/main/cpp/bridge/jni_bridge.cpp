#include <jni.h>
#include <android/native_window_jni.h>
#include <android/log.h>
#include "qivforge/core/engine.h"
#include "qivforge/scene/scene.h"
#include "qivforge/physics/physics_world.h"
#include "qivforge/physics/vehicle_controller.h"

#include "qivforge/script/lexer.h"
#include "qivforge/script/parser.h"
#include "qivforge/script/compiler.h"
#include "qivforge/script/script_instance.h"
#include "map_editor_runtime.h"
#include <iomanip>
#include <sstream>
#include <unordered_map>
#include <vector>

#define LOG_TAG "QivForgeBridge"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using namespace qivforge::core;

static std::unordered_map<uint32_t, std::shared_ptr<qivforge::script::ScriptInstance>> s_scriptInstances;
static qivforge::script::Qvm s_qvm;

static std::string JStringToStd(JNIEnv* env, jstring s) {
    if (!s) return "";
    const char* chars = env->GetStringUTFChars(s, nullptr);
    std::string out = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(s, chars);
    return out;
}

static std::string EscapeJsonStr(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (char c : in) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (c == '\n') {
            out += "\\n";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

extern "C" {

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeInit(
    JNIEnv* env,
    jobject /* thiz */,
    jstring appName,
    jint targetFps,
    jboolean useVulkan) {
    
    const char* nativeAppName = env->GetStringUTFChars(appName, nullptr);
    EngineConfig config;
    config.appName = nativeAppName ? nativeAppName : "QivForge";
    config.targetFps = targetFps;
    config.useVulkan = useVulkan;
    
    if (nativeAppName) {
        env->ReleaseStringUTFChars(appName, nativeAppName);
    }

    LOGI("NativeBridge: Initializing engine (Vulkan: %d, Target FPS: %d)", useVulkan, targetFps);
    ErrorCode res = Engine::Instance().Initialize(config);
    return static_cast<jint>(res);
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeShutdown(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    LOGI("NativeBridge: Shutting down engine");
    ErrorCode res = Engine::Instance().Shutdown();
    return static_cast<jint>(res);
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeOnSurfaceCreated(
    JNIEnv* env,
    jobject /* thiz */,
    jobject surface) {
    if (!surface) {
        return static_cast<jint>(ErrorCode::ERR_CORE_INVALID_ARGUMENT);
    }
    ANativeWindow* window = ANativeWindow_fromSurface(env, surface);
    if (!window) {
        LOGE("NativeBridge: Failed to get ANativeWindow from surface");
        return static_cast<jint>(ErrorCode::ERR_RENDER_SURFACE_LOST);
    }
    LOGI("NativeBridge: Surface created");
    return static_cast<jint>(Engine::Instance().OnSurfaceCreated(window));
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeOnSurfaceChanged(
    JNIEnv* /* env */,
    jobject /* thiz */,
    jint width,
    jint height) {
    LOGI("NativeBridge: Surface changed to %dx%d", width, height);
    return static_cast<jint>(Engine::Instance().OnSurfaceChanged(width, height));
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeOnSurfaceDestroyed(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    LOGI("NativeBridge: Surface destroyed");
    return static_cast<jint>(Engine::Instance().OnSurfaceDestroyed());
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeTick(
    JNIEnv* /* env */,
    jobject /* thiz */,
    jfloat deltaTime) {
    return static_cast<jint>(Engine::Instance().Tick(deltaTime));
}

JNIEXPORT jfloat JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeGetFps(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    return Engine::Instance().GetStats().fps;
}

JNIEXPORT jfloat JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeGetFrameMs(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    return Engine::Instance().GetStats().frameMs;
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeGetDrawCalls(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    return static_cast<jint>(Engine::Instance().GetStats().drawCalls);
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeGetTriangles(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    return static_cast<jint>(Engine::Instance().GetStats().triangleCount);
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativePollNextEvent(
    JNIEnv* env,
    jobject /* thiz */,
    jintArray outData) {
    
    EngineEvent ev;
    if (!Engine::Instance().GetEventRingBuffer().Pop(ev)) {
        return JNI_FALSE;
    }

    jint buffer[5];
    buffer[0] = static_cast<jint>(ev.type);
    if (ev.type == EventType::STATS_UPDATED) {
        buffer[1] = static_cast<jint>(ev.payload.stats.fps);
        buffer[2] = static_cast<jint>(ev.payload.stats.frameMs * 10.0f);
        buffer[3] = static_cast<jint>(ev.payload.stats.drawCalls);
        buffer[4] = static_cast<jint>(ev.payload.stats.triangleCount);
    } else if (ev.type == EventType::HIERARCHY_CHANGED) {
        buffer[1] = static_cast<jint>(ev.payload.actor.actorId);
        buffer[2] = buffer[3] = buffer[4] = 0;
    } else if (ev.type == EventType::PLAY_STATE_CHANGED) {
        buffer[1] = static_cast<jint>(ev.payload.rawData[0]);
        buffer[2] = buffer[3] = buffer[4] = 0;
    } else {
        buffer[1] = buffer[2] = buffer[3] = buffer[4] = 0;
    }

    env->SetIntArrayRegion(outData, 0, 5, buffer);
    return JNI_TRUE;
}

// Scene & Undo JNI endpoints (Doc 02 §16 AC2 / Doc 15 M3)
JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeCreateActor(
    JNIEnv* env,
    jobject /* thiz */,
    jstring name,
    jint parentId) {
    
    const char* nativeName = env->GetStringUTFChars(name, nullptr);
    std::string actorName = nativeName ? nativeName : "NewActor";
    if (nativeName) {
        env->ReleaseStringUTFChars(name, nativeName);
    }

    uint32_t actorId = Engine::Instance().CreateActor(actorName, static_cast<uint32_t>(parentId));
    return static_cast<jint>(actorId);
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeDestroyActor(
    JNIEnv* /* env */,
    jobject /* thiz */,
    jint actorId) {
    return Engine::Instance().DestroyActor(static_cast<uint32_t>(actorId)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeUndo(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    return Engine::Instance().Undo() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeRedo(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    return Engine::Instance().Redo() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeGetActorCount(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    return static_cast<jint>(Engine::Instance().GetScene().GetActorCount());
}

// Instant Play Mode & Physics endpoints (Doc 06 / Doc 15 M4)
JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeStartPlay(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    LOGI("NativeBridge: StartPlay invoked");
    return static_cast<jint>(Engine::Instance().StartPlay());
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativePausePlay(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    LOGI("NativeBridge: PausePlay invoked");
    return static_cast<jint>(Engine::Instance().PausePlay());
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeStopPlay(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    LOGI("NativeBridge: StopPlay invoked");
    return static_cast<jint>(Engine::Instance().StopPlay());
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeIsPlaying(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    return Engine::Instance().IsPlaying() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeIsPaused(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    return Engine::Instance().IsPaused() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeSetVehicleInput(
    JNIEnv* /* env */,
    jobject /* thiz */,
    jfloat throttle,
    jfloat steer,
    jfloat brake,
    jboolean handbrake) {
    Engine::Instance().SetVehicleInput(throttle, steer, brake, handbrake == JNI_TRUE);
}

JNIEXPORT jfloat JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeGetVehicleSpeedKmh(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    if (auto* vehicle = Engine::Instance().GetActiveVehicle()) {
        return vehicle->GetSpeedKmh();
    }
    return 0.0f;
}

JNIEXPORT jfloat JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeGetVehicleRpm(
    JNIEnv* /* env */,
    jobject /* thiz */) {
    if (auto* vehicle = Engine::Instance().GetActiveVehicle()) {
        return vehicle->GetRpm();
    }
    return 0.0f;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeRaycast(
    JNIEnv* env,
    jobject /* thiz */,
    jfloat ox, jfloat oy, jfloat oz,
    jfloat dx, jfloat dy, jfloat dz,
    jfloat maxDist,
    jfloatArray outHitData) {
    
    qivforge::physics::RayHit hit = Engine::Instance().GetPhysicsWorld().Raycast(
        qivforge::physics::Vec3{ox, oy, oz},
        qivforge::physics::Vec3{dx, dy, dz},
        maxDist
    );

    if (!hit.hasHit) return JNI_FALSE;

    jfloat buffer[8];
    buffer[0] = 1.0f;
    buffer[1] = hit.point.x;
    buffer[2] = hit.point.y;
    buffer[3] = hit.point.z;
    buffer[4] = hit.normal.x;
    buffer[5] = hit.normal.y;
    buffer[6] = hit.normal.z;
    buffer[7] = hit.distance;

    env->SetFloatArrayRegion(outHitData, 0, 8, buffer);
    return JNI_TRUE;
}

// Scripting JNI Methods (Doc 08 & Milestone M5)
JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeCompileScript(
    JNIEnv* env,
    jobject /* thiz */,
    jstring scriptSource,
    jobjectArray /* outDiagnostics */) {
    
    if (!scriptSource) return JNI_FALSE;
    const char* srcChars = env->GetStringUTFChars(scriptSource, nullptr);
    std::string source = srcChars ? srcChars : "";
    if (srcChars) env->ReleaseStringUTFChars(scriptSource, srcChars);

    qivforge::script::Lexer lexer(source);
    auto tokens = lexer.Tokenize();
    qivforge::script::Parser parser(tokens);
    auto ast = parser.Parse();

    if (parser.HasErrors()) {
        LOGE("NativeBridge: Script syntax errors encountered");
        return JNI_FALSE;
    }

    qivforge::script::Compiler compiler(*ast);
    auto module = compiler.Compile();

    if (compiler.HasErrors()) {
        LOGE("NativeBridge: Script semantic/compiler errors encountered");
        return JNI_FALSE;
    }

    LOGI("NativeBridge: Script compiled successfully (Class: %s, Functions: %zu, Fields: %zu)",
         module->className.c_str(), module->functions.size(), module->exportedFields.size());
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeAttachScript(
    JNIEnv* env,
    jobject /* thiz */,
    jint actorId,
    jstring scriptSource) {
    
    if (!scriptSource) return JNI_FALSE;
    const char* srcChars = env->GetStringUTFChars(scriptSource, nullptr);
    std::string source = srcChars ? srcChars : "";
    if (srcChars) env->ReleaseStringUTFChars(scriptSource, srcChars);

    qivforge::script::Lexer lexer(source);
    auto tokens = lexer.Tokenize();
    qivforge::script::Parser parser(tokens);
    auto ast = parser.Parse();
    if (parser.HasErrors()) return JNI_FALSE;

    qivforge::script::Compiler compiler(*ast);
    auto module = std::shared_ptr<qivforge::script::BytecodeModule>(compiler.Compile().release());
    if (compiler.HasErrors() || !module) return JNI_FALSE;

    auto instance = std::make_shared<qivforge::script::ScriptInstance>(static_cast<uint32_t>(actorId), module);
    s_scriptInstances[static_cast<uint32_t>(actorId)] = instance;
    s_qvm.RegisterValidHandle(static_cast<uint32_t>(actorId), 1);

    instance->OnAwake(s_qvm);
    instance->OnStart(s_qvm);
    LOGI("NativeBridge: Script attached to actor %d", actorId);
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeHotReloadScript(
    JNIEnv* env,
    jobject /* thiz */,
    jint actorId,
    jstring newSource) {
    
    auto it = s_scriptInstances.find(static_cast<uint32_t>(actorId));
    if (it == s_scriptInstances.end()) return JNI_FALSE;

    if (!newSource) return JNI_FALSE;
    const char* srcChars = env->GetStringUTFChars(newSource, nullptr);
    std::string source = srcChars ? srcChars : "";
    if (srcChars) env->ReleaseStringUTFChars(newSource, srcChars);

    qivforge::script::Lexer lexer(source);
    auto tokens = lexer.Tokenize();
    qivforge::script::Parser parser(tokens);
    auto ast = parser.Parse();
    if (parser.HasErrors()) return JNI_FALSE;

    qivforge::script::Compiler compiler(*ast);
    auto newModule = std::shared_ptr<qivforge::script::BytecodeModule>(compiler.Compile().release());
    if (compiler.HasErrors() || !newModule) return JNI_FALSE;

    bool success = it->second->HotReload(newModule);
    LOGI("NativeBridge: Script hot reloaded for actor %d (Success: %d)", actorId, success);
    return success ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jdouble JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeGetScriptFieldValue(
    JNIEnv* env,
    jobject /* thiz */,
    jint actorId,
    jstring fieldName) {
    
    auto it = s_scriptInstances.find(static_cast<uint32_t>(actorId));
    if (it == s_scriptInstances.end() || !fieldName) return 0.0;

    const char* nameChars = env->GetStringUTFChars(fieldName, nullptr);
    std::string name = nameChars ? nameChars : "";
    if (nameChars) env->ReleaseStringUTFChars(fieldName, nameChars);

    return it->second->GetFieldValue(name);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeSetScriptFieldValue(
    JNIEnv* env,
    jobject /* thiz */,
    jint actorId,
    jstring fieldName,
    jdouble value) {
    
    auto it = s_scriptInstances.find(static_cast<uint32_t>(actorId));
    if (it == s_scriptInstances.end() || !fieldName) return;

    const char* nameChars = env->GetStringUTFChars(fieldName, nullptr);
    std::string name = nameChars ? nameChars : "";
    if (nameChars) env->ReleaseStringUTFChars(fieldName, nameChars);

    it->second->SetFieldValue(name, value);
}

// =========================================================================
// Map Editor Runtime & OpenGL ES 3.0 Renderer JNI Endpoints
// =========================================================================

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapInitDefault(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().InitializeDefaultMap();
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapOnGlSurfaceCreated(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().OnGlSurfaceCreated();
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapOnGlSurfaceChanged(
    JNIEnv*, jobject, jint width, jint height) {
    qivforge::mapeditor::MapEditorRuntime::Instance().OnGlSurfaceChanged(width, height);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapOnGlSurfaceDestroyed(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().OnGlSurfaceDestroyed();
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapOnGlDrawFrame(
    JNIEnv*, jobject, jfloat deltaTime) {
    qivforge::mapeditor::MapEditorRuntime::Instance().OnGlDrawFrame(deltaTime);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetStats(
    JNIEnv* env, jobject, jfloatArray outFloats, jintArray outInts) {
    auto stats = qivforge::mapeditor::MapEditorRuntime::Instance().GetStats();
    if (outFloats && env->GetArrayLength(outFloats) >= 2) {
        jfloat f[2] = {stats.fps, stats.frameMs};
        env->SetFloatArrayRegion(outFloats, 0, 2, f);
    }
    if (outInts && env->GetArrayLength(outInts) >= 4) {
        jint i[4] = {
            static_cast<jint>(stats.drawCalls),
            static_cast<jint>(stats.triangleCount),
            static_cast<jint>(stats.loadedChunks),
            static_cast<jint>(stats.propCount)
        };
        env->SetIntArrayRegion(outInts, 0, 4, i);
    }
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetToolMode(
    JNIEnv*, jobject, jint mode) {
    qivforge::mapeditor::MapEditorRuntime::Instance().SetToolMode(
        static_cast<qivforge::mapeditor::EditorToolMode>(mode));
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetBrush(
    JNIEnv*, jobject, jint sculptTool, jfloat radiusMeters, jfloat strength,
    jint falloff, jint paintLayer, jint brushShape) {
    qivforge::mapeditor::MapEditorRuntime::Instance().SetBrushSettings(
        sculptTool, radiusMeters, strength, falloff, paintLayer, brushShape);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetStampSettings(
    JNIEnv*, jobject, jint stampShape, jfloat radiusMeters, jfloat heightMeters, jfloat rotationDeg) {
    qivforge::mapeditor::MapEditorRuntime::Instance().SetStampSettings(
        stampShape, radiusMeters, heightMeters, rotationDeg);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetPerfSettings(
    JNIEnv*, jobject, jboolean lowPoly, jboolean lowRam,
    jboolean cameraLock, jint targetFps, jfloat drawDistMeters) {
    qivforge::mapeditor::MapPerfSettings perf;
    perf.lowPolyPreview = (lowPoly == JNI_TRUE);
    perf.lowRamSafeMode = (lowRam == JNI_TRUE);
    perf.cameraLockDuringPaint = (cameraLock == JNI_TRUE);
    perf.targetFps = targetFps;
    perf.drawDistanceMeters = drawDistMeters;
    qivforge::mapeditor::MapEditorRuntime::Instance().SetPerfSettings(perf);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetVisualSettings(
    JNIEnv*, jobject, jboolean wireframe, jboolean collisionHeatmap,
    jboolean gridSnap, jfloat gridSnapMeters, jfloat maxSlopeDeg,
    jfloat sunElevDeg, jfloat sunAzimDeg, jfloat fogDensity) {
    qivforge::mapeditor::MapVisualSettings vs;
    vs.wireframe = (wireframe == JNI_TRUE);
    vs.collisionHeatmap = (collisionHeatmap == JNI_TRUE);
    vs.gridSnapEnabled = (gridSnap == JNI_TRUE);
    vs.gridSnapMeters = gridSnapMeters;
    vs.maxWalkableSlopeDeg = maxSlopeDeg;
    vs.sunElevationDeg = sunElevDeg;
    vs.sunAzimuthDeg = sunAzimDeg;
    vs.fogDensity = fogDensity;
    qivforge::mapeditor::MapEditorRuntime::Instance().SetVisualSettings(vs);
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapImportHeightmap(
    JNIEnv* env, jobject, jfloatArray normalizedHeights, jint width, jint height,
    jfloat worldSizeMeters, jfloat minHeight, jfloat maxHeight, jboolean applyGaussianSmooth) {
    if (!normalizedHeights || width < 2 || height < 2) return JNI_FALSE;
    jsize len = env->GetArrayLength(normalizedHeights);
    if (len < width * height) return JNI_FALSE;

    jfloat* ptr = env->GetFloatArrayElements(normalizedHeights, nullptr);
    if (!ptr) return JNI_FALSE;
    bool ok = qivforge::mapeditor::MapEditorRuntime::Instance().ImportHeightmapGrid(
        ptr, width, height, worldSizeMeters, minHeight, maxHeight, applyGaussianSmooth == JNI_TRUE);
    env->ReleaseFloatArrayElements(normalizedHeights, ptr, JNI_ABORT);
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapResetSample(
    JNIEnv*, jobject, jfloat worldSizeMeters) {
    qivforge::mapeditor::MapEditorRuntime::Instance().ResetSampleMap(worldSizeMeters);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapOrbitCamera(
    JNIEnv*, jobject, jfloat dYawDeg, jfloat dPitchDeg) {
    qivforge::mapeditor::MapEditorRuntime::Instance().OrbitCamera(dYawDeg, dPitchDeg);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapPanCamera(
    JNIEnv*, jobject, jfloat dNormX, jfloat dNormY) {
    qivforge::mapeditor::MapEditorRuntime::Instance().PanCamera(dNormX, dNormY);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapZoomCamera(
    JNIEnv*, jobject, jfloat scaleFactor) {
    qivforge::mapeditor::MapEditorRuntime::Instance().ZoomCamera(scaleFactor);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapFocusCenter(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().FocusCameraOnCenter();
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapFocusIslandOverview(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().FocusCameraOnIslandOverview();
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapFocusSelected(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().FocusCameraOnSelected();
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapDoubleTapFocus(
    JNIEnv*, jobject, jfloat normX, jfloat normY) {
    qivforge::mapeditor::MapEditorRuntime::Instance().DoubleTapFocus(normX, normY);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetCamera(
    JNIEnv* env, jobject, jfloatArray outCam) {
    if (!outCam || env->GetArrayLength(outCam) < 6) return;
    float buf[6];
    qivforge::mapeditor::MapEditorRuntime::Instance().GetCameraState(buf);
    env->SetFloatArrayRegion(outCam, 0, 6, buf);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetCamera(
    JNIEnv* env, jobject, jfloatArray camParams) {
    if (!camParams || env->GetArrayLength(camParams) < 6) return;
    float buf[6];
    env->GetFloatArrayRegion(camParams, 0, 6, buf);
    qivforge::mapeditor::MapEditorRuntime::Instance().SetCameraState(buf);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapTouchDown(
    JNIEnv*, jobject, jfloat normX, jfloat normY) {
    qivforge::mapeditor::MapEditorRuntime::Instance().OnTouchDown(normX, normY);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapTouchMove(
    JNIEnv*, jobject, jfloat normX, jfloat normY, jfloat dNormX, jfloat dNormY, jfloat dt) {
    qivforge::mapeditor::MapEditorRuntime::Instance().OnTouchMove(normX, normY, dNormX, dNormY, dt);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapTouchUp(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().OnTouchUp();
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapTouchTap(
    JNIEnv*, jobject, jfloat normX, jfloat normY) {
    qivforge::mapeditor::MapEditorRuntime::Instance().OnTouchTap(normX, normY);
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapUndo(JNIEnv*, jobject) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().Undo() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapRedo(JNIEnv*, jobject) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().Redo() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapCanUndo(JNIEnv*, jobject) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().CanUndo() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapCanRedo(JNIEnv*, jobject) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().CanRedo() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapRegisterGltfModel(
    JNIEnv* env, jobject, jstring assetId, jstring displayName, jbyteArray bytes, jboolean isGlb) {
    std::string id = JStringToStd(env, assetId);
    std::string name = JStringToStd(env, displayName);
    if (!bytes) return env->NewStringUTF("Empty model buffer");
    jsize len = env->GetArrayLength(bytes);
    if (len <= 0) return env->NewStringUTF("Empty file");

    jbyte* ptr = env->GetByteArrayElements(bytes, nullptr);
    if (!ptr) return env->NewStringUTF("Failed to access buffer");

    std::string err;
    bool ok = qivforge::mapeditor::MapEditorRuntime::Instance().RegisterGltfModel(
        id, name, reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len),
        isGlb == JNI_TRUE, err);
    env->ReleaseByteArrayElements(bytes, ptr, JNI_ABORT);

    return env->NewStringUTF(ok ? "OK" : (err.empty() ? "Invalid glTF/GLB" : err.c_str()));
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetModelTextureCount(
    JNIEnv* env, jobject, jstring assetId) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().GetModelTextureCount(JStringToStd(env, assetId));
}

JNIEXPORT jbyteArray JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetModelTextureEncoded(
    JNIEnv* env, jobject, jstring assetId, jint texIdx) {
    std::vector<uint8_t> bytes;
    if (!qivforge::mapeditor::MapEditorRuntime::Instance().GetModelTextureEncoded(
            JStringToStd(env, assetId), texIdx, bytes)) {
        return nullptr;
    }
    jbyteArray arr = env->NewByteArray(static_cast<jsize>(bytes.size()));
    if (arr) {
        env->SetByteArrayRegion(arr, 0, static_cast<jsize>(bytes.size()),
                                reinterpret_cast<const jbyte*>(bytes.data()));
    }
    return arr;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetModelTextureRgba(
    JNIEnv* env, jobject, jstring assetId, jint texIdx, jint width, jint height, jbyteArray rgbaBytes) {
    if (!rgbaBytes) return JNI_FALSE;
    jsize len = env->GetArrayLength(rgbaBytes);
    jbyte* ptr = env->GetByteArrayElements(rgbaBytes, nullptr);
    if (!ptr) return JNI_FALSE;
    bool ok = qivforge::mapeditor::MapEditorRuntime::Instance().SetModelTextureRgba(
        JStringToStd(env, assetId), texIdx, width, height,
        reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
    env->ReleaseByteArrayElements(rgbaBytes, ptr, JNI_ABORT);
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetModelAnimCount(
    JNIEnv* env, jobject, jstring assetId) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().GetModelAnimationCount(JStringToStd(env, assetId));
}

JNIEXPORT jstring JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetModelAnimName(
    JNIEnv* env, jobject, jstring assetId, jint animIdx) {
    std::string n = qivforge::mapeditor::MapEditorRuntime::Instance().GetModelAnimationName(
        JStringToStd(env, assetId), animIdx);
    return env->NewStringUTF(n.c_str());
}

JNIEXPORT jfloat JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetModelAnimDuration(
    JNIEnv* env, jobject, jstring assetId, jint animIdx) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().GetModelAnimationDuration(
        JStringToStd(env, assetId), animIdx);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetActivePlacementAsset(
    JNIEnv* env, jobject, jstring assetId) {
    qivforge::mapeditor::MapEditorRuntime::Instance().SetActivePlacementAsset(JStringToStd(env, assetId));
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapPlacePropAt(
    JNIEnv* env, jobject, jstring assetId, jfloat x, jfloat z) {
    return static_cast<jint>(qivforge::mapeditor::MapEditorRuntime::Instance().PlacePropAt(
        JStringToStd(env, assetId), x, z));
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSelectProp(
    JNIEnv*, jobject, jint propId) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().SelectProp(static_cast<uint32_t>(propId))
        ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetSelectedPropId(JNIEnv*, jobject) {
    return static_cast<jint>(qivforge::mapeditor::MapEditorRuntime::Instance().GetSelectedPropId());
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapUpdateSelectedPropTransform(
    JNIEnv*, jobject, jfloat px, jfloat py, jfloat pz,
    jfloat rx, jfloat ry, jfloat rz, jfloat sx, jfloat sy, jfloat sz) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().UpdateSelectedPropTransform(
        px, py, pz, rx, ry, rz, sx, sy, sz) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSnapSelectedPropToTerrain(JNIEnv*, jobject) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().SnapSelectedPropToTerrain()
        ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapDeleteSelectedProp(JNIEnv*, jobject) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().DeleteSelectedProp()
        ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetSelectedPropAnim(
    JNIEnv*, jobject, jint animIdx, jboolean playing, jboolean loop, jfloat timeSec) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().SetSelectedPropAnimation(
        animIdx, playing == JNI_TRUE, loop == JNI_TRUE, timeSec) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetPropVisible(
    JNIEnv*, jobject, jint propId, jboolean visible) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().SetPropVisible(
        static_cast<uint32_t>(propId), visible == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetPropLocked(
    JNIEnv*, jobject, jint propId, jboolean locked) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().SetPropLocked(
        static_cast<uint32_t>(propId), locked == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapRenameProp(
    JNIEnv* env, jobject, jint propId, jstring newName) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().RenameProp(
        static_cast<uint32_t>(propId), JStringToStd(env, newName)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapDuplicateProp(
    JNIEnv*, jobject, jint propId) {
    return static_cast<jint>(qivforge::mapeditor::MapEditorRuntime::Instance().DuplicateProp(
        static_cast<uint32_t>(propId)));
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapDeletePropById(
    JNIEnv*, jobject, jint propId) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().DeletePropById(
        static_cast<uint32_t>(propId)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetPropsJson(JNIEnv* env, jobject) {
    auto props = qivforge::mapeditor::MapEditorRuntime::Instance().GetAllProps();
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(4) << "[";
    for (size_t i = 0; i < props.size(); ++i) {
        const auto& p = props[i];
        if (i > 0) ss << ",";
        ss << "{\"id\":" << p.id
           << ",\"parentId\":" << p.parentId
           << ",\"assetId\":\"" << EscapeJsonStr(p.assetId) << "\""
           << ",\"name\":\"" << EscapeJsonStr(p.name) << "\""
           << ",\"category\":\"" << EscapeJsonStr(p.category) << "\""
           << ",\"visible\":" << (p.visible ? "true" : "false")
           << ",\"locked\":" << (p.locked ? "true" : "false")
           << ",\"pos\":[" << p.pos[0] << "," << p.pos[1] << "," << p.pos[2] << "]"
           << ",\"rot\":[" << p.rot[0] << "," << p.rot[1] << "," << p.rot[2] << "]"
           << ",\"scale\":[" << p.scale[0] << "," << p.scale[1] << "," << p.scale[2] << "]"
           << ",\"animIndex\":" << p.activeAnimIndex
           << ",\"animPlaying\":" << (p.animPlaying ? "true" : "false")
           << ",\"animLoop\":" << (p.animLoop ? "true" : "false")
           << ",\"animTime\":" << p.animTime
           << "}";
    }
    ss << "]";
    return env->NewStringUTF(ss.str().c_str());
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapClearProps(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().ClearAllProps();
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapAddRestoredProp(
    JNIEnv* env, jobject, jint id, jint parentId, jstring assetId, jstring name, jstring category,
    jboolean visible, jboolean locked,
    jfloat px, jfloat py, jfloat pz,
    jfloat rx, jfloat ry, jfloat rz,
    jfloat sx, jfloat sy, jfloat sz,
    jint animIdx, jboolean animPlaying, jboolean animLoop, jfloat animTime) {
    qivforge::mapeditor::PropInstance p;
    p.id = static_cast<uint32_t>(std::max(1, id));
    p.parentId = static_cast<uint32_t>(std::max(0, parentId));
    p.assetId = JStringToStd(env, assetId);
    p.name = JStringToStd(env, name);
    std::string cat = JStringToStd(env, category);
    p.category = cat.empty() ? "Props" : cat;
    p.visible = (visible == JNI_TRUE);
    p.locked = (locked == JNI_TRUE);
    p.pos[0] = px; p.pos[1] = py; p.pos[2] = pz;
    p.rot[0] = rx; p.rot[1] = ry; p.rot[2] = rz;
    p.scale[0] = sx; p.scale[1] = sy; p.scale[2] = sz;
    p.activeAnimIndex = animIdx;
    p.animPlaying = (animPlaying == JNI_TRUE);
    p.animLoop = (animLoop == JNI_TRUE);
    p.animTime = animTime;

    auto& rt = qivforge::mapeditor::MapEditorRuntime::Instance();
    auto list = rt.GetAllProps();
    list.push_back(p);
    rt.RestorePropsFromList(list);
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapExportCompactTerrain(
    JNIEnv* env, jobject, jint gridRes, jint splatRes,
    jshortArray outHeights, jbyteArray outSplats, jfloatArray outMeta) {
    std::vector<uint16_t> heights;
    std::vector<uint8_t> splats;
    float ws = 2450.0f, minH = -20.0f, maxH = 250.0f;
    if (!qivforge::mapeditor::MapEditorRuntime::Instance().ExportCompactTerrainState(
            gridRes, splatRes, heights, splats, ws, minH, maxH)) {
        return JNI_FALSE;
    }
    if (!outHeights || env->GetArrayLength(outHeights) < static_cast<jsize>(heights.size()) ||
        !outSplats || env->GetArrayLength(outSplats) < static_cast<jsize>(splats.size())) {
        return JNI_FALSE;
    }
    env->SetShortArrayRegion(outHeights, 0, static_cast<jsize>(heights.size()),
                             reinterpret_cast<const jshort*>(heights.data()));
    env->SetByteArrayRegion(outSplats, 0, static_cast<jsize>(splats.size()),
                            reinterpret_cast<const jbyte*>(splats.data()));
    if (outMeta && env->GetArrayLength(outMeta) >= 3) {
        jfloat meta[3] = {ws, minH, maxH};
        env->SetFloatArrayRegion(outMeta, 0, 3, meta);
    }
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapImportCompactTerrain(
    JNIEnv* env, jobject, jint gridRes, jint splatRes,
    jshortArray heights, jbyteArray splats, jfloat worldSize, jfloat minH, jfloat maxH) {
    if (!heights || !splats) return JNI_FALSE;
    jsize hLen = env->GetArrayLength(heights);
    jsize sLen = env->GetArrayLength(splats);
    jshort* hPtr = env->GetShortArrayElements(heights, nullptr);
    jbyte* sPtr = env->GetByteArrayElements(splats, nullptr);
    bool ok = false;
    if (hPtr && sPtr) {
        ok = qivforge::mapeditor::MapEditorRuntime::Instance().ImportCompactTerrainState(
            gridRes, splatRes,
            reinterpret_cast<const uint16_t*>(hPtr), static_cast<size_t>(hLen),
            reinterpret_cast<const uint8_t*>(sPtr), static_cast<size_t>(sLen),
            worldSize, minH, maxH);
    }
    if (hPtr) env->ReleaseShortArrayElements(heights, hPtr, JNI_ABORT);
    if (sPtr) env->ReleaseByteArrayElements(splats, sPtr, JNI_ABORT);
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapExportObj(
    JNIEnv* env, jobject, jstring path, jint lodStep, jboolean includeVertexColors) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().ExportTerrainObj(
        JStringToStd(env, path), lodStep, includeVertexColors == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapExportGlb(
    JNIEnv* env, jobject, jstring path, jint lodStep, jboolean includeVertexColors) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().ExportTerrainGlb(
        JStringToStd(env, path), lodStep, includeVertexColors == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapClearRuler(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().ClearRulerPoints();
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetRulerState(
    JNIEnv* env, jobject, jfloatArray outData) {
    if (!outData || env->GetArrayLength(outData) < 11) return;
    float buf[11];
    qivforge::mapeditor::MapEditorRuntime::Instance().GetRulerState(buf);
    env->SetFloatArrayRegion(outData, 0, 11, buf);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetPlacementOptions(
    JNIEnv*, jobject, jboolean randomRotScale, jboolean autoAlignSlope, jboolean multiSelectMode) {
    qivforge::mapeditor::MapEditorRuntime::Instance().SetPlacementOptions(
        randomRotScale == JNI_TRUE, autoAlignSlope == JNI_TRUE, multiSelectMode == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSelectPropsByIds(
    JNIEnv* env, jobject, jintArray ids) {
    std::vector<uint32_t> vec;
    if (ids) {
        jsize n = env->GetArrayLength(ids);
        jint* ptr = env->GetIntArrayElements(ids, nullptr);
        if (ptr) {
            vec.reserve(static_cast<size_t>(n));
            for (jsize i = 0; i < n; ++i) {
                if (ptr[i] > 0) vec.push_back(static_cast<uint32_t>(ptr[i]));
            }
            env->ReleaseIntArrayElements(ids, ptr, JNI_ABORT);
        }
    }
    qivforge::mapeditor::MapEditorRuntime::Instance().SelectPropsByIds(vec);
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapTogglePropSelection(
    JNIEnv*, jobject, jint propId) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().TogglePropSelection(
        static_cast<uint32_t>(propId)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSelectPropsInRect(
    JNIEnv*, jobject, jfloat minX, jfloat minY, jfloat maxX, jfloat maxY, jboolean additive) {
    return static_cast<jint>(qivforge::mapeditor::MapEditorRuntime::Instance().SelectPropsInScreenRect(
        minX, minY, maxX, maxY, additive == JNI_TRUE));
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapClearPropSelection(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().ClearPropSelection();
}

JNIEXPORT jintArray JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetSelectedPropIds(JNIEnv* env, jobject) {
    auto ids = qivforge::mapeditor::MapEditorRuntime::Instance().GetSelectedPropIds();
    jintArray arr = env->NewIntArray(static_cast<jsize>(ids.size()));
    if (arr && !ids.empty()) {
        std::vector<jint> tmp(ids.size());
        for (size_t i = 0; i < ids.size(); ++i) tmp[i] = static_cast<jint>(ids[i]);
        env->SetIntArrayRegion(arr, 0, static_cast<jsize>(tmp.size()), tmp.data());
    }
    return arr;
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapDuplicateSelectedGroup(
    JNIEnv*, jobject, jfloat offsetX, jfloat offsetZ) {
    return static_cast<jint>(qivforge::mapeditor::MapEditorRuntime::Instance().DuplicateSelectedGroup(
        offsetX, offsetZ));
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapDeleteSelectedGroup(JNIEnv*, jobject) {
    return static_cast<jint>(qivforge::mapeditor::MapEditorRuntime::Instance().DeleteSelectedGroup());
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSnapSelectedPropsToTerrain(
    JNIEnv*, jobject, jboolean alignToSlope) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().SnapSelectedPropsToTerrain(
        alignToSlope == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapRotateSelectedGroupY(
    JNIEnv*, jobject, jfloat deltaDeg) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().RotateSelectedGroupY(deltaDeg)
        ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapScaleSelectedGroup(
    JNIEnv*, jobject, jfloat factor) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().ScaleSelectedGroup(factor)
        ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSaveSelectionAsPrefab(
    JNIEnv* env, jobject, jstring prefabId, jstring prefabName) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().SaveSelectionAsPrefab(
        JStringToStd(env, prefabId), JStringToStd(env, prefabName)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapPlacePrefabAt(
    JNIEnv* env, jobject, jstring prefabId, jfloat worldX, jfloat worldZ, jboolean atCameraTarget) {
    auto& rt = qivforge::mapeditor::MapEditorRuntime::Instance();
    float px = worldX, pz = worldZ;
    if (atCameraTarget == JNI_TRUE) {
        float cam[6];
        rt.GetCameraState(cam);
        px = cam[0];
        pz = cam[2];
    }
    return static_cast<jint>(rt.PlacePrefabAt(JStringToStd(env, prefabId), px, pz));
}

JNIEXPORT jstring JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetPrefabsJson(JNIEnv* env, jobject) {
    auto prefabs = qivforge::mapeditor::MapEditorRuntime::Instance().GetPrefabs();
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(4) << "[";
    for (size_t i = 0; i < prefabs.size(); ++i) {
        const auto& pf = prefabs[i];
        if (i > 0) ss << ",";
        ss << "{\"id\":\"" << EscapeJsonStr(pf.id) << "\""
           << ",\"name\":\"" << EscapeJsonStr(pf.name) << "\""
           << ",\"items\":[";
        for (size_t j = 0; j < pf.items.size(); ++j) {
            const auto& it = pf.items[j];
            if (j > 0) ss << ",";
            ss << "{\"assetId\":\"" << EscapeJsonStr(it.assetId) << "\""
               << ",\"name\":\"" << EscapeJsonStr(it.name) << "\""
               << ",\"category\":\"" << EscapeJsonStr(it.category) << "\""
               << ",\"relPos\":[" << it.relPos[0] << "," << it.relPos[1] << "," << it.relPos[2] << "]"
               << ",\"rot\":[" << it.rot[0] << "," << it.rot[1] << "," << it.rot[2] << "]"
               << ",\"scale\":[" << it.scale[0] << "," << it.scale[1] << "," << it.scale[2] << "]}";
        }
        ss << "]}";
    }
    ss << "]";
    return env->NewStringUTF(ss.str().c_str());
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapClearPrefabs(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().RestorePrefabs({});
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapAddRestoredPrefab(
    JNIEnv* env, jobject, jstring prefabId, jstring prefabName,
    jobjectArray assetIds, jobjectArray names, jobjectArray categories,
    jfloatArray relPos3, jfloatArray rots3, jfloatArray scales3) {
    if (!assetIds || !relPos3 || !rots3 || !scales3) return;
    jsize count = env->GetArrayLength(assetIds);
    if (count <= 0) return;

    jfloat* rp = env->GetFloatArrayElements(relPos3, nullptr);
    jfloat* rt = env->GetFloatArrayElements(rots3, nullptr);
    jfloat* sc = env->GetFloatArrayElements(scales3, nullptr);
    jsize rpLen = env->GetArrayLength(relPos3);
    jsize rtLen = env->GetArrayLength(rots3);
    jsize scLen = env->GetArrayLength(scales3);

    qivforge::mapeditor::CompoundPrefab pf;
    pf.id = JStringToStd(env, prefabId);
    pf.name = JStringToStd(env, prefabName);
    if (rp && rt && sc) {
        for (jsize i = 0; i < count; ++i) {
            if (i * 3 + 2 >= rpLen || i * 3 + 2 >= rtLen || i * 3 + 2 >= scLen) break;
            qivforge::mapeditor::CompoundPrefabItem item;
            auto jAsset = static_cast<jstring>(env->GetObjectArrayElement(assetIds, i));
            item.assetId = JStringToStd(env, jAsset);
            if (jAsset) env->DeleteLocalRef(jAsset);
            if (names && i < env->GetArrayLength(names)) {
                auto jName = static_cast<jstring>(env->GetObjectArrayElement(names, i));
                item.name = JStringToStd(env, jName);
                if (jName) env->DeleteLocalRef(jName);
            }
            if (categories && i < env->GetArrayLength(categories)) {
                auto jCat = static_cast<jstring>(env->GetObjectArrayElement(categories, i));
                item.category = JStringToStd(env, jCat);
                if (jCat) env->DeleteLocalRef(jCat);
            }
            item.relPos[0] = rp[i * 3 + 0]; item.relPos[1] = rp[i * 3 + 1]; item.relPos[2] = rp[i * 3 + 2];
            item.rot[0] = rt[i * 3 + 0]; item.rot[1] = rt[i * 3 + 1]; item.rot[2] = rt[i * 3 + 2];
            item.scale[0] = sc[i * 3 + 0]; item.scale[1] = sc[i * 3 + 1]; item.scale[2] = sc[i * 3 + 2];
            pf.items.push_back(std::move(item));
        }
    }
    if (rp) env->ReleaseFloatArrayElements(relPos3, rp, JNI_ABORT);
    if (rt) env->ReleaseFloatArrayElements(rots3, rt, JNI_ABORT);
    if (sc) env->ReleaseFloatArrayElements(scales3, sc, JNI_ABORT);

    auto& runtime = qivforge::mapeditor::MapEditorRuntime::Instance();
    auto list = runtime.GetPrefabs();
    list.push_back(std::move(pf));
    runtime.RestorePrefabs(list);
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapDeletePrefab(
    JNIEnv* env, jobject, jstring prefabId) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().DeletePrefab(
        JStringToStd(env, prefabId)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSmoothTerrainGaussian(
    JNIEnv*, jobject, jint passes) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().SmoothTerrainGaussian(passes)
        ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapApplyStampAt(
    JNIEnv*, jobject, jfloat worldX, jfloat worldZ, jboolean atCameraTarget) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().ApplyStampAt(
        worldX, worldZ, atCameraTarget == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetLayerCustomTextureRgba(
    JNIEnv* env, jobject, jint layerIdx, jint width, jint height, jbyteArray rgbaBytes) {
    if (!rgbaBytes || width <= 0 || height <= 0) return JNI_FALSE;
    jsize len = env->GetArrayLength(rgbaBytes);
    jbyte* ptr = env->GetByteArrayElements(rgbaBytes, nullptr);
    bool ok = false;
    if (ptr) {
        ok = qivforge::mapeditor::MapEditorRuntime::Instance().SetLayerCustomTextureRgba(
            layerIdx, width, height, reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        env->ReleaseByteArrayElements(rgbaBytes, ptr, JNI_ABORT);
    }
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapResetLayerCustomTexture(
    JNIEnv*, jobject, jint layerIdx) {
    qivforge::mapeditor::MapEditorRuntime::Instance().ResetLayerCustomTexture(layerIdx);
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapHasCustomLayerTexture(
    JNIEnv*, jobject, jint layerIdx) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().HasCustomLayerTexture(layerIdx)
        ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetRoadSettings(
    JNIEnv*, jobject, jfloat widthMeters, jboolean autoFlatten) {
    qivforge::mapeditor::MapEditorRuntime::Instance().SetRoadSettings(
        widthMeters, autoFlatten == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapStartNewRoad(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().StartNewRoadSpline();
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapUndoLastRoadPoint(JNIEnv*, jobject) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().UndoLastRoadPoint()
        ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapFlattenActiveRoad(JNIEnv*, jobject) {
    return qivforge::mapeditor::MapEditorRuntime::Instance().FlattenTerrainAlongActiveRoad()
        ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapClearRoads(JNIEnv*, jobject) {
    qivforge::mapeditor::MapEditorRuntime::Instance().ClearAllRoads();
}

JNIEXPORT jstring JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetRoadsJson(JNIEnv* env, jobject) {
    auto roads = qivforge::mapeditor::MapEditorRuntime::Instance().GetRoads();
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(4) << "[";
    for (size_t i = 0; i < roads.size(); ++i) {
        const auto& r = roads[i];
        if (i > 0) ss << ",";
        ss << "{\"id\":" << r.id
           << ",\"name\":\"" << EscapeJsonStr(r.name) << "\""
           << ",\"width\":" << r.widthMeters
           << ",\"autoFlatten\":" << (r.autoFlatten ? "true" : "false")
           << ",\"points\":[";
        for (size_t k = 0; k < r.points.size(); ++k) {
            if (k > 0) ss << ",";
            ss << r.points[k].x << "," << r.points[k].y << "," << r.points[k].z;
        }
        ss << "]}";
    }
    ss << "]";
    return env->NewStringUTF(ss.str().c_str());
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapAddRestoredRoad(
    JNIEnv* env, jobject, jint id, jstring name, jfloat widthMeters, jboolean autoFlatten, jfloatArray ptsXYZ) {
    qivforge::mapeditor::RoadSpline road;
    road.id = static_cast<uint32_t>(std::max(1, id));
    road.name = JStringToStd(env, name);
    road.widthMeters = widthMeters;
    road.autoFlatten = (autoFlatten == JNI_TRUE);
    if (ptsXYZ) {
        jsize n = env->GetArrayLength(ptsXYZ);
        jfloat* ptr = env->GetFloatArrayElements(ptsXYZ, nullptr);
        if (ptr) {
            for (jsize i = 0; i + 2 < n; i += 3) {
                qivforge::terrain::SplinePoint pt;
                pt.x = ptr[i + 0]; pt.y = ptr[i + 1]; pt.z = ptr[i + 2];
                road.points.push_back(pt);
            }
            env->ReleaseFloatArrayElements(ptsXYZ, ptr, JNI_ABORT);
        }
    }
    auto& rt = qivforge::mapeditor::MapEditorRuntime::Instance();
    auto list = rt.GetRoads();
    list.push_back(std::move(road));
    rt.RestoreRoads(list);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetWaterSettings(
    JNIEnv*, jobject, jboolean enabled, jfloat waterLevelMeters) {
    qivforge::mapeditor::MapEditorRuntime::Instance().SetWaterSettings(
        enabled == JNI_TRUE, waterLevelMeters);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetScatterSettings(
    JNIEnv* env, jobject, jobjectArray assetIds, jfloat density,
    jboolean randomScale, jboolean randomRot, jfloat minScale, jfloat maxScale) {
    std::vector<std::string> ids;
    if (assetIds) {
        jsize n = env->GetArrayLength(assetIds);
        for (jsize i = 0; i < n; ++i) {
            auto jstr = static_cast<jstring>(env->GetObjectArrayElement(assetIds, i));
            if (jstr) {
                ids.push_back(JStringToStd(env, jstr));
                env->DeleteLocalRef(jstr);
            }
        }
    }
    qivforge::mapeditor::MapEditorRuntime::Instance().SetScatterSettings(
        ids, density, randomScale == JNI_TRUE, randomRot == JNI_TRUE, minScale, maxScale);
}

JNIEXPORT jint JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapApplyScatterAt(
    JNIEnv*, jobject, jfloat worldX, jfloat worldZ, jboolean atCameraTarget) {
    auto& rt = qivforge::mapeditor::MapEditorRuntime::Instance();
    float tx = worldX, tz = worldZ;
    if (atCameraTarget == JNI_TRUE) {
        float cam[6];
        rt.GetCameraState(cam);
        tx = cam[0];
        tz = cam[2];
    }
    return rt.ApplyScatterAt(tx, tz, true);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetActiveMarkerAsset(
    JNIEnv* env, jobject, jstring assetId) {
    qivforge::mapeditor::MapEditorRuntime::Instance().SetActiveMarkerAsset(
        JStringToStd(env, assetId));
}

JNIEXPORT jfloatArray JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetModelPreviewTriangles(
    JNIEnv* env, jobject, jstring assetId, jint maxTris) {
    std::vector<float> tris;
    if (!qivforge::mapeditor::MapEditorRuntime::Instance().GetModelPreviewTriangles(
            JStringToStd(env, assetId), maxTris, tris) || tris.empty()) {
        return nullptr;
    }
    jfloatArray out = env->NewFloatArray(static_cast<jsize>(tris.size()));
    if (!out) return nullptr;
    env->SetFloatArrayRegion(out, 0, static_cast<jsize>(tris.size()), tris.data());
    return out;
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapSetWalkMode(
    JNIEnv*, jobject, jboolean enabled, jboolean thirdPerson) {
    qivforge::mapeditor::MapEditorRuntime::Instance().SetWalkMode(
        enabled == JNI_TRUE, thirdPerson == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapWalkMove(
    JNIEnv*, jobject, jfloat strafeX, jfloat forwardY, jfloat speedMps, jfloat dt) {
    qivforge::mapeditor::MapEditorRuntime::Instance().WalkMoveInput(
        strafeX, forwardY, speedMps, dt);
}

JNIEXPORT void JNICALL
Java_io_qivora_qivforge_engine_NativeBridge_nativeMapGetWalkPlayerPos(
    JNIEnv* env, jobject, jfloatArray outPos) {
    if (!outPos || env->GetArrayLength(outPos) < 4) return;
    float pos[4];
    qivforge::mapeditor::MapEditorRuntime::Instance().GetWalkPlayerPos(pos);
    env->SetFloatArrayRegion(outPos, 0, 4, pos);
}

} // extern "C"
