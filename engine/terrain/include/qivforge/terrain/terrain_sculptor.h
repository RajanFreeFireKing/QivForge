#pragma once

#include "qivforge/terrain/terrain_chunk.h"
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <cstdint>
#include <functional>

namespace qivforge::terrain {

enum class SculptTool : uint8_t {
    RAISE = 0,
    LOWER = 1,
    SMOOTH = 2,
    FLATTEN = 3,
    SET_HEIGHT = 4,
    NOISE = 5,
    EROSION = 6,
    PAINT_LAYER = 7,
    FILL_LAYER = 8
};

enum class FalloffType : uint8_t {
    SMOOTH = 0,
    LINEAR = 1,
    SHARP = 2
};

enum class BrushShape : uint8_t {
    SOFT_CIRCLE = 0,
    NOISE_BRUSH = 1
};

enum class StampShape : uint8_t {
    HILL = 0,
    RIDGE = 1,
    CRATER = 2,
    PLATEAU = 3
};

struct BrushSettings {
    SculptTool tool = SculptTool::RAISE;
    FalloffType falloff = FalloffType::SMOOTH;
    BrushShape shape = BrushShape::SOFT_CIRCLE;
    float radiusMeters = 10.0f;
    float strength = 0.5f;
    float targetHeight = 0.0f;
    int32_t targetLayer = 0;
    bool invert = false;
    bool autoSampleTarget = false;
};

struct SplinePoint {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct MapTerrainConfig {
    float worldSizeMeters = 2450.0f;
    int32_t chunksPerAxis = 16;
    int32_t chunkResolution = 65;   // 16 * 64 + 1 = 1025x1025 effective height samples
    int32_t splatResolution = 64;   // 16 * 64 = 1024x1024 effective splat pixels
    float minHeight = -20.0f;
    float maxHeight = 250.0f;
    size_t maxUndoEntries = 24;
    size_t maxUndoBytes = 24 * 1024 * 1024;
};

// Snapshot for undoing a single stroke across affected chunks
struct ChunkStrokeSnapshot {
    int32_t chunkX = 0;
    int32_t chunkZ = 0;
    std::vector<uint16_t> beforeHeightmap;
    std::vector<uint16_t> afterHeightmap;
    std::vector<uint8_t> beforeSplat;
    std::vector<uint8_t> afterSplat;

    [[nodiscard]] size_t MemoryBytes() const noexcept {
        return beforeHeightmap.size() * sizeof(uint16_t) +
               afterHeightmap.size() * sizeof(uint16_t) +
               beforeSplat.size() +
               afterSplat.size();
    }
};

class TerrainUndoStroke {
public:
    std::vector<ChunkStrokeSnapshot> chunkSnapshots;

    void ApplyUndo(std::map<std::pair<int32_t, int32_t>, std::shared_ptr<TerrainChunk>>& chunks);
    void ApplyRedo(std::map<std::pair<int32_t, int32_t>, std::shared_ptr<TerrainChunk>>& chunks);

    [[nodiscard]] size_t MemoryBytes() const noexcept {
        size_t total = 0;
        for (const auto& s : chunkSnapshots) total += s.MemoryBytes();
        return total;
    }
};

class TerrainWorld {
public:
    TerrainWorld();

    // Map Editor mode setup (e.g. 2450m x 2450m low-RAM chunked terrain)
    void ConfigureMap(const MapTerrainConfig& config);
    void Clear();

    [[nodiscard]] bool IsMapConfigured() const noexcept { return m_isMapConfigured; }
    [[nodiscard]] const MapTerrainConfig& GetMapConfig() const noexcept { return m_mapConfig; }
    [[nodiscard]] float GetWorldSizeMeters() const noexcept {
        return m_isMapConfigured ? m_mapConfig.worldSizeMeters : TerrainChunk::CHUNK_SIZE_METERS;
    }
    [[nodiscard]] float GetChunkSizeMeters() const noexcept { return m_activeChunkSize; }
    [[nodiscard]] int32_t GetChunksPerAxis() const noexcept {
        return m_isMapConfigured ? m_mapConfig.chunksPerAxis : 1;
    }

    // Chunk management
    std::shared_ptr<TerrainChunk> GetOrCreateChunk(int32_t cx, int32_t cz);
    std::shared_ptr<TerrainChunk> GetChunk(int32_t cx, int32_t cz) const;
    [[nodiscard]] size_t GetLoadedChunkCount() const noexcept { return m_chunks.size(); }
    [[nodiscard]] size_t GetModifiedChunkCount() const noexcept;

    // Layer management (up to 8 layers per terrain)
    void SetLayer(int32_t index, const TerrainLayer& layer);
    [[nodiscard]] const TerrainLayer& GetLayer(int32_t index) const;

    // World queries
    [[nodiscard]] float GetHeightAt(float worldX, float worldZ) const;
    [[nodiscard]] SurfaceType GetSurfaceTypeAt(float worldX, float worldZ) const;
    [[nodiscard]] bool RaycastHeightfield(float ox, float oy, float oz,
                                          float dx, float dy, float dz,
                                          float maxDist,
                                          float& outX, float& outY, float& outZ) const noexcept;

    // Heightmap Import & Sample Generation
    bool ImportHeightmapGrid(const float* normalized01, int32_t width, int32_t height,
                             float minHeight, float maxHeight,
                             bool generateAutoSplats = true);
    void GenerateSampleTerrain(float worldSizeMeters = 2450.0f);

    // Splat Texture Extraction for GPU upload (R=Grass, G=Sand, B=Rock, A=Road)
    void SampleWorldSplatRGBA(int32_t outWidth, int32_t outHeight, std::vector<uint8_t>& outRgba) const;

    // Sculpting & Painting API
    void BeginStroke();
    void ApplyBrush(float worldX, float worldZ, const BrushSettings& brush, float deltaTime = 0.016f);
    void ApplyTerrainStamp(float worldX, float worldZ, StampShape shape,
                           float radiusMeters, float heightMeters, float rotationDeg);
    void SmoothEntireTerrainGaussian(int32_t passes = 1);
    static std::vector<SplinePoint> SampleCatmullRomSpline(const std::vector<SplinePoint>& controlPts,
                                                           int32_t samplesPerSegment = 14);
    void ApplyRoadSplineFlattenAndPaint(const std::vector<SplinePoint>& controlPts,
                                        float roadWidthMeters,
                                        bool flattenTerrain = true,
                                        bool paintRoadSplat = true);
    std::unique_ptr<TerrainUndoStroke> EndStroke();

    // Undo / Redo stack for terrain
    bool Undo();
    bool Redo();
    [[nodiscard]] size_t GetUndoStackSize() const noexcept { return m_undoStack.size(); }
    [[nodiscard]] size_t GetRedoStackSize() const noexcept { return m_redoStack.size(); }
    [[nodiscard]] size_t GetUndoMemoryBytes() const noexcept;

    // Dirty tracking for GPU chunk/splat updates
    void ConsumeDirtyChunks(std::vector<std::pair<int32_t, int32_t>>& outDirtyChunks);
    [[nodiscard]] bool ConsumeSplatDirty() noexcept;

    // Serialization: writes only modified chunks (Doc 10 AC3)
    struct SavedChunkFile {
        std::string filename;
        std::vector<uint8_t> bytes;
    };
    std::vector<SavedChunkFile> ExportModifiedChunks() const;

    // Compact binary snapshot for Map Editor JSON+binary save/load
    bool ExportCompactState(int32_t targetGridRes, int32_t targetSplatRes,
                            std::vector<uint16_t>& outHeightsR16,
                            std::vector<uint8_t>& outSplatRgba) const;
    bool ImportCompactState(int32_t gridRes, int32_t splatRes,
                            const uint16_t* heightsR16, size_t heightCount,
                            const uint8_t* splatRgba, size_t splatBytes,
                            float worldSizeMeters, float minHeight, float maxHeight);

    // Streaming mesh export (.obj / .glb) with low-RAM footprint
    struct ExportSubMeshData {
        std::string name;
        float baseColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        std::vector<float> positions; // 3 floats * vertexCount
        std::vector<float> normals;   // 3 floats * vertexCount
        std::vector<float> uvs;       // 2 floats * vertexCount
        std::vector<float> colors;    // 4 floats * vertexCount
        std::vector<uint32_t> indices;
    };

    struct ExportPropInstanceRef {
        std::string name;
        int32_t assetIndex = 0;
        float pos[3] = {0.0f, 0.0f, 0.0f};
        float rotDeg[3] = {0.0f, 0.0f, 0.0f};
        float scale[3] = {1.0f, 1.0f, 1.0f};
    };

    bool ExportTerrainObj(const std::string& filePath, int32_t lodStep = 4, bool includeVertexColors = true) const;
    bool ExportTerrainGlb(const std::string& filePath, int32_t lodStep = 4, bool includeVertexColors = true) const;
    bool ExportSceneObj(const std::string& filePath, int32_t lodStep, bool includeVertexColors,
                        const std::vector<ExportSubMeshData>& extraAssets,
                        const std::vector<ExportPropInstanceRef>& propInstances) const;
    bool ExportSceneGlb(const std::string& filePath, int32_t lodStep, bool includeVertexColors,
                        const std::vector<ExportSubMeshData>& extraAssets,
                        const std::vector<ExportPropInstanceRef>& propInstances) const;

private:
    std::map<std::pair<int32_t, int32_t>, std::shared_ptr<TerrainChunk>> m_chunks;
    std::array<TerrainLayer, TerrainChunk::MAX_LAYERS> m_layers;

    bool m_isMapConfigured = false;
    MapTerrainConfig m_mapConfig;
    float m_activeChunkSize = TerrainChunk::CHUNK_SIZE_METERS;
    int32_t m_activeChunkResolution = TerrainChunk::RESOLUTION;
    int32_t m_activeSplatResolution = TerrainChunk::SPLAT_RESOLUTION;

    bool m_inStroke = false;
    bool m_hasFlattenTarget = false;
    float m_flattenTargetHeight = 0.0f;
    std::map<std::pair<int32_t, int32_t>, std::vector<uint16_t>> m_strokeInitialHeights;
    std::map<std::pair<int32_t, int32_t>, std::vector<uint8_t>> m_strokeInitialSplats;

    std::vector<std::unique_ptr<TerrainUndoStroke>> m_undoStack;
    std::vector<std::unique_ptr<TerrainUndoStroke>> m_redoStack;

    std::set<std::pair<int32_t, int32_t>> m_dirtyChunks;
    bool m_splatDirty = true;

    [[nodiscard]] float CalculateFalloff(float dist, float radius, FalloffType type) const noexcept;
    [[nodiscard]] float SampleGlobalHeightIndex(int32_t gx, int32_t gz) const noexcept;
    void SetGlobalHeightIndex(int32_t gx, int32_t gz, float heightMeters);
    void SampleGlobalSplatWeights(int32_t gx, int32_t gz, std::array<uint8_t, 4>& outRgba) const noexcept;
    void MarkChunkAndNeighborsDirty(int32_t cx, int32_t cz);
    void SyncBordersForChunk(int32_t cx, int32_t cz);
    void EnforceUndoBudget();
};

} // namespace qivforge::terrain
