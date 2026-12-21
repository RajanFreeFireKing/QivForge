#include "qivforge/terrain/terrain_sculptor.h"
#include "qivforge/render/gltf_importer.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>

using namespace qivforge::terrain;
using namespace qivforge::render;

void Test2450mHeightmapAndSculptBrushes() {
    std::cout << "[RUN] Test2450mHeightmapAndSculptBrushes..." << std::endl;

    TerrainWorld world;
    MapTerrainConfig cfg;
    cfg.worldSizeMeters = 2450.0f;
    cfg.chunksPerAxis = 16;
    cfg.chunkResolution = 65;
    cfg.splatResolution = 64;
    cfg.minHeight = -20.0f;
    cfg.maxHeight = 250.0f;
    world.ConfigureMap(cfg);

    assert(world.IsMapConfigured());
    assert(world.GetLoadedChunkCount() == 256);
    assert(std::abs(world.GetWorldSizeMeters() - 2450.0f) < 0.01f);

    // Import a synthetic 128x128 heightmap (simulating 23399.png)
    std::vector<float> img(128 * 128);
    for (int z = 0; z < 128; ++z) {
        for (int x = 0; x < 128; ++x) {
            float u = static_cast<float>(x) / 127.0f;
            float v = static_cast<float>(z) / 127.0f;
            img[z * 128 + x] = 0.2f + 0.6f * std::sin(u * 3.14159f) * std::sin(v * 3.14159f);
        }
    }
    assert(world.ImportHeightmapGrid(img.data(), 128, 128, -20.0f, 250.0f, true));

    float centerH = world.GetHeightAt(1225.0f, 1225.0f);
    assert(centerH > 150.0f && centerH < 210.0f);

    // Test Raise, Lower, Smooth across chunk boundary (chunk size = 2450/16 = 153.125m)
    float seamX = world.GetChunkSizeMeters();
    float seamZ = world.GetChunkSizeMeters();
    float hBefore = world.GetHeightAt(seamX, seamZ);

    BrushSettings raiseBrush;
    raiseBrush.tool = SculptTool::RAISE;
    raiseBrush.radiusMeters = 45.0f;
    raiseBrush.strength = 0.8f;
    world.BeginStroke();
    world.ApplyBrush(seamX, seamZ, raiseBrush, 0.032f);
    world.EndStroke();

    float hRaised = world.GetHeightAt(seamX, seamZ);
    assert(hRaised > hBefore + 1.0f);

    // Smooth brush across seam
    BrushSettings smoothBrush;
    smoothBrush.tool = SculptTool::SMOOTH;
    smoothBrush.radiusMeters = 45.0f;
    smoothBrush.strength = 0.8f;
    world.BeginStroke();
    world.ApplyBrush(seamX, seamZ, smoothBrush, 0.032f);
    world.EndStroke();

    // Verify chunk border vertices stay identical on both sides of the seam
    auto c00 = world.GetChunk(0, 0);
    auto c10 = world.GetChunk(1, 0);
    assert(c00 && c10);
    float rightEdge = c00->GetHeight(c00->GetResolution() - 1, c00->GetResolution() - 1);
    float leftEdge = c10->GetHeight(0, c10->GetResolution() - 1);
    assert(std::abs(rightEdge - leftEdge) < 0.05f);

    // Flatten brush with autoSampleTarget
    BrushSettings flattenBrush;
    flattenBrush.tool = SculptTool::FLATTEN;
    flattenBrush.radiusMeters = 40.0f;
    flattenBrush.strength = 1.0f;
    flattenBrush.autoSampleTarget = true;
    world.BeginStroke();
    world.ApplyBrush(600.0f, 600.0f, flattenBrush, 0.05f);
    world.EndStroke();

    // Undo all 3 strokes
    assert(world.Undo());
    assert(world.Undo());
    assert(world.Undo());
    assert(std::abs(world.GetHeightAt(seamX, seamZ) - hBefore) < 0.25f);

    std::cout << "[PASS] Test2450mHeightmapAndSculptBrushes" << std::endl;
}

void TestSplatPaintingAndRaycast() {
    std::cout << "[RUN] TestSplatPaintingAndRaycast..." << std::endl;

    TerrainWorld world;
    world.GenerateSampleTerrain(2450.0f);

    // Paint Road (layer 3) at center
    BrushSettings paintBrush;
    paintBrush.tool = SculptTool::PAINT_LAYER;
    paintBrush.targetLayer = 3; // Road
    paintBrush.radiusMeters = 50.0f;
    paintBrush.strength = 1.0f;
    world.BeginStroke();
    world.ApplyBrush(1225.0f, 1225.0f, paintBrush, 0.05f);
    world.EndStroke();

    assert(world.GetSurfaceTypeAt(1225.0f, 1225.0f) == SurfaceType::ASPHALT);

    std::vector<uint8_t> splatRgba;
    world.SampleWorldSplatRGBA(256, 256, splatRgba);
    assert(splatRgba.size() == 256 * 256 * 4);
    size_t midIdx = (128 * 256 + 128) * 4;
    assert(splatRgba[midIdx + 3] > 180); // A channel (Road) dominant

    // Test heightfield raycast from high above center pointing down
    float hx = 0.0f, hy = 0.0f, hz = 0.0f;
    bool hit = world.RaycastHeightfield(1225.0f, 500.0f, 1225.0f, 0.0f, -1.0f, 0.0f, 1000.0f, hx, hy, hz);
    assert(hit);
    assert(std::abs(hx - 1225.0f) < 1.0f);
    assert(std::abs(hz - 1225.0f) < 1.0f);
    assert(std::abs(hy - world.GetHeightAt(1225.0f, 1225.0f)) < 1.0f);

    std::cout << "[PASS] TestSplatPaintingAndRaycast" << std::endl;
}

void TestExportGlbObjAndReimportWithAnimations() {
    std::cout << "[RUN] TestExportGlbObjAndReimportWithAnimations..." << std::endl;

    TerrainWorld world;
    world.GenerateSampleTerrain(2450.0f);

    const std::string objPath = "/tmp/qiv_test_terrain.obj";
    const std::string glbPath = "/tmp/qiv_test_terrain.glb";
    // Use TMPDIR if /tmp isn't writable on Android Termux
    const char* tmpEnv = std::getenv("TMPDIR");
    std::string baseDir = tmpEnv ? std::string(tmpEnv) : std::string(".");
    std::string realObjPath = baseDir + "/qiv_test_terrain.obj";
    std::string realGlbPath = baseDir + "/qiv_test_terrain.glb";

    assert(world.ExportTerrainObj(realObjPath, 8, true));
    assert(world.ExportTerrainGlb(realGlbPath, 8, true));

    // Read back GLB and parse via our upgraded real glTF 2.0 importer!
    std::ifstream glbFile(realGlbPath, std::ios::binary | std::ios::ate);
    assert(glbFile.is_open());
    size_t sz = static_cast<size_t>(glbFile.tellg());
    glbFile.seekg(0);
    std::vector<uint8_t> bytes(sz);
    glbFile.read(reinterpret_cast<char*>(bytes.data()), sz);
    glbFile.close();

    GltfModel reimported = GltfImporter::LoadFromGlbMemory(bytes.data(), bytes.size());
    assert(reimported.valid);
    assert(reimported.meshes.size() == 1);
    assert(reimported.totalVertices == 129 * 129);
    assert(reimported.totalTriangles == 128 * 128 * 2);
    assert(reimported.meshes[0].colors.size() == 129 * 129);

    std::remove(realObjPath.c_str());
    std::remove(realGlbPath.c_str());

    // Test preset character embedded animations
    GltfModel bot = GltfImporter::CreatePresetProp("character");
    assert(bot.valid);
    assert(bot.animations.size() == 2);
    assert(bot.animations[1].name == "Walk");
    std::vector<std::array<float, 16>> mats0, mats1;
    bot.EvaluateNodeTransforms(1, 0.0f, mats0);
    bot.EvaluateNodeTransforms(1, 0.25f, mats1);
    assert(mats0.size() == bot.nodes.size());
    // Leg rotation changes between t=0 and t=0.25
    assert(std::abs(mats0[4][5] - mats1[4][5]) > 0.05f);

    std::cout << "[PASS] TestExportGlbObjAndReimportWithAnimations" << std::endl;
}

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "  MAP EDITOR ENGINE UNIT TESTS          " << std::endl;
    std::cout << "========================================" << std::endl;

    Test2450mHeightmapAndSculptBrushes();
    TestSplatPaintingAndRaycast();
    TestExportGlbObjAndReimportWithAnimations();

    std::cout << "ALL MAP EDITOR ENGINE TESTS PASSED!" << std::endl;
    return 0;
}
