#include "qivforge/terrain/terrain_sculptor.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace qivforge::terrain {

namespace {

inline float HashNoise2D(int32_t x, int32_t z) noexcept {
    uint32_t h = static_cast<uint32_t>(x * 374761393 + z * 668265263);
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= (h >> 16);
    return static_cast<float>(h & 0xFFFFu) / 65535.0f;
}

float ValueNoise2D(float x, float z) noexcept {
    int32_t x0 = static_cast<int32_t>(std::floor(x));
    int32_t z0 = static_cast<int32_t>(std::floor(z));
    float fx = x - static_cast<float>(x0);
    float fz = z - static_cast<float>(z0);
    fx = fx * fx * (3.0f - 2.0f * fx);
    fz = fz * fz * (3.0f - 2.0f * fz);
    float a = HashNoise2D(x0, z0);
    float b = HashNoise2D(x0 + 1, z0);
    float c = HashNoise2D(x0, z0 + 1);
    float d = HashNoise2D(x0 + 1, z0 + 1);
    return (a * (1.0f - fx) + b * fx) * (1.0f - fz) + (c * (1.0f - fx) + d * fx) * fz;
}

float SculptFbmNoise2D(float x, float z) noexcept {
    return ValueNoise2D(x, z) * 0.62f + ValueNoise2D(x * 2.3f + 17.1f, z * 2.3f - 11.4f) * 0.38f;
}

} // namespace

void TerrainUndoStroke::ApplyUndo(std::map<std::pair<int32_t, int32_t>, std::shared_ptr<TerrainChunk>>& chunks) {
    for (const auto& snap : chunkSnapshots) {
        auto key = std::make_pair(snap.chunkX, snap.chunkZ);
        auto it = chunks.find(key);
        if (it != chunks.end()) {
            if (!snap.beforeHeightmap.empty()) {
                it->second->SetHeightmapData(snap.beforeHeightmap);
            }
            if (!snap.beforeSplat.empty()) {
                it->second->ImportSplatData(snap.beforeSplat.data(), snap.beforeSplat.size());
            }
        }
    }
}

void TerrainUndoStroke::ApplyRedo(std::map<std::pair<int32_t, int32_t>, std::shared_ptr<TerrainChunk>>& chunks) {
    for (const auto& snap : chunkSnapshots) {
        auto key = std::make_pair(snap.chunkX, snap.chunkZ);
        auto it = chunks.find(key);
        if (it != chunks.end()) {
            if (!snap.afterHeightmap.empty()) {
                it->second->SetHeightmapData(snap.afterHeightmap);
            }
            if (!snap.afterSplat.empty()) {
                it->second->ImportSplatData(snap.afterSplat.data(), snap.afterSplat.size());
            }
        }
    }
}

TerrainWorld::TerrainWorld() {
    m_layers[0].name = "Grass";
    m_layers[0].surfaceType = SurfaceType::GRASS;
    m_layers[1].name = "Mud";
    m_layers[1].surfaceType = SurfaceType::MUD;
    m_layers[2].name = "Dirt";
    m_layers[2].surfaceType = SurfaceType::DIRT;
    m_layers[3].name = "Asphalt";
    m_layers[3].surfaceType = SurfaceType::ASPHALT;
    m_layers[4].name = "Sand";
    m_layers[4].surfaceType = SurfaceType::SAND;
    m_layers[5].name = "Ice";
    m_layers[5].surfaceType = SurfaceType::ICE;
}

void TerrainWorld::Clear() {
    m_chunks.clear();
    m_undoStack.clear();
    m_redoStack.clear();
    m_strokeInitialHeights.clear();
    m_strokeInitialSplats.clear();
    m_dirtyChunks.clear();
    m_inStroke = false;
    m_hasFlattenTarget = false;
    m_splatDirty = true;
}

void TerrainWorld::ConfigureMap(const MapTerrainConfig& config) {
    Clear();
    m_isMapConfigured = true;
    m_mapConfig = config;
    m_mapConfig.chunksPerAxis = std::clamp(config.chunksPerAxis, 1, 64);
    m_mapConfig.chunkResolution = std::clamp(config.chunkResolution, 9, 129);
    m_mapConfig.splatResolution = std::clamp(config.splatResolution, 8, 128);
    m_mapConfig.worldSizeMeters = std::max(32.0f, config.worldSizeMeters);
    m_mapConfig.maxHeight = std::max(config.maxHeight, config.minHeight + 1.0f);

    m_activeChunkSize = m_mapConfig.worldSizeMeters / static_cast<float>(m_mapConfig.chunksPerAxis);
    m_activeChunkResolution = m_mapConfig.chunkResolution;
    m_activeSplatResolution = m_mapConfig.splatResolution;

    // Map Editor 4-channel splat layers: R=Grass, G=Sand, B=Rock, A=Road
    m_layers[0].name = "Grass";
    m_layers[0].surfaceType = SurfaceType::GRASS;
    m_layers[1].name = "Sand";
    m_layers[1].surfaceType = SurfaceType::SAND;
    m_layers[2].name = "Rock";
    m_layers[2].surfaceType = SurfaceType::DIRT;
    m_layers[3].name = "Road";
    m_layers[3].surfaceType = SurfaceType::ASPHALT;

    for (int32_t cz = 0; cz < m_mapConfig.chunksPerAxis; ++cz) {
        for (int32_t cx = 0; cx < m_mapConfig.chunksPerAxis; ++cx) {
            auto chunk = std::make_shared<TerrainChunk>(
                cx, cz,
                m_mapConfig.minHeight, m_mapConfig.maxHeight,
                m_activeChunkSize,
                m_activeChunkResolution,
                m_activeSplatResolution
            );
            m_chunks[{cx, cz}] = chunk;
            m_dirtyChunks.insert({cx, cz});
        }
    }
    m_splatDirty = true;
}

std::shared_ptr<TerrainChunk> TerrainWorld::GetOrCreateChunk(int32_t cx, int32_t cz) {
    if (m_isMapConfigured) {
        if (cx < 0 || cx >= m_mapConfig.chunksPerAxis || cz < 0 || cz >= m_mapConfig.chunksPerAxis) {
            return nullptr;
        }
    }
    auto key = std::make_pair(cx, cz);
    auto it = m_chunks.find(key);
    if (it != m_chunks.end()) {
        return it->second;
    }
    float minH = m_isMapConfigured ? m_mapConfig.minHeight : -50.0f;
    float maxH = m_isMapConfigured ? m_mapConfig.maxHeight : 450.0f;
    auto chunk = std::make_shared<TerrainChunk>(
        cx, cz, minH, maxH, m_activeChunkSize, m_activeChunkResolution, m_activeSplatResolution
    );
    m_chunks[key] = chunk;
    m_dirtyChunks.insert(key);
    return chunk;
}

std::shared_ptr<TerrainChunk> TerrainWorld::GetChunk(int32_t cx, int32_t cz) const {
    auto key = std::make_pair(cx, cz);
    auto it = m_chunks.find(key);
    if (it != m_chunks.end()) {
        return it->second;
    }
    return nullptr;
}

size_t TerrainWorld::GetModifiedChunkCount() const noexcept {
    size_t count = 0;
    for (const auto& [_, chunk] : m_chunks) {
        if (chunk && chunk->IsModified()) {
            count++;
        }
    }
    return count;
}

void TerrainWorld::SetLayer(int32_t index, const TerrainLayer& layer) {
    if (index >= 0 && index < TerrainChunk::MAX_LAYERS) {
        m_layers[index] = layer;
    }
}

const TerrainLayer& TerrainWorld::GetLayer(int32_t index) const {
    static const TerrainLayer s_defaultLayer;
    if (index >= 0 && index < TerrainChunk::MAX_LAYERS) {
        return m_layers[index];
    }
    return s_defaultLayer;
}

float TerrainWorld::GetHeightAt(float worldX, float worldZ) const {
    if (m_isMapConfigured) {
        float maxCoord = m_mapConfig.worldSizeMeters - 1e-4f;
        worldX = std::clamp(worldX, 0.0f, maxCoord);
        worldZ = std::clamp(worldZ, 0.0f, maxCoord);
    }

    int32_t cx = static_cast<int32_t>(std::floor(worldX / m_activeChunkSize));
    int32_t cz = static_cast<int32_t>(std::floor(worldZ / m_activeChunkSize));

    auto chunk = GetChunk(cx, cz);
    if (!chunk) return 0.0f;

    float localX = worldX - static_cast<float>(cx) * m_activeChunkSize;
    float localZ = worldZ - static_cast<float>(cz) * m_activeChunkSize;
    return chunk->SampleHeightInterpolated(localX, localZ);
}

SurfaceType TerrainWorld::GetSurfaceTypeAt(float worldX, float worldZ) const {
    if (m_isMapConfigured) {
        float maxCoord = m_mapConfig.worldSizeMeters - 1e-4f;
        worldX = std::clamp(worldX, 0.0f, maxCoord);
        worldZ = std::clamp(worldZ, 0.0f, maxCoord);
    }

    int32_t cx = static_cast<int32_t>(std::floor(worldX / m_activeChunkSize));
    int32_t cz = static_cast<int32_t>(std::floor(worldZ / m_activeChunkSize));

    auto chunk = GetChunk(cx, cz);
    if (!chunk) return SurfaceType::GRASS;

    float localX = worldX - static_cast<float>(cx) * m_activeChunkSize;
    float localZ = worldZ - static_cast<float>(cz) * m_activeChunkSize;
    int32_t splatRes = chunk->GetSplatResolution();

    int32_t sx = std::clamp(static_cast<int32_t>(localX / m_activeChunkSize * splatRes), 0, splatRes - 1);
    int32_t sz = std::clamp(static_cast<int32_t>(localZ / m_activeChunkSize * splatRes), 0, splatRes - 1);

    int32_t layerIdx = chunk->GetDominantLayer(sx, sz);
    return GetLayer(layerIdx).surfaceType;
}

bool TerrainWorld::RaycastHeightfield(float ox, float oy, float oz,
                                      float dx, float dy, float dz,
                                      float maxDist,
                                      float& outX, float& outY, float& outZ) const noexcept {
    float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (len < 1e-6f || maxDist <= 0.0f) return false;
    dx /= len; dy /= len; dz /= len;

    float worldMax = GetWorldSizeMeters();
    float step = std::max(2.0f, worldMax / 300.0f);
    float prevT = 0.0f;
    float prevDiff = oy - GetHeightAt(ox, oz);

    for (float t = step; t <= maxDist; t += step) {
        float px = ox + dx * t;
        float py = oy + dy * t;
        float pz = oz + dz * t;

        // Check map AABB if configured
        bool inBounds = !m_isMapConfigured || (px >= 0.0f && px <= worldMax && pz >= 0.0f && pz <= worldMax);
        if (inBounds) {
            float terrainH = GetHeightAt(px, pz);
            float diff = py - terrainH;
            if (diff <= 0.0f && prevDiff >= 0.0f) {
                // Binary refine between prevT and t
                float lo = prevT;
                float hi = t;
                for (int iter = 0; iter < 8; ++iter) {
                    float mid = 0.5f * (lo + hi);
                    float mx = ox + dx * mid;
                    float my = oy + dy * mid;
                    float mz = oz + dz * mid;
                    if (my - GetHeightAt(mx, mz) > 0.0f) {
                        lo = mid;
                    } else {
                        hi = mid;
                    }
                }
                float hitT = 0.5f * (lo + hi);
                outX = std::clamp(ox + dx * hitT, 0.0f, worldMax);
                outZ = std::clamp(oz + dz * hitT, 0.0f, worldMax);
                outY = GetHeightAt(outX, outZ);
                return true;
            }
            prevDiff = diff;
        }
        prevT = t;
    }

    // Fallback intersection against average Y=0 plane if ray points downward
    if (std::abs(dy) > 1e-4f) {
        float tPlane = -oy / dy;
        if (tPlane > 0.0f && tPlane <= maxDist) {
            float px = ox + dx * tPlane;
            float pz = oz + dz * tPlane;
            if (!m_isMapConfigured || (px >= 0.0f && px <= worldMax && pz >= 0.0f && pz <= worldMax)) {
                outX = px;
                outZ = pz;
                outY = GetHeightAt(px, pz);
                return true;
            }
        }
    }
    return false;
}

bool TerrainWorld::ImportHeightmapGrid(const float* normalized01, int32_t width, int32_t height,
                                       float minHeight, float maxHeight,
                                       bool generateAutoSplats) {
    if (!normalized01 || width < 2 || height < 2) return false;
    if (!m_isMapConfigured) {
        MapTerrainConfig cfg;
        cfg.minHeight = minHeight;
        cfg.maxHeight = maxHeight;
        ConfigureMap(cfg);
    }

    m_mapConfig.minHeight = minHeight;
    m_mapConfig.maxHeight = std::max(maxHeight, minHeight + 1.0f);
    m_undoStack.clear();
    m_redoStack.clear();

    const int32_t chunksPerAxis = m_mapConfig.chunksPerAxis;
    const int32_t chunkRes = m_activeChunkResolution;
    const int32_t globalSteps = chunksPerAxis * (chunkRes - 1);

    auto sampleNormalized = [&](float u, float v) -> float {
        float fx = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(width - 1);
        float fz = std::clamp(v, 0.0f, 1.0f) * static_cast<float>(height - 1);
        int32_t x0 = std::clamp(static_cast<int32_t>(std::floor(fx)), 0, width - 2);
        int32_t z0 = std::clamp(static_cast<int32_t>(std::floor(fz)), 0, height - 2);
        float tx = fx - static_cast<float>(x0);
        float tz = fz - static_cast<float>(z0);

        float v00 = std::clamp(normalized01[static_cast<size_t>(z0) * width + x0], 0.0f, 1.0f);
        float v10 = std::clamp(normalized01[static_cast<size_t>(z0) * width + (x0 + 1)], 0.0f, 1.0f);
        float v01 = std::clamp(normalized01[static_cast<size_t>(z0 + 1) * width + x0], 0.0f, 1.0f);
        float v11 = std::clamp(normalized01[static_cast<size_t>(z0 + 1) * width + (x0 + 1)], 0.0f, 1.0f);

        float top = v00 * (1.0f - tx) + v10 * tx;
        float bot = v01 * (1.0f - tx) + v11 * tx;
        return top * (1.0f - tz) + bot * tz;
    };

    for (int32_t cz = 0; cz < chunksPerAxis; ++cz) {
        for (int32_t cx = 0; cx < chunksPerAxis; ++cx) {
            auto chunk = GetOrCreateChunk(cx, cz);
            if (!chunk) continue;
            chunk->SetHeightRange(m_mapConfig.minHeight, m_mapConfig.maxHeight);

            for (int32_t z = 0; z < chunkRes; ++z) {
                int32_t gz = cz * (chunkRes - 1) + z;
                float v = static_cast<float>(gz) / static_cast<float>(globalSteps);
                for (int32_t x = 0; x < chunkRes; ++x) {
                    int32_t gx = cx * (chunkRes - 1) + x;
                    float u = static_cast<float>(gx) / static_cast<float>(globalSteps);
                    float hNorm = sampleNormalized(u, v);
                    uint16_t raw = static_cast<uint16_t>(std::clamp(hNorm, 0.0f, 1.0f) * 65535.0f + 0.5f);
                    chunk->SetRawHeight(x, z, raw);
                }
            }

            if (generateAutoSplats) {
                int32_t splatRes = chunk->GetSplatResolution();
                float span = m_mapConfig.maxHeight - m_mapConfig.minHeight;
                for (int32_t sz = 0; sz < splatRes; ++sz) {
                    for (int32_t sx = 0; sx < splatRes; ++sx) {
                        int32_t hx = std::clamp(sx * (chunkRes - 1) / std::max(1, splatRes - 1), 1, chunkRes - 2);
                        int32_t hz = std::clamp(sz * (chunkRes - 1) / std::max(1, splatRes - 1), 1, chunkRes - 2);
                        float h = chunk->GetHeight(hx, hz);
                        float hNorm = (h - m_mapConfig.minHeight) / std::max(1.0f, span);
                        float dx = (chunk->GetHeight(hx + 1, hz) - chunk->GetHeight(hx - 1, hz)) / (2.0f * chunk->GetSampleSpacing());
                        float dz = (chunk->GetHeight(hx, hz + 1) - chunk->GetHeight(hx, hz - 1)) / (2.0f * chunk->GetSampleSpacing());
                        float slope = std::sqrt(dx * dx + dz * dz);

                        float wGrass = 1.0f;
                        float wSand = std::clamp((0.22f - hNorm) * 6.0f, 0.0f, 1.0f);
                        float wRock = std::clamp((slope - 0.35f) * 2.2f + (hNorm - 0.65f) * 2.0f, 0.0f, 1.0f);
                        float wRoad = 0.0f;

                        wGrass = std::max(0.05f, 1.0f - std::max(wSand, wRock));
                        float sum = wGrass + wSand + wRock + wRoad;
                        chunk->SetSplatWeight(0, sx, sz, static_cast<uint8_t>(std::round(255.0f * wGrass / sum)));
                        chunk->SetSplatWeight(1, sx, sz, static_cast<uint8_t>(std::round(255.0f * wSand / sum)));
                        chunk->SetSplatWeight(2, sx, sz, static_cast<uint8_t>(std::round(255.0f * wRock / sum)));
                        chunk->SetSplatWeight(3, sx, sz, 0);
                    }
                }
            }
            m_dirtyChunks.insert({cx, cz});
        }
    }

    m_splatDirty = true;
    return true;
}

void TerrainWorld::GenerateSampleTerrain(float worldSizeMeters) {
    MapTerrainConfig cfg;
    cfg.worldSizeMeters = std::max(64.0f, worldSizeMeters);
    cfg.chunksPerAxis = 16;
    cfg.chunkResolution = 65;
    cfg.splatResolution = 64;
    cfg.minHeight = -20.0f;
    cfg.maxHeight = 200.0f;
    ConfigureMap(cfg);

    const int32_t grid = 257;
    std::vector<float> heightGrid(static_cast<size_t>(grid) * grid, 0.0f);
    for (int32_t z = 0; z < grid; ++z) {
        float vz = static_cast<float>(z) / (grid - 1);
        float nz = vz * 2.0f - 1.0f;
        for (int32_t x = 0; x < grid; ++x) {
            float ux = static_cast<float>(x) / (grid - 1);
            float nx = ux * 2.0f - 1.0f;

            float radial = std::sqrt(nx * nx + nz * nz);
            float island = std::clamp(1.05f - radial * 0.85f, 0.0f, 1.0f);

            // Multi-octave procedural hills + mountain peak + gentle valley
            float hill1 = 0.5f + 0.5f * std::sin(ux * 6.283f * 1.5f) * std::cos(vz * 6.283f * 1.5f);
            float hill2 = 0.5f + 0.5f * std::sin(ux * 14.0f + 1.2f) * std::sin(vz * 13.0f + 0.7f);
            float ridge = std::exp(-((nx - 0.25f) * (nx - 0.25f) + (nz + 0.2f) * (nz + 0.2f)) * 9.0f);
            float h = island * (0.14f + 0.28f * hill1 + 0.09f * hill2 + 0.42f * ridge);

            heightGrid[static_cast<size_t>(z) * grid + x] = std::clamp(h, 0.0f, 1.0f);
        }
    }

    ImportHeightmapGrid(heightGrid.data(), grid, grid, cfg.minHeight, cfg.maxHeight, true);

    // Carve & paint a meandering scenic road ribbon through the center
    const int32_t chunksPerAxis = m_mapConfig.chunksPerAxis;
    for (int32_t cz = 0; cz < chunksPerAxis; ++cz) {
        for (int32_t cx = 0; cx < chunksPerAxis; ++cx) {
            auto chunk = GetChunk(cx, cz);
            if (!chunk) continue;
            int32_t splatRes = chunk->GetSplatResolution();
            float originX = static_cast<float>(cx) * m_activeChunkSize;
            float originZ = static_cast<float>(cz) * m_activeChunkSize;
            for (int32_t sz = 0; sz < splatRes; ++sz) {
                float wz = originZ + (static_cast<float>(sz) + 0.5f) / splatRes * m_activeChunkSize;
                float vz = wz / cfg.worldSizeMeters;
                float roadCenterU = 0.5f + 0.16f * std::sin(vz * 6.28318f * 1.25f);
                for (int32_t sx = 0; sx < splatRes; ++sx) {
                    float wx = originX + (static_cast<float>(sx) + 0.5f) / splatRes * m_activeChunkSize;
                    float ux = wx / cfg.worldSizeMeters;
                    float distMeters = std::abs(ux - roadCenterU) * cfg.worldSizeMeters;
                    if (distMeters < 18.0f && vz > 0.12f && vz < 0.88f) {
                        float roadBlend = std::clamp(1.0f - (distMeters - 7.0f) / 11.0f, 0.0f, 1.0f);
                        uint8_t rW = static_cast<uint8_t>(std::round(255.0f * roadBlend));
                        float keep = 1.0f - roadBlend;
                        for (int32_t l = 0; l < 3; ++l) {
                            uint8_t cur = chunk->GetSplatWeight(l, sx, sz);
                            chunk->SetSplatWeight(l, sx, sz, static_cast<uint8_t>(std::round(cur * keep)));
                        }
                        chunk->SetSplatWeight(3, sx, sz, rW);
                    }
                }
            }
        }
    }
    m_splatDirty = true;
}

void TerrainWorld::SampleWorldSplatRGBA(int32_t outWidth, int32_t outHeight, std::vector<uint8_t>& outRgba) const {
    if (outWidth <= 0 || outHeight <= 0) return;
    outRgba.resize(static_cast<size_t>(outWidth) * static_cast<size_t>(outHeight) * 4);

    float worldSize = GetWorldSizeMeters();
    for (int32_t py = 0; py < outHeight; ++py) {
        float wz = (static_cast<float>(py) + 0.5f) / static_cast<float>(outHeight) * worldSize;
        int32_t cz = static_cast<int32_t>(std::floor(wz / m_activeChunkSize));
        float localZ = wz - static_cast<float>(cz) * m_activeChunkSize;

        for (int32_t px = 0; px < outWidth; ++px) {
            float wx = (static_cast<float>(px) + 0.5f) / static_cast<float>(outWidth) * worldSize;
            int32_t cx = static_cast<int32_t>(std::floor(wx / m_activeChunkSize));
            float localX = wx - static_cast<float>(cx) * m_activeChunkSize;

            size_t dst = (static_cast<size_t>(py) * outWidth + px) * 4;
            auto chunk = GetChunk(cx, cz);
            if (!chunk) {
                outRgba[dst + 0] = 255;
                outRgba[dst + 1] = 0;
                outRgba[dst + 2] = 0;
                outRgba[dst + 3] = 0;
                continue;
            }
            int32_t sRes = chunk->GetSplatResolution();
            int32_t sx = std::clamp(static_cast<int32_t>(localX / m_activeChunkSize * sRes), 0, sRes - 1);
            int32_t sz = std::clamp(static_cast<int32_t>(localZ / m_activeChunkSize * sRes), 0, sRes - 1);

            outRgba[dst + 0] = chunk->GetSplatWeight(0, sx, sz);
            outRgba[dst + 1] = chunk->GetSplatWeight(1, sx, sz);
            outRgba[dst + 2] = chunk->GetSplatWeight(2, sx, sz);
            outRgba[dst + 3] = chunk->GetSplatWeight(3, sx, sz);
        }
    }
}

float TerrainWorld::CalculateFalloff(float dist, float radius, FalloffType type) const noexcept {
    if (dist >= radius || radius <= 0.0f) return 0.0f;
    float t = dist / radius;
    switch (type) {
        case FalloffType::SMOOTH:
            return 1.0f - (3.0f * t * t - 2.0f * t * t * t);
        case FalloffType::LINEAR:
            return 1.0f - t;
        case FalloffType::SHARP:
            return 1.0f - (t * t);
        default:
            return 1.0f - t;
    }
}

float TerrainWorld::SampleGlobalHeightIndex(int32_t gx, int32_t gz) const noexcept {
    const int32_t stepPerChunk = m_activeChunkResolution - 1;
    if (stepPerChunk <= 0) return 0.0f;

    auto divFloor = [](int32_t a, int32_t b) -> int32_t {
        int32_t q = a / b;
        int32_t r = a % b;
        if (r != 0 && ((r < 0) != (b < 0))) --q;
        return q;
    };

    int32_t cx = divFloor(gx, stepPerChunk);
    int32_t cz = divFloor(gz, stepPerChunk);
    int32_t lx = gx - cx * stepPerChunk;
    int32_t lz = gz - cz * stepPerChunk;

    if (m_isMapConfigured) {
        if (cx < 0) { cx = 0; lx = 0; }
        if (cz < 0) { cz = 0; lz = 0; }
        if (cx >= m_mapConfig.chunksPerAxis) { cx = m_mapConfig.chunksPerAxis - 1; lx = stepPerChunk; }
        if (cz >= m_mapConfig.chunksPerAxis) { cz = m_mapConfig.chunksPerAxis - 1; lz = stepPerChunk; }
    }

    auto chunk = GetChunk(cx, cz);
    if (!chunk) return 0.0f;
    return chunk->GetHeight(lx, lz);
}

void TerrainWorld::SetGlobalHeightIndex(int32_t gx, int32_t gz, float heightMeters) {
    const int32_t stepPerChunk = m_activeChunkResolution - 1;
    if (stepPerChunk <= 0) return;

    auto divFloor = [](int32_t a, int32_t b) -> int32_t {
        int32_t q = a / b;
        int32_t r = a % b;
        if (r != 0 && ((r < 0) != (b < 0))) --q;
        return q;
    };

    int32_t cx = divFloor(gx, stepPerChunk);
    int32_t cz = divFloor(gz, stepPerChunk);
    int32_t lx = gx - cx * stepPerChunk;
    int32_t lz = gz - cz * stepPerChunk;

    if (auto c = GetChunk(cx, cz)) {
        c->SetHeight(lx, lz, heightMeters);
        m_dirtyChunks.insert({cx, cz});
    }
    // Sync shared border vertices with adjacent chunks so seams never crack
    if (lx == 0) {
        if (auto left = GetChunk(cx - 1, cz)) {
            left->SetHeight(stepPerChunk, lz, heightMeters);
            m_dirtyChunks.insert({cx - 1, cz});
        }
        if (lz == 0) {
            if (auto corner = GetChunk(cx - 1, cz - 1)) {
                corner->SetHeight(stepPerChunk, stepPerChunk, heightMeters);
                m_dirtyChunks.insert({cx - 1, cz - 1});
            }
        }
    }
    if (lz == 0) {
        if (auto up = GetChunk(cx, cz - 1)) {
            up->SetHeight(lx, stepPerChunk, heightMeters);
            m_dirtyChunks.insert({cx, cz - 1});
        }
    }
}

void TerrainWorld::BeginStroke() {
    m_inStroke = true;
    m_hasFlattenTarget = false;
    m_strokeInitialHeights.clear();
    m_strokeInitialSplats.clear();
}

void TerrainWorld::ApplyBrush(float worldX, float worldZ, const BrushSettings& brush, float deltaTime) {
    if (!m_inStroke) {
        BeginStroke();
    }

    float flattenTarget = brush.targetHeight;
    if (brush.tool == SculptTool::FLATTEN && brush.autoSampleTarget) {
        if (!m_hasFlattenTarget) {
            m_flattenTargetHeight = GetHeightAt(worldX, worldZ);
            m_hasFlattenTarget = true;
        }
        flattenTarget = m_flattenTargetHeight;
    }

    float r = std::max(0.25f, brush.radiusMeters);
    int32_t minCx = static_cast<int32_t>(std::floor((worldX - r) / m_activeChunkSize));
    int32_t maxCx = static_cast<int32_t>(std::floor((worldX + r) / m_activeChunkSize));
    int32_t minCz = static_cast<int32_t>(std::floor((worldZ - r) / m_activeChunkSize));
    int32_t maxCz = static_cast<int32_t>(std::floor((worldZ + r) / m_activeChunkSize));

    if (m_isMapConfigured) {
        minCx = std::max(0, minCx);
        minCz = std::max(0, minCz);
        maxCx = std::min(m_mapConfig.chunksPerAxis - 1, maxCx);
        maxCz = std::min(m_mapConfig.chunksPerAxis - 1, maxCz);
    }

    auto recordUndoSnapshot = [&](int32_t cx, int32_t cz, const std::shared_ptr<TerrainChunk>& chunk) {
        auto key = std::make_pair(cx, cz);
        if (m_strokeInitialHeights.find(key) == m_strokeInitialHeights.end()) {
            m_strokeInitialHeights[key] = chunk->GetHeightmap();
            m_strokeInitialSplats[key] = chunk->ExportSplatData();
        }
    };

    if (brush.tool == SculptTool::PAINT_LAYER) {
        int32_t maxPaintLayers = m_isMapConfigured ? 4 : TerrainChunk::MAX_LAYERS;
        int32_t targetLayer = std::clamp(brush.targetLayer, 0, maxPaintLayers - 1);

        for (int32_t cz = minCz; cz <= maxCz; ++cz) {
            for (int32_t cx = minCx; cx <= maxCx; ++cx) {
                auto chunk = GetOrCreateChunk(cx, cz);
                if (!chunk) continue;
                recordUndoSnapshot(cx, cz, chunk);

                float chunkOriginX = static_cast<float>(cx) * m_activeChunkSize;
                float chunkOriginZ = static_cast<float>(cz) * m_activeChunkSize;
                int32_t sRes = chunk->GetSplatResolution();

                for (int32_t sz = 0; sz < sRes; ++sz) {
                    float pz = chunkOriginZ + (static_cast<float>(sz) + 0.5f) / sRes * m_activeChunkSize;
                    for (int32_t sx = 0; sx < sRes; ++sx) {
                        float px = chunkOriginX + (static_cast<float>(sx) + 0.5f) / sRes * m_activeChunkSize;
                        float dist = std::sqrt((px - worldX) * (px - worldX) + (pz - worldZ) * (pz - worldZ));
                        if (dist <= r) {
                            float f = CalculateFalloff(dist, r, brush.falloff);
                            if (brush.shape == BrushShape::NOISE_BRUSH) {
                                float n = SculptFbmNoise2D(px * 0.14f, pz * 0.14f);
                                float hardMask = (dist <= r * 0.78f) ? 1.0f : f * 1.35f;
                                f = std::clamp(hardMask * (0.25f + n * 1.15f), 0.0f, 1.0f);
                            }
                            float blend = std::clamp(brush.strength * f * (deltaTime / 0.016f), 0.0f, 1.0f);
                            for (int32_t l = 0; l < maxPaintLayers; ++l) {
                                float curW = static_cast<float>(chunk->GetSplatWeight(l, sx, sz));
                                float newW = (l == targetLayer)
                                    ? curW + blend * (255.0f - curW)
                                    : curW * (1.0f - blend);
                                chunk->SetSplatWeight(l, sx, sz, static_cast<uint8_t>(std::clamp(newW, 0.0f, 255.0f)));
                            }
                        }
                    }
                }
                m_dirtyChunks.insert({cx, cz});
            }
        }
        m_splatDirty = true;
        return;
    }

    // Height sculpting
    const int32_t stepPerChunk = m_activeChunkResolution - 1;
    const float sampleSpacing = m_activeChunkSize / static_cast<float>(stepPerChunk);

    if (brush.tool == SculptTool::SMOOTH) {
        // Record undo snapshots for all touched chunks (and 1-chunk margin for shared borders)
        for (int32_t cz = minCz; cz <= maxCz; ++cz) {
            for (int32_t cx = minCx; cx <= maxCx; ++cx) {
                if (auto chunk = GetOrCreateChunk(cx, cz)) {
                    recordUndoSnapshot(cx, cz, chunk);
                }
            }
        }

        int32_t minGx = static_cast<int32_t>(std::floor((worldX - r) / sampleSpacing));
        int32_t maxGx = static_cast<int32_t>(std::ceil((worldX + r) / sampleSpacing));
        int32_t minGz = static_cast<int32_t>(std::floor((worldZ - r) / sampleSpacing));
        int32_t maxGz = static_cast<int32_t>(std::ceil((worldZ + r) / sampleSpacing));
        if (m_isMapConfigured) {
            int32_t maxGlobal = m_mapConfig.chunksPerAxis * stepPerChunk;
            minGx = std::max(0, minGx);
            minGz = std::max(0, minGz);
            maxGx = std::min(maxGlobal, maxGx);
            maxGz = std::min(maxGlobal, maxGz);
        }

        int32_t spanX = std::max(1, maxGx - minGx + 1);
        int32_t spanZ = std::max(1, maxGz - minGz + 1);
        std::vector<float> newHeights(static_cast<size_t>(spanX) * spanZ, 0.0f);
        std::vector<uint8_t> modifiedMask(static_cast<size_t>(spanX) * spanZ, 0);

        for (int32_t gz = minGz; gz <= maxGz; ++gz) {
            float pz = static_cast<float>(gz) * sampleSpacing;
            for (int32_t gx = minGx; gx <= maxGx; ++gx) {
                float px = static_cast<float>(gx) * sampleSpacing;
                float dist = std::sqrt((px - worldX) * (px - worldX) + (pz - worldZ) * (pz - worldZ));
                if (dist <= r) {
                    float f = CalculateFalloff(dist, r, brush.falloff);
                    float currentH = SampleGlobalHeightIndex(gx, gz);
                    float avg = 0.0f;
                    int32_t count = 0;
                    for (int32_t dz = -1; dz <= 1; ++dz) {
                        for (int32_t dx = -1; dx <= 1; ++dx) {
                            avg += SampleGlobalHeightIndex(gx + dx, gz + dz);
                            count++;
                        }
                    }
                    if (count > 0) {
                        avg /= static_cast<float>(count);
                        float factor = std::clamp(brush.strength * f * 0.65f * (deltaTime / 0.016f), 0.0f, 1.0f);
                        size_t idx = static_cast<size_t>(gz - minGz) * spanX + (gx - minGx);
                        newHeights[idx] = currentH + (avg - currentH) * factor;
                        modifiedMask[idx] = 1;
                    }
                }
            }
        }

        for (int32_t gz = minGz; gz <= maxGz; ++gz) {
            for (int32_t gx = minGx; gx <= maxGx; ++gx) {
                size_t idx = static_cast<size_t>(gz - minGz) * spanX + (gx - minGx);
                if (modifiedMask[idx]) {
                    SetGlobalHeightIndex(gx, gz, newHeights[idx]);
                }
            }
        }
        return;
    }

    // Raise, Lower, Flatten, Set Height
    for (int32_t cz = minCz; cz <= maxCz; ++cz) {
        for (int32_t cx = minCx; cx <= maxCx; ++cx) {
            auto chunk = GetOrCreateChunk(cx, cz);
            if (!chunk) continue;
            recordUndoSnapshot(cx, cz, chunk);

            float chunkOriginX = static_cast<float>(cx) * m_activeChunkSize;
            float chunkOriginZ = static_cast<float>(cz) * m_activeChunkSize;
            int32_t res = chunk->GetResolution();

            for (int32_t z = 0; z < res; ++z) {
                float pz = chunkOriginZ + static_cast<float>(z) * sampleSpacing;
                for (int32_t x = 0; x < res; ++x) {
                    float px = chunkOriginX + static_cast<float>(x) * sampleSpacing;
                    float dist = std::sqrt((px - worldX) * (px - worldX) + (pz - worldZ) * (pz - worldZ));
                    if (dist <= r) {
                        float f = CalculateFalloff(dist, r, brush.falloff);
                        if (brush.shape == BrushShape::NOISE_BRUSH) {
                            float n = SculptFbmNoise2D(px * 0.12f, pz * 0.12f);
                            float hardMask = (dist <= r * 0.80f) ? 1.0f : f * 1.35f;
                            f = std::clamp(hardMask * (0.22f + n * 1.25f), 0.0f, 1.0f);
                        }
                        float currentH = chunk->GetHeight(x, z);
                        float strengthScale = m_isMapConfigured ? 14.0f : 5.0f;
                        float delta = brush.strength * f * strengthScale * (deltaTime / 0.016f);
                        if (brush.invert) delta = -delta;

                        float newH = currentH;
                        switch (brush.tool) {
                            case SculptTool::RAISE:
                                newH = currentH + delta;
                                break;
                            case SculptTool::LOWER:
                                newH = currentH - delta;
                                break;
                            case SculptTool::FLATTEN: {
                                float diff = flattenTarget - currentH;
                                float factor = std::min(1.0f, brush.strength * f * 0.55f * (deltaTime / 0.016f));
                                newH = currentH + diff * factor;
                                break;
                            }
                            case SculptTool::SET_HEIGHT:
                                newH = brush.targetHeight;
                                break;
                            default:
                                newH = currentH + delta;
                                break;
                        }
                        chunk->SetHeight(x, z, newH);
                    }
                }
            }
            m_dirtyChunks.insert({cx, cz});
        }
    }
}

void TerrainWorld::ApplyTerrainStamp(float worldX, float worldZ, StampShape shape,
                                     float radiusMeters, float heightMeters, float rotationDeg) {
    if (!m_inStroke) {
        BeginStroke();
    }

    float r = std::max(2.0f, radiusMeters);
    float amp = std::clamp(heightMeters, 1.0f, 220.0f);
    float rad = rotationDeg * (3.1415926535f / 180.0f);
    float cosR = std::cos(rad);
    float sinR = std::sin(rad);

    const int32_t stepPerChunk = m_activeChunkResolution - 1;
    if (stepPerChunk <= 0) return;
    const float sampleSpacing = m_activeChunkSize / static_cast<float>(stepPerChunk);

    int32_t minCx = static_cast<int32_t>(std::floor((worldX - r) / m_activeChunkSize));
    int32_t maxCx = static_cast<int32_t>(std::floor((worldX + r) / m_activeChunkSize));
    int32_t minCz = static_cast<int32_t>(std::floor((worldZ - r) / m_activeChunkSize));
    int32_t maxCz = static_cast<int32_t>(std::floor((worldZ + r) / m_activeChunkSize));
    if (m_isMapConfigured) {
        minCx = std::max(0, minCx); minCz = std::max(0, minCz);
        maxCx = std::min(m_mapConfig.chunksPerAxis - 1, maxCx);
        maxCz = std::min(m_mapConfig.chunksPerAxis - 1, maxCz);
    }

    for (int32_t cz = minCz; cz <= maxCz; ++cz) {
        for (int32_t cx = minCx; cx <= maxCx; ++cx) {
            auto chunk = GetOrCreateChunk(cx, cz);
            if (!chunk) continue;
            auto key = std::make_pair(cx, cz);
            if (m_strokeInitialHeights.find(key) == m_strokeInitialHeights.end()) {
                m_strokeInitialHeights[key] = chunk->GetHeightmap();
                m_strokeInitialSplats[key] = chunk->ExportSplatData();
            }
        }
    }

    int32_t minGx = static_cast<int32_t>(std::floor((worldX - r) / sampleSpacing));
    int32_t maxGx = static_cast<int32_t>(std::ceil((worldX + r) / sampleSpacing));
    int32_t minGz = static_cast<int32_t>(std::floor((worldZ - r) / sampleSpacing));
    int32_t maxGz = static_cast<int32_t>(std::ceil((worldZ + r) / sampleSpacing));
    if (m_isMapConfigured) {
        int32_t maxGlobal = m_mapConfig.chunksPerAxis * stepPerChunk;
        minGx = std::max(0, minGx); minGz = std::max(0, minGz);
        maxGx = std::min(maxGlobal, maxGx); maxGz = std::min(maxGlobal, maxGz);
    }

    const float centerBaseH = GetHeightAt(worldX, worldZ);
    const float plateauTargetH = centerBaseH + amp;

    for (int32_t gz = minGz; gz <= maxGz; ++gz) {
        float wz = static_cast<float>(gz) * sampleSpacing;
        float dz = wz - worldZ;
        for (int32_t gx = minGx; gx <= maxGx; ++gx) {
            float wx = static_cast<float>(gx) * sampleSpacing;
            float dx = wx - worldX;

            // Rotate into stamp-local [-1, 1] UV coordinates
            float u = (dx * cosR + dz * sinR) / r;
            float v = (-dx * sinR + dz * cosR) / r;
            float d = std::sqrt(u * u + v * v);
            if (d >= 1.0f) continue;

            float feather = 1.0f - (3.0f * d * d - 2.0f * d * d * d);
            float curH = SampleGlobalHeightIndex(gx, gz);
            float newH = curH;

            switch (shape) {
                case StampShape::HILL: {
                    float fbm = 0.78f + 0.34f * SculptFbmNoise2D(u * 2.4f + 4.2f, v * 2.4f - 3.1f);
                    float dome = std::pow(std::cos(d * 1.570796f), 1.45f);
                    newH = curH + amp * dome * fbm;
                    break;
                }
                case StampShape::RIDGE: {
                    float along = std::cos(std::clamp(std::abs(u), 0.0f, 1.0f) * 1.570796f);
                    float spine = std::exp(-v * v * 7.5f);
                    float crag = 0.75f + 0.45f * (1.0f - std::abs(SculptFbmNoise2D(u * 3.0f, v * 3.0f) * 2.0f - 1.0f));
                    newH = curH + amp * std::max(0.0f, along) * spine * feather * crag;
                    break;
                }
                case StampShape::CRATER: {
                    float edgeFade = std::clamp((1.0f - d) / 0.28f, 0.0f, 1.0f);
                    float smoothEdge = edgeFade * edgeFade * (3.0f - 2.0f * edgeFade);
                    float rim = std::exp(-std::pow((d - 0.66f) / 0.13f, 2.0f)) * 0.42f;
                    float bowl = (d < 0.56f) ? -std::pow(1.0f - d / 0.56f, 1.4f) * 0.92f : 0.0f;
                    newH = curH + amp * (rim + bowl) * smoothEdge;
                    break;
                }
                case StampShape::PLATEAU: {
                    float flatMask = 1.0f - std::clamp((d - 0.58f) / 0.38f, 0.0f, 1.0f);
                    float smoothFlat = flatMask * flatMask * (3.0f - 2.0f * flatMask);
                    newH = curH + (plateauTargetH - curH) * smoothFlat;
                    break;
                }
            }
            SetGlobalHeightIndex(gx, gz, newH);
        }
    }
    m_splatDirty = true;
}

void TerrainWorld::SmoothEntireTerrainGaussian(int32_t passes) {
    passes = std::clamp(passes, 1, 6);
    const int32_t chunksPerAxis = m_isMapConfigured ? m_mapConfig.chunksPerAxis : 1;
    const int32_t chunkRes = m_activeChunkResolution;
    const int32_t stepPerChunk = chunkRes - 1;
    const int32_t globalMax = chunksPerAxis * stepPerChunk;
    if (globalMax <= 2) return;

    if (!m_inStroke) {
        BeginStroke();
    }
    for (int32_t cz = 0; cz < chunksPerAxis; ++cz) {
        for (int32_t cx = 0; cx < chunksPerAxis; ++cx) {
            if (auto c = GetChunk(cx, cz)) {
                auto key = std::make_pair(cx, cz);
                if (m_strokeInitialHeights.find(key) == m_strokeInitialHeights.end()) {
                    m_strokeInitialHeights[key] = c->GetHeightmap();
                    m_strokeInitialSplats[key] = c->ExportSplatData();
                }
            }
        }
    }

    const int32_t dim = globalMax + 1;
    std::vector<float> bufA(static_cast<size_t>(dim) * dim, 0.0f);
    std::vector<float> bufB(static_cast<size_t>(dim) * dim, 0.0f);

    for (int32_t gz = 0; gz < dim; ++gz) {
        for (int32_t gx = 0; gx < dim; ++gx) {
            bufA[static_cast<size_t>(gz) * dim + gx] = SampleGlobalHeightIndex(gx, gz);
        }
    }

    static constexpr float kGauss[3][3] = {
        {1.f / 16.f, 2.f / 16.f, 1.f / 16.f},
        {2.f / 16.f, 4.f / 16.f, 2.f / 16.f},
        {1.f / 16.f, 2.f / 16.f, 1.f / 16.f}
    };

    for (int32_t pass = 0; pass < passes; ++pass) {
        for (int32_t gz = 0; gz < dim; ++gz) {
            for (int32_t gx = 0; gx < dim; ++gx) {
                float sum = 0.0f;
                for (int32_t dz = -1; dz <= 1; ++dz) {
                    int32_t sz = std::clamp(gz + dz, 0, dim - 1);
                    for (int32_t dx = -1; dx <= 1; ++dx) {
                        int32_t sx = std::clamp(gx + dx, 0, dim - 1);
                        sum += bufA[static_cast<size_t>(sz) * dim + sx] * kGauss[dz + 1][dx + 1];
                    }
                }
                bufB[static_cast<size_t>(gz) * dim + gx] = sum;
            }
        }
        bufA.swap(bufB);
    }

    for (int32_t gz = 0; gz < dim; ++gz) {
        for (int32_t gx = 0; gx < dim; ++gx) {
            SetGlobalHeightIndex(gx, gz, bufA[static_cast<size_t>(gz) * dim + gx]);
        }
    }
}

std::vector<SplinePoint> TerrainWorld::SampleCatmullRomSpline(const std::vector<SplinePoint>& controlPts,
                                                              int32_t samplesPerSegment) {
    if (controlPts.size() < 2) return controlPts;
    samplesPerSegment = std::clamp(samplesPerSegment, 4, 32);

    std::vector<SplinePoint> out;
    const size_t n = controlPts.size();
    out.reserve((n - 1) * static_cast<size_t>(samplesPerSegment) + 1);

    auto catmull = [](float p0, float p1, float p2, float p3, float t) -> float {
        float t2 = t * t;
        float t3 = t2 * t;
        return 0.5f * ((2.0f * p1) +
                       (-p0 + p2) * t +
                       (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                       (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
    };

    for (size_t i = 0; i + 1 < n; ++i) {
        const SplinePoint& p0 = (i == 0) ? controlPts[0] : controlPts[i - 1];
        const SplinePoint& p1 = controlPts[i];
        const SplinePoint& p2 = controlPts[i + 1];
        const SplinePoint& p3 = (i + 2 < n) ? controlPts[i + 2] : controlPts[n - 1];

        for (int32_t s = 0; s < samplesPerSegment; ++s) {
            float t = static_cast<float>(s) / static_cast<float>(samplesPerSegment);
            SplinePoint sp;
            sp.x = catmull(p0.x, p1.x, p2.x, p3.x, t);
            sp.y = catmull(p0.y, p1.y, p2.y, p3.y, t);
            sp.z = catmull(p0.z, p1.z, p2.z, p3.z, t);
            out.push_back(sp);
        }
    }
    out.push_back(controlPts.back());
    return out;
}

void TerrainWorld::ApplyRoadSplineFlattenAndPaint(const std::vector<SplinePoint>& controlPts,
                                                  float roadWidthMeters,
                                                  bool flattenTerrain,
                                                  bool paintRoadSplat) {
    if (controlPts.size() < 2) return;
    if (!flattenTerrain && !paintRoadSplat) return;

    auto dense = SampleCatmullRomSpline(controlPts, 14);
    if (dense.size() < 2) return;

    if (!m_inStroke) {
        BeginStroke();
    }

    float w = std::clamp(roadWidthMeters, 3.0f, 40.0f);
    float outerRadius = w * 1.25f;

    float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
    for (const auto& pt : dense) {
        minX = std::min(minX, pt.x - outerRadius);
        maxX = std::max(maxX, pt.x + outerRadius);
        minZ = std::min(minZ, pt.z - outerRadius);
        maxZ = std::max(maxZ, pt.z + outerRadius);
    }

    int32_t minCx = static_cast<int32_t>(std::floor(minX / m_activeChunkSize));
    int32_t maxCx = static_cast<int32_t>(std::floor(maxX / m_activeChunkSize));
    int32_t minCz = static_cast<int32_t>(std::floor(minZ / m_activeChunkSize));
    int32_t maxCz = static_cast<int32_t>(std::floor(maxZ / m_activeChunkSize));
    if (m_isMapConfigured) {
        minCx = std::max(0, minCx); minCz = std::max(0, minCz);
        maxCx = std::min(m_mapConfig.chunksPerAxis - 1, maxCx);
        maxCz = std::min(m_mapConfig.chunksPerAxis - 1, maxCz);
    }

    for (int32_t cz = minCz; cz <= maxCz; ++cz) {
        for (int32_t cx = minCx; cx <= maxCx; ++cx) {
            auto c = GetOrCreateChunk(cx, cz);
            if (!c) continue;
            auto key = std::make_pair(cx, cz);
            if (m_strokeInitialHeights.find(key) == m_strokeInitialHeights.end()) {
                m_strokeInitialHeights[key] = c->GetHeightmap();
                m_strokeInitialSplats[key] = c->ExportSplatData();
            }
        }
    }

    auto closestDistAndY = [&](float wx, float wz, float& outY) -> float {
        float bestDistSq = 1e18f;
        outY = 0.0f;
        for (size_t i = 0; i + 1 < dense.size(); ++i) {
            const auto& a = dense[i];
            const auto& b = dense[i + 1];
            float sx = b.x - a.x;
            float sz = b.z - a.z;
            float lenSq = sx * sx + sz * sz;
            float t = (lenSq > 1e-5f)
                ? std::clamp(((wx - a.x) * sx + (wz - a.z) * sz) / lenSq, 0.0f, 1.0f)
                : 0.0f;
            float px = a.x + sx * t;
            float pz = a.z + sz * t;
            float dSq = (wx - px) * (wx - px) + (wz - pz) * (wz - pz);
            if (dSq < bestDistSq) {
                bestDistSq = dSq;
                outY = a.y + (b.y - a.y) * t;
            }
        }
        return std::sqrt(bestDistSq);
    };

    if (flattenTerrain) {
        const int32_t stepPerChunk = m_activeChunkResolution - 1;
        if (stepPerChunk > 0) {
            const float spacing = m_activeChunkSize / static_cast<float>(stepPerChunk);
            int32_t minGx = static_cast<int32_t>(std::floor(minX / spacing));
            int32_t maxGx = static_cast<int32_t>(std::ceil(maxX / spacing));
            int32_t minGz = static_cast<int32_t>(std::floor(minZ / spacing));
            int32_t maxGz = static_cast<int32_t>(std::ceil(maxZ / spacing));
            if (m_isMapConfigured) {
                int32_t maxG = m_mapConfig.chunksPerAxis * stepPerChunk;
                minGx = std::max(0, minGx); minGz = std::max(0, minGz);
                maxGx = std::min(maxG, maxGx); maxGz = std::min(maxG, maxGz);
            }

            float innerHalf = w * 0.55f;
            for (int32_t gz = minGz; gz <= maxGz; ++gz) {
                float wz = static_cast<float>(gz) * spacing;
                for (int32_t gx = minGx; gx <= maxGx; ++gx) {
                    float wx = static_cast<float>(gx) * spacing;
                    float targetY = 0.0f;
                    float d = closestDistAndY(wx, wz, targetY);
                    if (d <= outerRadius) {
                        float blend = 1.0f;
                        if (d > innerHalf) {
                            float t = (d - innerHalf) / std::max(0.01f, outerRadius - innerHalf);
                            blend = 1.0f - (3.0f * t * t - 2.0f * t * t * t);
                        }
                        float curH = SampleGlobalHeightIndex(gx, gz);
                        SetGlobalHeightIndex(gx, gz, curH + (targetY - curH) * blend);
                    }
                }
            }
        }
    }

    if (paintRoadSplat) {
        int32_t maxLayers = m_isMapConfigured ? 4 : TerrainChunk::MAX_LAYERS;
        if (maxLayers >= 4) {
            float paintInner = w * 0.48f;
            float paintOuter = w * 0.78f;
            for (int32_t cz = minCz; cz <= maxCz; ++cz) {
                for (int32_t cx = minCx; cx <= maxCx; ++cx) {
                    auto chunk = GetChunk(cx, cz);
                    if (!chunk) continue;
                    float orgX = static_cast<float>(cx) * m_activeChunkSize;
                    float orgZ = static_cast<float>(cz) * m_activeChunkSize;
                    int32_t sRes = chunk->GetSplatResolution();
                    for (int32_t sz = 0; sz < sRes; ++sz) {
                        float wz = orgZ + (static_cast<float>(sz) + 0.5f) / sRes * m_activeChunkSize;
                        for (int32_t sx = 0; sx < sRes; ++sx) {
                            float wx = orgX + (static_cast<float>(sx) + 0.5f) / sRes * m_activeChunkSize;
                            float dummyY = 0.0f;
                            float d = closestDistAndY(wx, wz, dummyY);
                            if (d <= paintOuter) {
                                float blend = 1.0f;
                                if (d > paintInner) {
                                    float t = (d - paintInner) / std::max(0.01f, paintOuter - paintInner);
                                    blend = 1.0f - (3.0f * t * t - 2.0f * t * t * t);
                                }
                                for (int32_t l = 0; l < maxLayers; ++l) {
                                    float curW = static_cast<float>(chunk->GetSplatWeight(l, sx, sz));
                                    float newW = (l == 3)
                                        ? curW + blend * (255.0f - curW)
                                        : curW * (1.0f - blend);
                                    chunk->SetSplatWeight(l, sx, sz, static_cast<uint8_t>(std::clamp(newW, 0.0f, 255.0f)));
                                }
                            }
                        }
                    }
                    m_dirtyChunks.insert({cx, cz});
                }
            }
            m_splatDirty = true;
        }
    }
}

std::unique_ptr<TerrainUndoStroke> TerrainWorld::EndStroke() {
    if (!m_inStroke) return nullptr;
    m_inStroke = false;
    m_hasFlattenTarget = false;

    auto stroke = std::make_unique<TerrainUndoStroke>();
    for (const auto& [key, initialH] : m_strokeInitialHeights) {
        auto chunk = GetChunk(key.first, key.second);
        if (chunk) {
            ChunkStrokeSnapshot snap;
            snap.chunkX = key.first;
            snap.chunkZ = key.second;
            snap.beforeHeightmap = initialH;
            snap.afterHeightmap = chunk->GetHeightmap();

            auto splatIt = m_strokeInitialSplats.find(key);
            if (splatIt != m_strokeInitialSplats.end()) {
                snap.beforeSplat = splatIt->second;
                snap.afterSplat = chunk->ExportSplatData();
            }

            stroke->chunkSnapshots.push_back(std::move(snap));
        }
    }

    m_strokeInitialHeights.clear();
    m_strokeInitialSplats.clear();

    m_undoStack.push_back(std::make_unique<TerrainUndoStroke>(*stroke));
    m_redoStack.clear();
    EnforceUndoBudget();

    return stroke;
}

void TerrainWorld::EnforceUndoBudget() {
    size_t maxEntries = m_isMapConfigured ? m_mapConfig.maxUndoEntries : 50;
    size_t maxBytes = m_isMapConfigured ? m_mapConfig.maxUndoBytes : (64 * 1024 * 1024);

    while (m_undoStack.size() > maxEntries && m_undoStack.size() > 1) {
        m_undoStack.erase(m_undoStack.begin());
    }
    while (GetUndoMemoryBytes() > maxBytes && m_undoStack.size() > 1) {
        m_undoStack.erase(m_undoStack.begin());
    }
}

size_t TerrainWorld::GetUndoMemoryBytes() const noexcept {
    size_t total = 0;
    for (const auto& s : m_undoStack) {
        if (s) total += s->MemoryBytes();
    }
    return total;
}

bool TerrainWorld::Undo() {
    if (m_undoStack.empty()) return false;
    auto stroke = std::move(m_undoStack.back());
    m_undoStack.pop_back();

    stroke->ApplyUndo(m_chunks);
    for (const auto& snap : stroke->chunkSnapshots) {
        m_dirtyChunks.insert({snap.chunkX, snap.chunkZ});
    }
    m_splatDirty = true;
    m_redoStack.push_back(std::move(stroke));
    return true;
}

bool TerrainWorld::Redo() {
    if (m_redoStack.empty()) return false;
    auto stroke = std::move(m_redoStack.back());
    m_redoStack.pop_back();

    stroke->ApplyRedo(m_chunks);
    for (const auto& snap : stroke->chunkSnapshots) {
        m_dirtyChunks.insert({snap.chunkX, snap.chunkZ});
    }
    m_splatDirty = true;
    m_undoStack.push_back(std::move(stroke));
    return true;
}

void TerrainWorld::ConsumeDirtyChunks(std::vector<std::pair<int32_t, int32_t>>& outDirtyChunks) {
    outDirtyChunks.clear();
    outDirtyChunks.reserve(m_dirtyChunks.size());
    for (const auto& key : m_dirtyChunks) {
        outDirtyChunks.push_back(key);
    }
    m_dirtyChunks.clear();
}

bool TerrainWorld::ConsumeSplatDirty() noexcept {
    bool was = m_splatDirty;
    m_splatDirty = false;
    return was;
}

std::vector<TerrainWorld::SavedChunkFile> TerrainWorld::ExportModifiedChunks() const {
    std::vector<SavedChunkFile> files;
    for (const auto& [key, chunk] : m_chunks) {
        if (chunk && chunk->IsModified()) {
            std::string baseName = "terrain/h_" + std::to_string(key.first) + "_" + std::to_string(key.second) + ".r16";
            files.push_back({baseName, chunk->ExportR16()});

            std::string splatName = "terrain/s_" + std::to_string(key.first) + "_" + std::to_string(key.second) + ".bin";
            files.push_back({splatName, chunk->ExportSplatData()});
        }
    }
    return files;
}

bool TerrainWorld::ExportCompactState(int32_t targetGridRes, int32_t targetSplatRes,
                                      std::vector<uint16_t>& outHeightsR16,
                                      std::vector<uint8_t>& outSplatRgba) const {
    if (targetGridRes < 2 || targetSplatRes < 2) return false;
    float worldSize = GetWorldSizeMeters();
    float minH = m_isMapConfigured ? m_mapConfig.minHeight : -50.0f;
    float maxH = m_isMapConfigured ? m_mapConfig.maxHeight : 450.0f;
    float span = std::max(1.0f, maxH - minH);

    outHeightsR16.resize(static_cast<size_t>(targetGridRes) * targetGridRes);
    for (int32_t z = 0; z < targetGridRes; ++z) {
        float wz = static_cast<float>(z) / (targetGridRes - 1) * (worldSize - 1e-4f);
        for (int32_t x = 0; x < targetGridRes; ++x) {
            float wx = static_cast<float>(x) / (targetGridRes - 1) * (worldSize - 1e-4f);
            float h = GetHeightAt(wx, wz);
            float t = std::clamp((h - minH) / span, 0.0f, 1.0f);
            outHeightsR16[static_cast<size_t>(z) * targetGridRes + x] = static_cast<uint16_t>(t * 65535.0f + 0.5f);
        }
    }
    SampleWorldSplatRGBA(targetSplatRes, targetSplatRes, outSplatRgba);
    return true;
}

bool TerrainWorld::ImportCompactState(int32_t gridRes, int32_t splatRes,
                                      const uint16_t* heightsR16, size_t heightCount,
                                      const uint8_t* splatRgba, size_t splatBytes,
                                      float worldSizeMeters, float minHeight, float maxHeight) {
    if (!heightsR16 || gridRes < 2 || heightCount != static_cast<size_t>(gridRes) * gridRes) return false;

    MapTerrainConfig cfg;
    cfg.worldSizeMeters = worldSizeMeters;
    cfg.chunksPerAxis = 16;
    cfg.chunkResolution = 65;
    cfg.splatResolution = 64;
    cfg.minHeight = minHeight;
    cfg.maxHeight = maxHeight;
    ConfigureMap(cfg);

    std::vector<float> norm(heightCount);
    for (size_t i = 0; i < heightCount; ++i) {
        norm[i] = static_cast<float>(heightsR16[i]) / 65535.0f;
    }
    ImportHeightmapGrid(norm.data(), gridRes, gridRes, minHeight, maxHeight, false);

    if (splatRgba && splatRes >= 2 && splatBytes == static_cast<size_t>(splatRes) * splatRes * 4) {
        for (int32_t cz = 0; cz < m_mapConfig.chunksPerAxis; ++cz) {
            for (int32_t cx = 0; cx < m_mapConfig.chunksPerAxis; ++cx) {
                auto chunk = GetChunk(cx, cz);
                if (!chunk) continue;
                int32_t cSplatRes = chunk->GetSplatResolution();
                float originX = static_cast<float>(cx) * m_activeChunkSize;
                float originZ = static_cast<float>(cz) * m_activeChunkSize;

                for (int32_t sz = 0; sz < cSplatRes; ++sz) {
                    float wz = originZ + (static_cast<float>(sz) + 0.5f) / cSplatRes * m_activeChunkSize;
                    int32_t srcZ = std::clamp(static_cast<int32_t>(wz / worldSizeMeters * splatRes), 0, splatRes - 1);
                    for (int32_t sx = 0; sx < cSplatRes; ++sx) {
                        float wx = originX + (static_cast<float>(sx) + 0.5f) / cSplatRes * m_activeChunkSize;
                        int32_t srcX = std::clamp(static_cast<int32_t>(wx / worldSizeMeters * splatRes), 0, splatRes - 1);
                        size_t srcIdx = (static_cast<size_t>(srcZ) * splatRes + srcX) * 4;
                        chunk->SetSplatWeight(0, sx, sz, splatRgba[srcIdx + 0]);
                        chunk->SetSplatWeight(1, sx, sz, splatRgba[srcIdx + 1]);
                        chunk->SetSplatWeight(2, sx, sz, splatRgba[srcIdx + 2]);
                        chunk->SetSplatWeight(3, sx, sz, splatRgba[srcIdx + 3]);
                    }
                }
            }
        }
        m_splatDirty = true;
    }
    return true;
}

void TerrainWorld::SampleGlobalSplatWeights(int32_t gx, int32_t gz, std::array<uint8_t, 4>& outRgba) const noexcept {
    const int32_t stepPerChunk = m_activeChunkResolution - 1;
    int32_t chunksPerAxis = GetChunksPerAxis();
    int32_t totalSteps = chunksPerAxis * stepPerChunk;
    float u = std::clamp(static_cast<float>(gx) / std::max(1, totalSteps), 0.0f, 0.9999f);
    float v = std::clamp(static_cast<float>(gz) / std::max(1, totalSteps), 0.0f, 0.9999f);

    float wx = u * GetWorldSizeMeters();
    float wz = v * GetWorldSizeMeters();
    int32_t cx = std::clamp(static_cast<int32_t>(std::floor(wx / m_activeChunkSize)), 0, chunksPerAxis - 1);
    int32_t cz = std::clamp(static_cast<int32_t>(std::floor(wz / m_activeChunkSize)), 0, chunksPerAxis - 1);
    auto chunk = GetChunk(cx, cz);
    if (!chunk) {
        outRgba = {255, 0, 0, 0};
        return;
    }
    float lx = wx - cx * m_activeChunkSize;
    float lz = wz - cz * m_activeChunkSize;
    int32_t sRes = chunk->GetSplatResolution();
    int32_t sx = std::clamp(static_cast<int32_t>(lx / m_activeChunkSize * sRes), 0, sRes - 1);
    int32_t sz = std::clamp(static_cast<int32_t>(lz / m_activeChunkSize * sRes), 0, sRes - 1);
    outRgba = {
        chunk->GetSplatWeight(0, sx, sz),
        chunk->GetSplatWeight(1, sx, sz),
        chunk->GetSplatWeight(2, sx, sz),
        chunk->GetSplatWeight(3, sx, sz)
    };
}

namespace {

std::string EscapeJsonExportName(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (static_cast<unsigned char>(c) >= 0x20) out.push_back(c);
    }
    return out;
}

void ComposeExportEulerMat3(const float rotDeg[3], const float scale[3], float outM[9]) {
    constexpr float kDeg = 3.1415926535f / 180.0f;
    float rx = rotDeg[0] * kDeg, ry = rotDeg[1] * kDeg, rz = rotDeg[2] * kDeg;
    float cx = std::cos(rx), sx = std::sin(rx);
    float cy = std::cos(ry), sy = std::sin(ry);
    float cz = std::cos(rz), sz = std::sin(rz);
    // Matches ComposeEulerTRS column-major 3x3 (Ry * Rx * Rz * S)
    outM[0] = (cy * cz + sy * sx * sz) * scale[0];
    outM[1] = (cx * sz) * scale[0];
    outM[2] = (-sy * cz + cy * sx * sz) * scale[0];
    outM[3] = (-cy * sz + sy * sx * cz) * scale[1];
    outM[4] = (cx * cz) * scale[1];
    outM[5] = (sy * sz + cy * sx * cz) * scale[1];
    outM[6] = (sy * cx) * scale[2];
    outM[7] = (-sx) * scale[2];
    outM[8] = (cy * cx) * scale[2];
}

void EulerDegToQuatXYZW(const float rotDeg[3], float outQ[4]) {
    constexpr float kHalfDeg = 0.5f * 3.1415926535f / 180.0f;
    float hx = rotDeg[0] * kHalfDeg, hy = rotDeg[1] * kHalfDeg, hz = rotDeg[2] * kHalfDeg;
    float sx = std::sin(hx), cx = std::cos(hx);
    float sy = std::sin(hy), cy = std::cos(hy);
    float sz = std::sin(hz), cz = std::cos(hz);
    // Multiply Qy * (Qx * Qz)
    float tx = sx * cz, ty = sx * sz, tz = cx * sz, tw = cx * cz;
    outQ[0] = cy * tx + sy * tz;
    outQ[1] = cy * ty + sy * tw;
    outQ[2] = cy * tz - sy * tx;
    outQ[3] = cy * tw - sy * ty;
    float len = std::sqrt(outQ[0]*outQ[0] + outQ[1]*outQ[1] + outQ[2]*outQ[2] + outQ[3]*outQ[3]);
    if (len > 1e-6f) {
        outQ[0] /= len; outQ[1] /= len; outQ[2] /= len; outQ[3] /= len;
    } else {
        outQ[0] = outQ[1] = outQ[2] = 0.0f; outQ[3] = 1.0f;
    }
}

} // namespace

bool TerrainWorld::ExportTerrainObj(const std::string& filePath, int32_t lodStep, bool includeVertexColors) const {
    return ExportSceneObj(filePath, lodStep, includeVertexColors, {}, {});
}

bool TerrainWorld::ExportTerrainGlb(const std::string& filePath, int32_t lodStep, bool includeVertexColors) const {
    return ExportSceneGlb(filePath, lodStep, includeVertexColors, {}, {});
}

bool TerrainWorld::ExportSceneObj(const std::string& filePath, int32_t lodStep, bool includeVertexColors,
                                  const std::vector<ExportSubMeshData>& extraAssets,
                                  const std::vector<ExportPropInstanceRef>& propInstances) const {
    if (filePath.empty()) return false;
    std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;

    int32_t chunksPerAxis = GetChunksPerAxis();
    int32_t stepPerChunk = m_activeChunkResolution - 1;
    int32_t totalSteps = chunksPerAxis * stepPerChunk;
    lodStep = std::clamp(lodStep, 1, std::max(1, stepPerChunk));
    while (lodStep > 1 && (stepPerChunk % lodStep) != 0) {
        lodStep >>= 1;
    }

    int32_t gridW = totalSteps / lodStep + 1;
    float worldSize = GetWorldSizeMeters();
    float spacing = worldSize / static_cast<float>(totalSteps);

    out << "# QivForge Complete Scene Export\n";
    out << "# Size: " << worldSize << "m x " << worldSize << "m, Grid: " << gridW << "x" << gridW << "\n";
    out << "o QivForgeTerrain\n";
    out << std::fixed << std::setprecision(4);

    // Layer palette colors: Grass, Sand, Rock, Road
    static constexpr float kColors[4][3] = {
        {0.28f, 0.56f, 0.22f}, // Grass
        {0.82f, 0.72f, 0.48f}, // Sand
        {0.46f, 0.44f, 0.42f}, // Rock
        {0.20f, 0.21f, 0.23f}  // Road
    };

    for (int32_t gz = 0; gz <= totalSteps; gz += lodStep) {
        for (int32_t gx = 0; gx <= totalSteps; gx += lodStep) {
            float x = static_cast<float>(gx) * spacing;
            float y = SampleGlobalHeightIndex(gx, gz);
            float z = static_cast<float>(gz) * spacing;
            if (includeVertexColors) {
                std::array<uint8_t, 4> w{};
                SampleGlobalSplatWeights(gx, gz, w);
                float sum = static_cast<float>(w[0] + w[1] + w[2] + w[3]);
                if (sum < 1.0f) sum = 1.0f;
                float r = (w[0] * kColors[0][0] + w[1] * kColors[1][0] + w[2] * kColors[2][0] + w[3] * kColors[3][0]) / sum;
                float g = (w[0] * kColors[0][1] + w[1] * kColors[1][1] + w[2] * kColors[2][1] + w[3] * kColors[3][1]) / sum;
                float b = (w[0] * kColors[0][2] + w[1] * kColors[1][2] + w[2] * kColors[2][2] + w[3] * kColors[3][2]) / sum;
                out << "v " << x << " " << y << " " << z << " " << r << " " << g << " " << b << "\n";
            } else {
                out << "v " << x << " " << y << " " << z << "\n";
            }
        }
    }

    for (int32_t gz = 0; gz <= totalSteps; gz += lodStep) {
        float v = static_cast<float>(gz) / static_cast<float>(totalSteps);
        for (int32_t gx = 0; gx <= totalSteps; gx += lodStep) {
            float u = static_cast<float>(gx) / static_cast<float>(totalSteps);
            out << "vt " << u << " " << v << "\n";
        }
    }

    for (int32_t gz = 0; gz <= totalSteps; gz += lodStep) {
        for (int32_t gx = 0; gx <= totalSteps; gx += lodStep) {
            float hL = SampleGlobalHeightIndex(std::max(0, gx - lodStep), gz);
            float hR = SampleGlobalHeightIndex(std::min(totalSteps, gx + lodStep), gz);
            float hD = SampleGlobalHeightIndex(gx, std::max(0, gz - lodStep));
            float hU = SampleGlobalHeightIndex(gx, std::min(totalSteps, gz + lodStep));
            float dx = static_cast<float>(std::min(totalSteps, gx + lodStep) - std::max(0, gx - lodStep)) * spacing;
            float dz = static_cast<float>(std::min(totalSteps, gz + lodStep) - std::max(0, gz - lodStep)) * spacing;
            float nx = (dx > 1e-4f) ? -(hR - hL) / dx : 0.0f;
            float nz = (dz > 1e-4f) ? -(hU - hD) / dz : 0.0f;
            float ny = 1.0f;
            float len = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (len < 1e-5f) len = 1.0f;
            out << "vn " << (nx / len) << " " << (ny / len) << " " << (nz / len) << "\n";
        }
    }

    for (int32_t row = 0; row < gridW - 1; ++row) {
        for (int32_t col = 0; col < gridW - 1; ++col) {
            int32_t tl = row * gridW + col + 1;
            int32_t tr = tl + 1;
            int32_t bl = (row + 1) * gridW + col + 1;
            int32_t br = bl + 1;
            out << "f " << tl << "/" << tl << "/" << tl << " "
                << bl << "/" << bl << "/" << bl << " "
                << tr << "/" << tr << "/" << tr << "\n";
            out << "f " << tr << "/" << tr << "/" << tr << " "
                << bl << "/" << bl << "/" << bl << " "
                << br << "/" << br << "/" << br << "\n";
        }
    }

    // Stream placed props into world space (no intermediate full-scene allocation)
    uint64_t objVertBase = static_cast<uint64_t>(gridW) * static_cast<uint64_t>(gridW);
    for (const auto& inst : propInstances) {
        if (inst.assetIndex < 0 || static_cast<size_t>(inst.assetIndex) >= extraAssets.size()) continue;
        const auto& asset = extraAssets[static_cast<size_t>(inst.assetIndex)];
        size_t vc = asset.positions.size() / 3;
        size_t tc = asset.indices.size() / 3;
        if (vc == 0 || tc == 0) continue;

        float m[9];
        ComposeExportEulerMat3(inst.rotDeg, inst.scale, m);
        out << "o " << (inst.name.empty() ? asset.name : inst.name) << "\n";

        bool hasColors = (asset.colors.size() == vc * 4);
        bool hasNorms = (asset.normals.size() == vc * 3);
        bool hasUvs = (asset.uvs.size() == vc * 2);

        for (size_t i = 0; i < vc; ++i) {
            float lx = asset.positions[i * 3 + 0];
            float ly = asset.positions[i * 3 + 1];
            float lz = asset.positions[i * 3 + 2];
            float wx = inst.pos[0] + m[0] * lx + m[3] * ly + m[6] * lz;
            float wy = inst.pos[1] + m[1] * lx + m[4] * ly + m[7] * lz;
            float wz = inst.pos[2] + m[2] * lx + m[5] * ly + m[8] * lz;
            if (includeVertexColors) {
                float cr = hasColors ? asset.colors[i * 4 + 0] : asset.baseColor[0];
                float cg = hasColors ? asset.colors[i * 4 + 1] : asset.baseColor[1];
                float cb = hasColors ? asset.colors[i * 4 + 2] : asset.baseColor[2];
                out << "v " << wx << " " << wy << " " << wz << " " << cr << " " << cg << " " << cb << "\n";
            } else {
                out << "v " << wx << " " << wy << " " << wz << "\n";
            }
        }
        for (size_t i = 0; i < vc; ++i) {
            float u = hasUvs ? asset.uvs[i * 2 + 0] : 0.0f;
            float v = hasUvs ? asset.uvs[i * 2 + 1] : 0.0f;
            out << "vt " << u << " " << v << "\n";
        }
        for (size_t i = 0; i < vc; ++i) {
            float nx = hasNorms ? asset.normals[i * 3 + 0] : 0.0f;
            float ny = hasNorms ? asset.normals[i * 3 + 1] : 1.0f;
            float nz = hasNorms ? asset.normals[i * 3 + 2] : 0.0f;
            float wnx = m[0] * nx + m[3] * ny + m[6] * nz;
            float wny = m[1] * nx + m[4] * ny + m[7] * nz;
            float wnz = m[2] * nx + m[5] * ny + m[8] * nz;
            float nl = std::sqrt(wnx * wnx + wny * wny + wnz * wnz);
            if (nl > 1e-5f) { wnx /= nl; wny /= nl; wnz /= nl; }
            else { wnx = 0.0f; wny = 1.0f; wnz = 0.0f; }
            out << "vn " << wnx << " " << wny << " " << wnz << "\n";
        }
        for (size_t t = 0; t < tc; ++t) {
            uint64_t a = objVertBase + asset.indices[t * 3 + 0] + 1;
            uint64_t b = objVertBase + asset.indices[t * 3 + 1] + 1;
            uint64_t c = objVertBase + asset.indices[t * 3 + 2] + 1;
            out << "f " << a << "/" << a << "/" << a << " "
                << b << "/" << b << "/" << b << " "
                << c << "/" << c << "/" << c << "\n";
        }
        objVertBase += vc;
    }

    out.flush();
    return out.good();
}

bool TerrainWorld::ExportSceneGlb(const std::string& filePath, int32_t lodStep, bool includeVertexColors,
                                  const std::vector<ExportSubMeshData>& extraAssets,
                                  const std::vector<ExportPropInstanceRef>& propInstances) const {
    if (filePath.empty()) return false;
    std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;

    int32_t chunksPerAxis = GetChunksPerAxis();
    int32_t stepPerChunk = m_activeChunkResolution - 1;
    int32_t totalSteps = chunksPerAxis * stepPerChunk;
    lodStep = std::clamp(lodStep, 1, std::max(1, stepPerChunk));
    while (lodStep > 1 && (stepPerChunk % lodStep) != 0) {
        lodStep >>= 1;
    }

    int32_t gridW = totalSteps / lodStep + 1;
    uint32_t vertexCount = static_cast<uint32_t>(gridW) * static_cast<uint32_t>(gridW);
    uint32_t indexCount = static_cast<uint32_t>(gridW - 1) * static_cast<uint32_t>(gridW - 1) * 6u;
    float worldSize = GetWorldSizeMeters();
    float spacing = worldSize / static_cast<float>(totalSteps);

    float minY = 1e9f;
    float maxY = -1e9f;
    for (int32_t gz = 0; gz <= totalSteps; gz += lodStep) {
        for (int32_t gx = 0; gx <= totalSteps; gx += lodStep) {
            float y = SampleGlobalHeightIndex(gx, gz);
            minY = std::min(minY, y);
            maxY = std::max(maxY, y);
        }
    }
    if (minY > maxY) { minY = 0.0f; maxY = 0.0f; }

    struct GlbAssetLayout {
        uint32_t vc = 0, ic = 0;
        uint32_t posOff = 0, posLen = 0;
        uint32_t normOff = 0, normLen = 0;
        uint32_t uvOff = 0, uvLen = 0;
        uint32_t colOff = 0, colLen = 0;
        uint32_t idxOff = 0, idxLen = 0;
        float mn[3] = {0, 0, 0};
        float mx[3] = {0, 0, 0};
        bool valid = false;
    };

    uint32_t posBytes = vertexCount * 12u;
    uint32_t normBytes = vertexCount * 12u;
    uint32_t uvBytes = vertexCount * 8u;
    uint32_t colorBytes = includeVertexColors ? (vertexCount * 16u) : 0u;
    uint32_t idxBytes = indexCount * 4u;

    uint32_t posOffset = 0;
    uint32_t normOffset = posOffset + posBytes;
    uint32_t uvOffset = normOffset + normBytes;
    uint32_t colorOffset = uvOffset + uvBytes;
    uint32_t idxOffset = colorOffset + colorBytes;
    uint32_t cursor = idxOffset + idxBytes;

    std::vector<GlbAssetLayout> layouts(extraAssets.size());
    std::vector<size_t> validAssetIndices;
    for (size_t a = 0; a < extraAssets.size(); ++a) {
        const auto& ea = extraAssets[a];
        uint32_t vc = static_cast<uint32_t>(ea.positions.size() / 3);
        uint32_t ic = static_cast<uint32_t>(ea.indices.size());
        if (vc == 0 || ic == 0) continue;

        auto& lay = layouts[a];
        lay.vc = vc;
        lay.ic = ic;
        lay.mn[0] = lay.mn[1] = lay.mn[2] = 1e9f;
        lay.mx[0] = lay.mx[1] = lay.mx[2] = -1e9f;
        for (uint32_t i = 0; i < vc; ++i) {
            for (int c = 0; c < 3; ++c) {
                float v = ea.positions[i * 3 + c];
                lay.mn[c] = std::min(lay.mn[c], v);
                lay.mx[c] = std::max(lay.mx[c], v);
            }
        }
        lay.posLen = vc * 12u;
        lay.normLen = vc * 12u;
        lay.uvLen = vc * 8u;
        lay.colLen = includeVertexColors ? (vc * 16u) : 0u;
        lay.idxLen = ic * 4u;

        lay.posOff = cursor; cursor += lay.posLen;
        lay.normOff = cursor; cursor += lay.normLen;
        lay.uvOff = cursor; cursor += lay.uvLen;
        lay.colOff = cursor; cursor += lay.colLen;
        lay.idxOff = cursor; cursor += lay.idxLen;
        lay.valid = true;
        validAssetIndices.push_back(a);
    }

    uint32_t binLen = cursor;

    // Map valid asset index -> glTF mesh/material index (1..validAssetIndices.size())
    std::vector<int32_t> assetToMeshIdx(extraAssets.size(), -1);
    for (size_t k = 0; k < validAssetIndices.size(); ++k) {
        assetToMeshIdx[validAssetIndices[k]] = static_cast<int32_t>(1 + k);
    }

    struct ViewSpec { uint32_t off, len, target; };
    struct AccSpec {
        uint32_t bv, compType, count;
        std::string type;
        bool hasMinMax = false;
        float mn[3] = {0, 0, 0};
        float mx[3] = {0, 0, 0};
    };
    std::vector<ViewSpec> bufferViews;
    std::vector<AccSpec> accessors;

    auto addAttr = [&](uint32_t off, uint32_t len, uint32_t target,
                       uint32_t compType, uint32_t count, const char* type,
                       bool hasMinMax = false, const float* mn = nullptr, const float* mx = nullptr) -> uint32_t {
        uint32_t bvIdx = static_cast<uint32_t>(bufferViews.size());
        bufferViews.push_back({off, len, target});
        uint32_t accIdx = static_cast<uint32_t>(accessors.size());
        AccSpec a;
        a.bv = bvIdx; a.compType = compType; a.count = count; a.type = type;
        a.hasMinMax = hasMinMax;
        if (hasMinMax && mn && mx) {
            for (int i = 0; i < 3; ++i) { a.mn[i] = mn[i]; a.mx[i] = mx[i]; }
        }
        accessors.push_back(std::move(a));
        return accIdx;
    };

    float tMin[3] = {0.0f, minY, 0.0f};
    float tMax[3] = {worldSize, maxY, worldSize};
    uint32_t tPosAcc = addAttr(posOffset, posBytes, 34962u, 5126u, vertexCount, "VEC3", true, tMin, tMax);
    uint32_t tNrmAcc = addAttr(normOffset, normBytes, 34962u, 5126u, vertexCount, "VEC3");
    uint32_t tUvAcc  = addAttr(uvOffset, uvBytes, 34962u, 5126u, vertexCount, "VEC2");
    uint32_t tColAcc = includeVertexColors ? addAttr(colorOffset, colorBytes, 34962u, 5126u, vertexCount, "VEC4") : 0u;
    uint32_t tIdxAcc = addAttr(idxOffset, idxBytes, 34963u, 5125u, indexCount, "SCALAR");

    struct MeshSpec {
        std::string name;
        int32_t materialIdx = 0;
        uint32_t posA, nrmA, uvA, colA, idxA;
    };
    std::vector<MeshSpec> meshes;
    meshes.push_back({"TerrainMesh", 0, tPosAcc, tNrmAcc, tUvAcc, tColAcc, tIdxAcc});

    for (size_t k = 0; k < validAssetIndices.size(); ++k) {
        size_t a = validAssetIndices[k];
        const auto& lay = layouts[a];
        uint32_t pA = addAttr(lay.posOff, lay.posLen, 34962u, 5126u, lay.vc, "VEC3", true, lay.mn, lay.mx);
        uint32_t nA = addAttr(lay.normOff, lay.normLen, 34962u, 5126u, lay.vc, "VEC3");
        uint32_t uA = addAttr(lay.uvOff, lay.uvLen, 34962u, 5126u, lay.vc, "VEC2");
        uint32_t cA = includeVertexColors ? addAttr(lay.colOff, lay.colLen, 34962u, 5126u, lay.vc, "VEC4") : 0u;
        uint32_t iA = addAttr(lay.idxOff, lay.idxLen, 34963u, 5125u, lay.ic, "SCALAR");
        meshes.push_back({EscapeJsonExportName(extraAssets[a].name), static_cast<int32_t>(1 + k), pA, nA, uA, cA, iA});
    }

    // Collect valid prop nodes
    std::vector<const ExportPropInstanceRef*> validProps;
    for (const auto& inst : propInstances) {
        if (inst.assetIndex >= 0 && static_cast<size_t>(inst.assetIndex) < assetToMeshIdx.size() &&
            assetToMeshIdx[static_cast<size_t>(inst.assetIndex)] >= 0) {
            validProps.push_back(&inst);
        }
    }

    std::ostringstream json;
    json << std::fixed << std::setprecision(4);
    json << "{\"asset\":{\"version\":\"2.0\",\"generator\":\"QivForge Map Editor\"},"
         << "\"scene\":0,\"scenes\":[{\"nodes\":[0";
    for (size_t i = 0; i < validProps.size(); ++i) {
        json << "," << (1 + i);
    }
    json << "]}],\"nodes\":[{\"mesh\":0,\"name\":\"QivForgeTerrain\"}";
    for (const auto* inst : validProps) {
        int32_t mIdx = assetToMeshIdx[static_cast<size_t>(inst->assetIndex)];
        float q[4];
        EulerDegToQuatXYZW(inst->rotDeg, q);
        std::string nodeName = inst->name.empty() ? ("Prop_" + std::to_string(mIdx)) : EscapeJsonExportName(inst->name);
        json << ",{\"mesh\":" << mIdx
             << ",\"name\":\"" << nodeName << "\""
             << ",\"translation\":[" << inst->pos[0] << "," << inst->pos[1] << "," << inst->pos[2] << "]"
             << ",\"rotation\":[" << q[0] << "," << q[1] << "," << q[2] << "," << q[3] << "]"
             << ",\"scale\":[" << inst->scale[0] << "," << inst->scale[1] << "," << inst->scale[2] << "]}";
    }
    json << "],\"materials\":[{\"name\":\"TerrainPbr\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,1,1,1],\"metallicFactor\":0.0,\"roughnessFactor\":0.88}}";
    for (size_t k = 0; k < validAssetIndices.size(); ++k) {
        const auto& ea = extraAssets[validAssetIndices[k]];
        json << ",{\"name\":\"" << EscapeJsonExportName(ea.name) << "_Mat\",\"pbrMetallicRoughness\":{"
             << "\"baseColorFactor\":[" << ea.baseColor[0] << "," << ea.baseColor[1] << "," << ea.baseColor[2] << "," << ea.baseColor[3] << "],"
             << "\"metallicFactor\":0.0,\"roughnessFactor\":0.75}}";
    }
    json << "],\"meshes\":[";
    for (size_t m = 0; m < meshes.size(); ++m) {
        if (m > 0) json << ",";
        const auto& ms = meshes[m];
        json << "{\"name\":\"" << ms.name << "\",\"primitives\":[{\"attributes\":{"
             << "\"POSITION\":" << ms.posA << ",\"NORMAL\":" << ms.nrmA << ",\"TEXCOORD_0\":" << ms.uvA;
        if (includeVertexColors) json << ",\"COLOR_0\":" << ms.colA;
        json << "},\"indices\":" << ms.idxA << ",\"material\":" << ms.materialIdx << "}]}";
    }
    json << "],\"buffers\":[{\"byteLength\":" << binLen << "}],\"bufferViews\":[";
    for (size_t i = 0; i < bufferViews.size(); ++i) {
        if (i > 0) json << ",";
        json << "{\"buffer\":0,\"byteOffset\":" << bufferViews[i].off
             << ",\"byteLength\":" << bufferViews[i].len
             << ",\"target\":" << bufferViews[i].target << "}";
    }
    json << "],\"accessors\":[";
    for (size_t i = 0; i < accessors.size(); ++i) {
        if (i > 0) json << ",";
        const auto& ac = accessors[i];
        json << "{\"bufferView\":" << ac.bv << ",\"componentType\":" << ac.compType
             << ",\"count\":" << ac.count << ",\"type\":\"" << ac.type << "\"";
        if (ac.hasMinMax) {
            json << ",\"min\":[" << ac.mn[0] << "," << ac.mn[1] << "," << ac.mn[2] << "]"
                 << ",\"max\":[" << ac.mx[0] << "," << ac.mx[1] << "," << ac.mx[2] << "]";
        }
        json << "}";
    }
    json << "]}";

    std::string jsonStr = json.str();
    while ((jsonStr.size() % 4) != 0) jsonStr.push_back(' ');

    uint32_t jsonLen = static_cast<uint32_t>(jsonStr.size());
    uint32_t totalLen = 12u + 8u + jsonLen + 8u + binLen;

    auto writeU32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    writeU32(0x46546C67u);
    writeU32(2u);
    writeU32(totalLen);
    writeU32(jsonLen);
    writeU32(0x4E4F534Au);
    out.write(jsonStr.data(), jsonLen);
    writeU32(binLen);
    writeU32(0x004E4942u);

    // 1. Stream Terrain BIN data row-by-row (low-RAM footprint)
    std::vector<float> rowBuf;
    rowBuf.reserve(static_cast<size_t>(gridW) * 4);

    for (int32_t gz = 0; gz <= totalSteps; gz += lodStep) {
        rowBuf.clear();
        for (int32_t gx = 0; gx <= totalSteps; gx += lodStep) {
            rowBuf.push_back(static_cast<float>(gx) * spacing);
            rowBuf.push_back(SampleGlobalHeightIndex(gx, gz));
            rowBuf.push_back(static_cast<float>(gz) * spacing);
        }
        out.write(reinterpret_cast<const char*>(rowBuf.data()), rowBuf.size() * sizeof(float));
    }

    for (int32_t gz = 0; gz <= totalSteps; gz += lodStep) {
        rowBuf.clear();
        for (int32_t gx = 0; gx <= totalSteps; gx += lodStep) {
            float hL = SampleGlobalHeightIndex(std::max(0, gx - lodStep), gz);
            float hR = SampleGlobalHeightIndex(std::min(totalSteps, gx + lodStep), gz);
            float hD = SampleGlobalHeightIndex(gx, std::max(0, gz - lodStep));
            float hU = SampleGlobalHeightIndex(gx, std::min(totalSteps, gz + lodStep));
            float dx = static_cast<float>(std::min(totalSteps, gx + lodStep) - std::max(0, gx - lodStep)) * spacing;
            float dz = static_cast<float>(std::min(totalSteps, gz + lodStep) - std::max(0, gz - lodStep)) * spacing;
            float nx = (dx > 1e-4f) ? -(hR - hL) / dx : 0.0f;
            float nz = (dz > 1e-4f) ? -(hU - hD) / dz : 0.0f;
            float ny = 1.0f;
            float len = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (len < 1e-5f) len = 1.0f;
            rowBuf.push_back(nx / len);
            rowBuf.push_back(ny / len);
            rowBuf.push_back(nz / len);
        }
        out.write(reinterpret_cast<const char*>(rowBuf.data()), rowBuf.size() * sizeof(float));
    }

    for (int32_t gz = 0; gz <= totalSteps; gz += lodStep) {
        rowBuf.clear();
        float v = static_cast<float>(gz) / static_cast<float>(totalSteps);
        for (int32_t gx = 0; gx <= totalSteps; gx += lodStep) {
            rowBuf.push_back(static_cast<float>(gx) / static_cast<float>(totalSteps));
            rowBuf.push_back(v);
        }
        out.write(reinterpret_cast<const char*>(rowBuf.data()), rowBuf.size() * sizeof(float));
    }

    if (includeVertexColors) {
        static constexpr float kColors[4][3] = {
            {0.28f, 0.56f, 0.22f},
            {0.82f, 0.72f, 0.48f},
            {0.46f, 0.44f, 0.42f},
            {0.20f, 0.21f, 0.23f}
        };
        for (int32_t gz = 0; gz <= totalSteps; gz += lodStep) {
            rowBuf.clear();
            for (int32_t gx = 0; gx <= totalSteps; gx += lodStep) {
                std::array<uint8_t, 4> w{};
                SampleGlobalSplatWeights(gx, gz, w);
                float sum = static_cast<float>(w[0] + w[1] + w[2] + w[3]);
                if (sum < 1.0f) sum = 1.0f;
                rowBuf.push_back((w[0] * kColors[0][0] + w[1] * kColors[1][0] + w[2] * kColors[2][0] + w[3] * kColors[3][0]) / sum);
                rowBuf.push_back((w[0] * kColors[0][1] + w[1] * kColors[1][1] + w[2] * kColors[2][1] + w[3] * kColors[3][1]) / sum);
                rowBuf.push_back((w[0] * kColors[0][2] + w[1] * kColors[1][2] + w[2] * kColors[2][2] + w[3] * kColors[3][2]) / sum);
                rowBuf.push_back(1.0f);
            }
            out.write(reinterpret_cast<const char*>(rowBuf.data()), rowBuf.size() * sizeof(float));
        }
    }

    std::vector<uint32_t> idxRow;
    idxRow.reserve(static_cast<size_t>(gridW - 1) * 6);
    for (int32_t row = 0; row < gridW - 1; ++row) {
        idxRow.clear();
        for (int32_t col = 0; col < gridW - 1; ++col) {
            uint32_t tl = static_cast<uint32_t>(row * gridW + col);
            uint32_t tr = tl + 1;
            uint32_t bl = static_cast<uint32_t>((row + 1) * gridW + col);
            uint32_t br = bl + 1;
            idxRow.push_back(tl); idxRow.push_back(bl); idxRow.push_back(tr);
            idxRow.push_back(tr); idxRow.push_back(bl); idxRow.push_back(br);
        }
        out.write(reinterpret_cast<const char*>(idxRow.data()), idxRow.size() * sizeof(uint32_t));
    }

    // 2. Append placed asset BIN payloads sequentially in exact layout order
    std::vector<float> tmpBuf;
    for (size_t a : validAssetIndices) {
        const auto& ea = extraAssets[a];
        const auto& lay = layouts[a];

        out.write(reinterpret_cast<const char*>(ea.positions.data()), lay.posLen);

        if (ea.normals.size() == lay.vc * 3) {
            out.write(reinterpret_cast<const char*>(ea.normals.data()), lay.normLen);
        } else {
            tmpBuf.resize(lay.vc * 3);
            for (uint32_t i = 0; i < lay.vc; ++i) {
                tmpBuf[i * 3 + 0] = 0.0f; tmpBuf[i * 3 + 1] = 1.0f; tmpBuf[i * 3 + 2] = 0.0f;
            }
            out.write(reinterpret_cast<const char*>(tmpBuf.data()), lay.normLen);
        }

        if (ea.uvs.size() == lay.vc * 2) {
            out.write(reinterpret_cast<const char*>(ea.uvs.data()), lay.uvLen);
        } else {
            tmpBuf.assign(lay.vc * 2, 0.0f);
            out.write(reinterpret_cast<const char*>(tmpBuf.data()), lay.uvLen);
        }

        if (includeVertexColors) {
            if (ea.colors.size() == lay.vc * 4) {
                out.write(reinterpret_cast<const char*>(ea.colors.data()), lay.colLen);
            } else {
                tmpBuf.resize(lay.vc * 4);
                for (uint32_t i = 0; i < lay.vc; ++i) {
                    tmpBuf[i * 4 + 0] = ea.baseColor[0];
                    tmpBuf[i * 4 + 1] = ea.baseColor[1];
                    tmpBuf[i * 4 + 2] = ea.baseColor[2];
                    tmpBuf[i * 4 + 3] = ea.baseColor[3];
                }
                out.write(reinterpret_cast<const char*>(tmpBuf.data()), lay.colLen);
            }
        }

        out.write(reinterpret_cast<const char*>(ea.indices.data()), lay.idxLen);
    }

    out.flush();
    return out.good();
}

} // namespace qivforge::terrain
