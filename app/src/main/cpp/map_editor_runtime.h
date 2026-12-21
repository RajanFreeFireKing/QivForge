#pragma once

#include "qivforge/terrain/terrain_sculptor.h"
#include "qivforge/render/gltf_importer.h"
#include "qivforge/render/quality_governor.h"

#include <GLES3/gl3.h>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace qivforge::mapeditor {

enum class EditorToolMode : int32_t {
    CAMERA = 0,
    SCULPT = 1,
    PAINT = 2,
    PROPS_PLACE = 3,
    PROPS_SELECT = 4,
    PROPS_MOVE = 5,
    PROPS_ROTATE = 6,
    PROPS_SCALE = 7,
    STAMP = 8,
    ROAD_SPLINE = 9,
    SCATTER = 10,
    MARKER_PIN = 11,
    RULER = 12,
    WALK_PLAY = 13
};

struct PropInstance {
    uint32_t id = 0;
    uint32_t parentId = 0;
    std::string assetId;
    std::string name;
    std::string category = "Props"; // Houses, Trees, Props, Markers
    bool visible = true;
    bool locked = false;
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float rot[3] = {0.0f, 0.0f, 0.0f};
    float scale[3] = {1.0f, 1.0f, 1.0f};
    float tintColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    int32_t activeAnimIndex = 0;
    bool animPlaying = true;
    bool animLoop = true;
    float animTime = 0.0f;
};

struct MapPerfSettings {
    bool lowPolyPreview = false;
    bool lowRamSafeMode = false;
    bool cameraLockDuringPaint = true;
    int32_t targetFps = 60;
    float drawDistanceMeters = 3600.0f;
};

struct MapVisualSettings {
    bool wireframe = false;
    bool collisionHeatmap = false;
    bool gridSnapEnabled = false;
    float gridSnapMeters = 2.0f;
    float maxWalkableSlopeDeg = 42.0f;
    float sunElevationDeg = 48.0f;
    float sunAzimuthDeg = 45.0f;
    float fogDensity = 1.0f;
};

struct MapStatsSnapshot {
    float fps = 60.0f;
    float frameMs = 16.6f;
    uint32_t drawCalls = 0;
    uint32_t triangleCount = 0;
    uint32_t loadedChunks = 0;
    uint32_t propCount = 0;
};

struct CompoundPrefabItem {
    std::string assetId;
    std::string name;
    std::string category = "Props";
    float relPos[3] = {0.0f, 0.0f, 0.0f};
    float rot[3] = {0.0f, 0.0f, 0.0f};
    float scale[3] = {1.0f, 1.0f, 1.0f};
};

struct CompoundPrefab {
    std::string id;
    std::string name;
    std::vector<CompoundPrefabItem> items;
};

struct RoadSpline {
    uint32_t id = 0;
    std::string name;
    float widthMeters = 10.0f;
    bool autoFlatten = true;
    std::vector<terrain::SplinePoint> points;
};

class MapEditorRuntime {
public:
    static MapEditorRuntime& Instance();

    void InitializeDefaultMap();

    // OpenGL ES 3.0 Lifecycle (GLSurfaceView GLThread)
    void OnGlSurfaceCreated();
    void OnGlSurfaceChanged(int32_t width, int32_t height);
    void OnGlSurfaceDestroyed();
    void OnGlDrawFrame(float deltaTime);

    // Tool & Visual Configuration
    void SetToolMode(EditorToolMode mode);
    [[nodiscard]] EditorToolMode GetToolMode() const;

    void SetBrushSettings(int32_t sculptTool, float radiusMeters, float strength,
                          int32_t falloff, int32_t paintLayer, int32_t brushShape = 0);
    void SetStampSettings(int32_t stampShape, float radiusMeters, float heightMeters, float rotationDeg);
    void SetPerfSettings(const MapPerfSettings& settings);
    [[nodiscard]] MapPerfSettings GetPerfSettings() const;
    void SetVisualSettings(const MapVisualSettings& settings);
    [[nodiscard]] MapVisualSettings GetVisualSettings() const;
    [[nodiscard]] MapStatsSnapshot GetStats() const;

    // Heightmap Import, Gaussian Smooth, Stamp & Custom Layer Textures
    bool ImportHeightmapGrid(const float* normalized01, int32_t width, int32_t height,
                             float worldSizeMeters, float minHeight, float maxHeight,
                             bool applyGaussianSmooth = false);
    bool SmoothTerrainGaussian(int32_t passes = 1);
    bool ApplyStampAt(float worldX, float worldZ, bool atCameraTarget = false);
    bool SetLayerCustomTextureRgba(int32_t layerIdx, int32_t width, int32_t height,
                                   const uint8_t* rgba, size_t byteLen);
    void ResetLayerCustomTexture(int32_t layerIdx);
    [[nodiscard]] bool HasCustomLayerTexture(int32_t layerIdx) const;
    void ResetSampleMap(float worldSizeMeters = 2450.0f);
    [[nodiscard]] float GetTerrainHeightAt(float worldX, float worldZ);
    [[nodiscard]] float GetWorldSizeMeters();

    // Phase 4: Point-to-Point Road Spline Tool & Ocean Water Plane
    void SetRoadSettings(float widthMeters, bool autoFlatten);
    uint32_t AddRoadPointAt(float worldX, float worldZ);
    void StartNewRoadSpline();
    bool UndoLastRoadPoint();
    bool FlattenTerrainAlongActiveRoad();
    void ClearAllRoads();
    [[nodiscard]] std::vector<RoadSpline> GetRoads() const;
    void RestoreRoads(const std::vector<RoadSpline>& roads);
    void SetWaterSettings(bool enabled, float waterLevelMeters);
    void GetWaterSettings(bool& outEnabled, float& outWaterLevel) const;

    // Phase 5: Foliage Scatter Brush, Marker Pins & 3D Preview Thumbnails
    void SetScatterSettings(const std::vector<std::string>& assetIds, float density,
                            bool randomScale, bool randomRot, float minScale, float maxScale);
    int32_t ApplyScatterAt(float worldX, float worldZ, bool pushUndoSnapshot = false);
    void SetActiveMarkerAsset(const std::string& assetId);
    bool GetModelPreviewTriangles(const std::string& assetId, int32_t maxTris,
                                  std::vector<float>& outTriData) const;

    // Godot-inspired Multi-Touch Camera Controls (Full-Range Zoom & Smooth Pan/Orbit/Focus)
    void OrbitCamera(float deltaYawDeg, float deltaPitchDeg);
    void PanCamera(float deltaNormX, float deltaNormY);
    void ZoomCamera(float scaleFactor);
    void FocusCameraOnCenter();
    void FocusCameraOnIslandOverview();
    void FocusCameraOnSelected();
    void DoubleTapFocus(float normX, float normY);
    void GetCameraState(float outParams[6]); // targetX, targetY, targetZ, yaw, pitch, dist
    void SetCameraState(const float params[6]);

    // Touch Interactions (normalized coordinates 0..1)
    void OnTouchDown(float normX, float normY);
    void OnTouchMove(float normX, float normY, float deltaNormX, float deltaNormY, float deltaTime);
    void OnTouchUp();
    void OnTouchTap(float normX, float normY);

    // Quick Measure (Ruler) Tool
    void ClearRulerPoints();
    void GetRulerState(float outData[11]) const; // [hasA, Ax,Ay,Az, hasB, Bx,By,Bz, midNormX, midNormY, midVisible]

    // Phase 6: Test Play Mode (FPS / 3rd-Person Walk Preview)
    void SetWalkMode(bool enabled, bool thirdPerson = false);
    void WalkMoveInput(float strafeX, float forwardY, float speedMps = 14.0f, float deltaTime = 0.03f);
    void GetWalkPlayerPos(float outPos[4]) const; // [x, y, z, yawDeg]

    // Undo / Redo (unified terrain + prop history)
    bool Undo();
    bool Redo();
    [[nodiscard]] bool CanUndo();
    [[nodiscard]] bool CanRedo();

    // GLTF/GLB Asset Registration & Embedded Texture Upload
    bool RegisterPresetAssets();
    bool RegisterGltfModel(const std::string& assetId, const std::string& displayName,
                           const uint8_t* data, size_t size, bool isGlb,
                           std::string& outError);
    [[nodiscard]] int32_t GetModelTextureCount(const std::string& assetId);
    bool GetModelTextureEncoded(const std::string& assetId, int32_t texIdx, std::vector<uint8_t>& outBytes);
    bool SetModelTextureRgba(const std::string& assetId, int32_t texIdx,
                             int32_t width, int32_t height, const uint8_t* rgba, size_t byteLen);
    [[nodiscard]] int32_t GetModelAnimationCount(const std::string& assetId);
    [[nodiscard]] std::string GetModelAnimationName(const std::string& assetId, int32_t animIdx);
    [[nodiscard]] float GetModelAnimationDuration(const std::string& assetId, int32_t animIdx);

    // Prop Management & Scene Tree Operations
    void SetActivePlacementAsset(const std::string& assetId);
    uint32_t PlacePropAt(const std::string& assetId, float x, float z);
    bool SelectProp(uint32_t propId);
    [[nodiscard]] uint32_t GetSelectedPropId();
    bool SetPropVisible(uint32_t propId, bool visible);
    bool SetPropLocked(uint32_t propId, bool locked);
    bool RenameProp(uint32_t propId, const std::string& newName);
    uint32_t DuplicateProp(uint32_t propId);
    bool DeletePropById(uint32_t propId);
    bool UpdateSelectedPropTransform(float px, float py, float pz,
                                     float rx, float ry, float rz,
                                     float sx, float sy, float sz);
    bool CommitSelectedPropTransformSnapshot();
    bool SnapSelectedPropToTerrain();
    bool DeleteSelectedProp();
    bool SetSelectedPropAnimation(int32_t animIndex, bool playing, bool loop, float timeSec = -1.0f);

    // Phase 2: Multi-Select, Snap/Align, Randomize, Group Copy-Paste & Prefabs
    void SetPlacementOptions(bool randomRotScale, bool autoAlignSlope, bool multiSelectMode);
    void GetPlacementOptions(bool& outRandomRotScale, bool& outAutoAlignSlope, bool& outMultiSelectMode) const;
    void SelectPropsByIds(const std::vector<uint32_t>& ids);
    bool TogglePropSelection(uint32_t propId);
    uint32_t SelectPropsInScreenRect(float minNormX, float minNormY, float maxNormX, float maxNormY, bool additive);
    void ClearPropSelection();
    [[nodiscard]] std::vector<uint32_t> GetSelectedPropIds() const;
    int32_t DuplicateSelectedGroup(float offsetX = 6.0f, float offsetZ = 6.0f);
    int32_t DeleteSelectedGroup();
    bool SnapSelectedPropsToTerrain(bool alignToSlope);
    bool RotateSelectedGroupY(float deltaDeg);
    bool ScaleSelectedGroup(float factor);
    bool SaveSelectionAsPrefab(const std::string& prefabId, const std::string& prefabName);
    int32_t PlacePrefabAt(const std::string& prefabId, float worldX, float worldZ);
    [[nodiscard]] std::vector<CompoundPrefab> GetPrefabs() const;
    void RestorePrefabs(const std::vector<CompoundPrefab>& prefabs);
    bool DeletePrefab(const std::string& prefabId);

    [[nodiscard]] std::vector<PropInstance> GetAllProps();
    bool GetPropById(uint32_t propId, PropInstance& outProp);
    void ClearAllProps();
    void RestorePropsFromList(const std::vector<PropInstance>& props);

    // Binary Terrain Snapshot & Export
    bool ExportCompactTerrainState(int32_t gridRes, int32_t splatRes,
                                   std::vector<uint16_t>& outHeights,
                                   std::vector<uint8_t>& outSplats,
                                   float& outWorldSize, float& outMinH, float& outMaxH);
    bool ImportCompactTerrainState(int32_t gridRes, int32_t splatRes,
                                   const uint16_t* heights, size_t heightCount,
                                   const uint8_t* splats, size_t splatBytes,
                                   float worldSize, float minH, float maxH);
    bool ExportTerrainObj(const std::string& path, int32_t lodStep, bool includeVertexColors);
    bool ExportTerrainGlb(const std::string& path, int32_t lodStep, bool includeVertexColors);

private:
    MapEditorRuntime();
    ~MapEditorRuntime();

    struct GpuChunkMesh {
        GLuint vbo = 0;
        GLuint ibo = 0;
        GLuint wireIbo = 0;
        uint32_t indexCount = 0;
        uint32_t wireIndexCount = 0;
        int32_t builtLod = -1;
        bool dirty = true;
    };

    struct GpuModelMesh {
        GLuint vbo = 0;
        GLuint ibo = 0;
        GLuint wireIbo = 0;
        uint32_t indexCount = 0;
        uint32_t wireIndexCount = 0;
        uint32_t vertexCount = 0;
        bool hasGpuBuffers = false;
    };

    struct DecodedTexture {
        int32_t width = 0;
        int32_t height = 0;
        std::vector<uint8_t> rgba;
        GLuint glTexId = 0;
        bool needsUpload = false;
    };

    struct RegisteredModel {
        std::string assetId;
        std::string displayName;
        render::GltfModel model;
        std::vector<GpuModelMesh> gpuMeshes;
        std::vector<DecodedTexture> decodedTextures;
    };

    enum class ActionKind {
        TERRAIN_STROKE,
        PROP_SNAPSHOT
    };

    struct PropUndoEntry {
        std::vector<PropInstance> beforeProps;
        uint32_t beforeSelectedId = 0;
        std::vector<uint32_t> beforeSelectedIds;
        std::vector<PropInstance> afterProps;
        uint32_t afterSelectedId = 0;
        std::vector<uint32_t> afterSelectedIds;
    };

    struct UnifiedUndoRecord {
        ActionKind kind = ActionKind::TERRAIN_STROKE;
        PropUndoEntry propEntry;
    };

    mutable std::recursive_mutex m_mutex;

    terrain::TerrainWorld m_terrain;
    EditorToolMode m_toolMode = EditorToolMode::CAMERA;
    terrain::BrushSettings m_brush;
    MapPerfSettings m_perf;
    MapVisualSettings m_visual;
    MapStatsSnapshot m_stats;

    // Camera state (full-range mobile zoom 0.8m .. 4800m)
    float m_camTarget[3] = {1225.0f, 30.0f, 1225.0f};
    float m_camYawDeg = 42.0f;
    float m_camPitchDeg = 36.0f;
    float m_camDist = 140.0f;
    int32_t m_viewportWidth = 1280;
    int32_t m_viewportHeight = 720;

    // Brush & Ruler preview state
    bool m_brushPreviewVisible = false;
    float m_brushPreviewPos[3] = {1225.0f, 0.0f, 1225.0f};
    bool m_isSculptDragging = false;
    bool m_isPropTransformDragging = false;
    bool m_rulerHasA = false;
    bool m_rulerHasB = false;
    float m_rulerA[3] = {0.0f, 0.0f, 0.0f};
    float m_rulerB[3] = {0.0f, 0.0f, 0.0f};

    // Props & Models
    std::unordered_map<std::string, RegisteredModel> m_models;
    std::vector<PropInstance> m_props;
    uint32_t m_nextPropId = 1;
    uint32_t m_selectedPropId = 0;
    std::vector<uint32_t> m_selectedIds;
    std::string m_activePlacementAsset = "house";
    std::vector<PropInstance> m_dragStartProps;
    uint32_t m_dragStartSelectedId = 0;
    std::vector<uint32_t> m_dragStartSelectedIds;
    std::vector<CompoundPrefab> m_prefabs;

    // Phase 2 Placement, Gizmo & Multi-Select State
    bool m_randomRotScaleOnPlace = false;
    bool m_autoAlignToSlope = false;
    bool m_multiSelectMode = false;
    int32_t m_activeGizmoAxis = 0; // 0=NONE, 1=X, 2=Y, 3=Z
    float m_gizmoPivot[3] = {0.0f, 0.0f, 0.0f};
    float m_gizmoStartAxisT = 0.0f;
    float m_gizmoDragDeltaX = 0.0f;
    float m_gizmoDragDeltaY = 0.0f;
    uint32_t m_rngState = 0x9E3779B9u;

    // Phase 5: Foliage Scatter Brush & Battle Royale Marker State
    bool m_isScatterDragging = false;
    float m_lastScatterPos[2] = {-1e6f, -1e6f};
    std::vector<std::string> m_scatterAssets = {"grass", "tree"};
    float m_scatterDensity = 0.55f;
    bool m_scatterRandomScale = true;
    bool m_scatterRandomRot = true;
    float m_scatterMinScale = 0.78f;
    float m_scatterMaxScale = 1.48f;
    std::string m_activeMarkerAsset = "marker_player";

    // Phase 6: Test Play Walk Mode State
    bool m_walkModeActive = false;
    bool m_walkThirdPerson = false;
    float m_walkPos[3] = {1225.0f, 30.0f, 1225.0f};
    float m_walkAnimTime = 0.0f;
    float m_walkMoveActivity = 0.0f;
    float m_savedCamTarget[3] = {1225.0f, 30.0f, 1225.0f};
    float m_savedCamYawDeg = 42.0f;
    float m_savedCamPitchDeg = 36.0f;
    float m_savedCamDist = 140.0f;

    // Unified Undo / Redo Stacks
    std::vector<UnifiedUndoRecord> m_undoTimeline;
    std::vector<UnifiedUndoRecord> m_redoTimeline;

    // OpenGL ES 3.0 Resources (owned by GLThread)
    bool m_glReady = false;
    GLuint m_terrainProgram = 0;
    GLuint m_propProgram = 0;
    GLuint m_wireProgram = 0;
    GLuint m_skyProgram = 0;
    GLuint m_splatTex = 0;
    int32_t m_splatTexSize = 512;
    GLuint m_layerTextures[4] = {0, 0, 0, 0};
    struct CustomLayerTexture {
        int32_t width = 0;
        int32_t height = 0;
        std::vector<uint8_t> rgba;
        bool enabled = false;
        bool needsUpload = false;
    };
    CustomLayerTexture m_customLayers[4];
    int32_t m_stampShape = 0; // 0=Hill, 1=Ridge, 2=Crater, 3=Plateau
    float m_stampRadiusMeters = 85.0f;
    float m_stampHeightMeters = 45.0f;
    float m_stampRotationDeg = 0.0f;
    GLuint m_dynamicSkinVbo = 0;
    GLuint m_wireBoxVbo = 0;
    GLuint m_skyVbo = 0;
    std::map<std::pair<int32_t, int32_t>, GpuChunkMesh> m_gpuChunks;

    // Phase 4: Road Spline & Ocean Water Plane GPU Resources
    std::vector<RoadSpline> m_roads;
    uint32_t m_nextRoadId = 1;
    float m_activeRoadWidth = 10.0f;
    bool m_roadAutoFlatten = true;
    GLuint m_roadProgram = 0;
    GLuint m_roadVbo = 0;
    GLuint m_roadIbo = 0;
    uint32_t m_roadIndexCount = 0;
    bool m_roadMeshDirty = false;

    bool m_waterEnabled = true;
    float m_waterLevelMeters = 2.0f;
    float m_waterTimeSec = 0.0f;
    GLuint m_waterProgram = 0;
    GLuint m_waterVbo = 0;
    GLuint m_waterIbo = 0;
    uint32_t m_waterIndexCount = 0;
    bool m_waterMeshDirty = true;

    void ReleaseGlResourcesLocked();
    bool InitGlShadersLocked();
    void CreateProceduralTerrainTexturesLocked();
    void UploadSplatTextureLocked();
    void UploadModelTexturesAndMeshesLocked(RegisteredModel& reg);
    void RebuildDirtyChunksLocked(const float camEye[3], int32_t maxRebuilds);
    void RebuildRoadMeshLocked();
    void RebuildWaterMeshLocked();
    void DrawRoadsAndMarkersLocked(const std::array<float, 16>& viewProj,
                                   const float sunDir[3], const float fogCol[3],
                                   const float eye[3], uint32_t& drawCalls, uint32_t& triCount);
    void DrawWaterPlaneLocked(const std::array<float, 16>& viewProj,
                              const float sunDir[3], const float fogCol[3],
                              const float eye[3], uint32_t& drawCalls, uint32_t& triCount);

    void ComputeCameraVectorsLocked(float outEye[3], std::array<float, 16>& outView,
                                    std::array<float, 16>& outProj,
                                    std::array<float, 16>& outViewProj) const;
    bool ScreenToWorldRayLocked(float normX, float normY,
                                float outOrigin[3], float outDir[3]) const;
    void RecordPropUndoLocked(std::vector<PropInstance> beforeProps, uint32_t beforeSel,
                              std::vector<uint32_t> beforeSelIds);
    void PushTerrainUndoRecordLocked();
    static std::string InferCategoryForAsset(const std::string& assetId);
    float SnapValueIfEnabled(float v) const noexcept;
    [[nodiscard]] bool IsPropSelectedLocked(uint32_t id) const noexcept;
    void SetSingleSelectedIdLocked(uint32_t id);
    void SanitizeSelectionLocked();
    void ComputeTerrainNormalLocked(float x, float z, float outN[3]) const;
    void AlignPropToTerrainNormalLocked(PropInstance& p) const;
    bool ComputeSelectedGizmoPivotLocked(float outPivot[3], bool unlockedOnly = true) const;
    void DrawTransformGizmoLocked(const float eye[3], const std::array<float, 16>& viewProj,
                                  uint32_t& drawCalls);
    void DrawBrushPreviewRingLocked(const std::array<float, 16>& viewProj, uint32_t& drawCalls);
    void DrawRuler3dLocked(const std::array<float, 16>& viewProj, uint32_t& drawCalls);
    void BuildSceneExportPayloadLocked(
        std::vector<terrain::TerrainWorld::ExportSubMeshData>& outAssets,
        std::vector<terrain::TerrainWorld::ExportPropInstanceRef>& outInstances) const;
    void UploadCustomLayerTexturesLocked();
    float NextRand01Locked() noexcept;
};

} // namespace qivforge::mapeditor
