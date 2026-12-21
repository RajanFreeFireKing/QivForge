#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace qivforge::render {

struct GltfVertex {
    float position[3] = {0.0f, 0.0f, 0.0f};
    float normal[3] = {0.0f, 1.0f, 0.0f};
    float uv[2] = {0.0f, 0.0f};
};

struct GltfMaterial {
    std::string name;
    float baseColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float metallicFactor = 0.0f;
    float roughnessFactor = 0.5f;
    int32_t baseColorTextureIndex = -1;
};

struct GltfTextureImage {
    std::string name;
    std::string mimeType;
    std::vector<uint8_t> encodedBytes; // PNG / JPEG raw bytes
};

struct GltfMesh {
    std::string name;
    std::vector<GltfVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<std::array<float, 4>> colors;    // Optional COLOR_0 per vertex
    std::vector<std::array<uint16_t, 4>> joints; // Optional JOINTS_0 per vertex
    std::vector<std::array<float, 4>> weights;   // Optional WEIGHTS_0 per vertex
    GltfMaterial material;
    int32_t nodeIndex = -1;
    int32_t skinIndex = -1;
};

struct GltfNode {
    std::string name;
    int32_t parentIndex = -1;
    std::vector<int32_t> children;
    float translation[3] = {0.0f, 0.0f, 0.0f};
    float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f}; // xyzw quaternion
    float scale[3] = {1.0f, 1.0f, 1.0f};
    bool hasMatrix = false;
    std::array<float, 16> matrix = {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1
    };
    int32_t meshIndex = -1;
    int32_t skinIndex = -1;
};

struct GltfSkin {
    std::string name;
    std::vector<int32_t> joints;
    std::vector<std::array<float, 16>> inverseBindMatrices;
};

struct GltfAnimKeyframeVec3 {
    float time = 0.0f;
    float value[3] = {0.0f, 0.0f, 0.0f};
};

struct GltfAnimKeyframeQuat {
    float time = 0.0f;
    float value[4] = {0.0f, 0.0f, 0.0f, 1.0f};
};

struct GltfAnimTrack {
    int32_t nodeIndex = -1;
    std::vector<GltfAnimKeyframeVec3> translations;
    std::vector<GltfAnimKeyframeQuat> rotations;
    std::vector<GltfAnimKeyframeVec3> scales;
};

struct GltfAnimation {
    std::string name;
    float duration = 1.0f;
    std::vector<GltfAnimTrack> tracks;
};

struct GltfModel {
    std::string name;
    std::vector<GltfMesh> meshes;
    std::vector<GltfTextureImage> textures;
    std::vector<GltfNode> nodes;
    std::vector<GltfSkin> skins;
    std::vector<GltfAnimation> animations;
    uint32_t totalVertices = 0;
    uint32_t totalTriangles = 0;
    float minBounds[3] = {-0.5f, 0.0f, -0.5f};
    float maxBounds[3] = {0.5f, 1.0f, 0.5f};
    float boundingRadius = 1.0f;
    bool valid = false;
    std::string errorMessage;

    void ComputeBounds();
    void EvaluateNodeTransforms(int32_t animIndex, float timeSeconds,
                                std::vector<std::array<float, 16>>& outWorldMatrices) const;
    void ComputeSkinMatrices(int32_t skinIndex,
                             const std::vector<std::array<float, 16>>& nodeWorldMatrices,
                             std::vector<std::array<float, 16>>& outSkinMatrices) const;
};

class GltfImporter {
public:
    static constexpr size_t MAX_TOTAL_VERTICES = 450000;
    static constexpr size_t MAX_IMAGE_BYTES = 16 * 1024 * 1024;

    static bool IsGlb(const uint8_t* data, size_t size) noexcept;
    static GltfModel LoadFromGlbMemory(const uint8_t* data, size_t size);
    static GltfModel LoadFromGltfJson(const std::string& jsonStr,
                                      const uint8_t* externalBinData = nullptr,
                                      size_t externalBinSize = 0);

    // Built-in procedural prop & animated character presets
    static GltfModel CreatePresetProp(const std::string& presetId);

    // Baker: serializes to binary .qmesh cache format (Doc 13 §3)
    static std::vector<uint8_t> BakeToQMesh(const GltfModel& model);
    static GltfModel LoadFromQMesh(const uint8_t* data, size_t size);
};

} // namespace qivforge::render
