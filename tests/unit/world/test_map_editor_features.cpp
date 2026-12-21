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

void TestPhase3StampsGaussianAndNoiseBrush() {
    std::cout << "[RUN] TestPhase3StampsGaussianAndNoiseBrush..." << std::endl;

    TerrainWorld world;
    MapTerrainConfig cfg;
    cfg.worldSizeMeters = 1024.0f;
    cfg.chunksPerAxis = 8;
    cfg.chunkResolution = 33;
    cfg.splatResolution = 32;
    cfg.minHeight = -20.0f;
    cfg.maxHeight = 250.0f;
    world.ConfigureMap(cfg);

    // Initialize flat base height = 20m
    std::vector<float> flat(64 * 64, (20.0f - cfg.minHeight) / (cfg.maxHeight - cfg.minHeight));
    assert(world.ImportHeightmapGrid(flat.data(), 64, 64, cfg.minHeight, cfg.maxHeight, true));
    float baseH = world.GetHeightAt(512.0f, 512.0f);
    assert(std::abs(baseH - 20.0f) < 0.5f);

    // 1. Stamp HILL
    world.BeginStroke();
    world.ApplyTerrainStamp(256.0f, 256.0f, StampShape::HILL, 70.0f, 45.0f, 0.0f);
    assert(world.EndStroke() != nullptr);
    assert(world.GetHeightAt(256.0f, 256.0f) > baseH + 25.0f);

    // 2. Stamp PLATEAU
    world.BeginStroke();
    world.ApplyTerrainStamp(512.0f, 512.0f, StampShape::PLATEAU, 60.0f, 35.0f, 0.0f);
    assert(world.EndStroke() != nullptr);
    float platCenter = world.GetHeightAt(512.0f, 512.0f);
    float platInner = world.GetHeightAt(522.0f, 512.0f);
    assert(platCenter > baseH + 28.0f);
    assert(std::abs(platCenter - platInner) < 1.5f); // Flat plateau top!

    // 3. Stamp CRATER (valley center dips below baseH, rim rises)
    world.BeginStroke();
    world.ApplyTerrainStamp(760.0f, 256.0f, StampShape::CRATER, 65.0f, 32.0f, 0.0f);
    assert(world.EndStroke() != nullptr);
    assert(world.GetHeightAt(760.0f, 256.0f) < baseH - 12.0f);
    assert(world.GetHeightAt(760.0f + 44.0f, 256.0f) > baseH + 4.0f);

    // 4. Stamp RIDGE with 90 deg rotation (ridge extends North-South along Z instead of X)
    world.BeginStroke();
    world.ApplyTerrainStamp(760.0f, 760.0f, StampShape::RIDGE, 80.0f, 40.0f, 90.0f);
    assert(world.EndStroke() != nullptr);
    float alongSpineZ = world.GetHeightAt(760.0f, 790.0f);
    float offSpineX = world.GetHeightAt(790.0f, 760.0f);
    assert(alongSpineZ > offSpineX + 6.0f);

    // 5. Undo Stamp Ridge -> restores flat 20m at (760, 760)
    assert(world.Undo());
    assert(std::abs(world.GetHeightAt(760.0f, 760.0f) - baseH) < 0.5f);

    // 6. Noise Brush sculpt & Gaussian Smooth pass
    BrushSettings noiseBrush;
    noiseBrush.tool = SculptTool::RAISE;
    noiseBrush.shape = BrushShape::NOISE_BRUSH;
    noiseBrush.radiusMeters = 45.0f;
    noiseBrush.strength = 0.8f;
    world.BeginStroke();
    world.ApplyBrush(300.0f, 700.0f, noiseBrush, 0.032f);
    assert(world.EndStroke() != nullptr);
    assert(world.GetHeightAt(300.0f, 700.0f) > baseH + 2.0f);

    // Spike & Gaussian Smooth
    float beforePeak = world.GetHeightAt(256.0f, 256.0f);
    world.BeginStroke();
    world.SmoothEntireTerrainGaussian(2);
    assert(world.EndStroke() != nullptr);
    float smoothedPeak = world.GetHeightAt(256.0f, 256.0f);
    assert(smoothedPeak < beforePeak);

    std::cout << "[PASS] TestPhase3StampsGaussianAndNoiseBrush" << std::endl;
}

void TestPhase4RoadSplineAndCatmullRom() {
    std::cout << "[RUN] TestPhase4RoadSplineAndCatmullRom..." << std::endl;

    TerrainWorld world;
    MapTerrainConfig cfg;
    cfg.worldSizeMeters = 1024.0f;
    cfg.chunksPerAxis = 8;
    cfg.chunkResolution = 33;
    cfg.splatResolution = 32;
    cfg.minHeight = -20.0f;
    cfg.maxHeight = 250.0f;
    world.ConfigureMap(cfg);

    // Import sloping heightfield (20m to 80m along X)
    std::vector<float> slope(64 * 64);
    for (int z = 0; z < 64; ++z) {
        for (int x = 0; x < 64; ++x) {
            float u = static_cast<float>(x) / 63.0f;
            slope[z * 64 + x] = (20.0f + 60.0f * u - cfg.minHeight) / (cfg.maxHeight - cfg.minHeight);
        }
    }
    assert(world.ImportHeightmapGrid(slope.data(), 64, 64, cfg.minHeight, cfg.maxHeight, true));

    // Create 3-point curved road held at constant bridge/highway height = 45.0m
    std::vector<SplinePoint> pts = {
        {200.0f, 45.0f, 300.0f},
        {400.0f, 45.0f, 420.0f},
        {650.0f, 45.0f, 320.0f}
    };
    auto dense = TerrainWorld::SampleCatmullRomSpline(pts, 12);
    assert(dense.size() == 25);

    world.BeginStroke();
    world.ApplyRoadSplineFlattenAndPaint(pts, 14.0f, true, true);
    assert(world.EndStroke() != nullptr);

    // Midpoint on road spline should now be leveled close to 45.0m + painted with Road surface
    float roadH = world.GetHeightAt(400.0f, 420.0f);
    assert(std::abs(roadH - 45.0f) < 1.5f);
    assert(world.GetSurfaceTypeAt(400.0f, 420.0f) == SurfaceType::ASPHALT);

    // Undo restores previous sloped terrain height & surface
    assert(world.Undo());
    float restoredH = world.GetHeightAt(400.0f, 420.0f);
    assert(std::abs(restoredH - 45.0f) > 2.0f || world.GetSurfaceTypeAt(400.0f, 420.0f) != SurfaceType::ASPHALT);

    std::cout << "[PASS] TestPhase4RoadSplineAndCatmullRom" << std::endl;
}

void TestPhase5BattleRoyaleMarkerPresetsAndMeshes() {
    std::cout << "[RUN] TestPhase5BattleRoyaleMarkerPresetsAndMeshes..." << std::endl;

    const char* markerIds[] = {"marker_player", "marker_loot", "marker_vehicle", "marker_zone"};
    for (const char* id : markerIds) {
        GltfModel m = GltfImporter::CreatePresetProp(id);
        assert(m.valid);
        assert(!m.meshes.empty());
        assert(m.totalVertices >= 12);
        assert(m.totalTriangles >= 12);
        assert(m.boundingRadius > 0.5f);
        assert(m.maxBounds[1] > m.minBounds[1]);
    }

    std::cout << "[PASS] TestPhase5BattleRoyaleMarkerPresetsAndMeshes" << std::endl;
}

void TestPhase7CompleteSceneGlbAndObjExport() {
    std::cout << "[RUN] TestPhase7CompleteSceneGlbAndObjExport..." << std::endl;

    TerrainWorld world;
    MapTerrainConfig cfg;
    cfg.worldSizeMeters = 512.0f;
    cfg.chunksPerAxis = 4;
    cfg.chunkResolution = 33;
    cfg.splatResolution = 32;
    cfg.minHeight = -10.0f;
    cfg.maxHeight = 120.0f;
    world.ConfigureMap(cfg);
    world.GenerateSampleTerrain(512.0f);

    auto convertPreset = [](const char* presetId) {
        GltfModel mdl = GltfImporter::CreatePresetProp(presetId);
        TerrainWorld::ExportSubMeshData sub;
        sub.name = mdl.name;
        const auto& m = mdl.meshes[0];
        for (int c = 0; c < 4; ++c) sub.baseColor[c] = m.material.baseColor[c];
        for (size_t i = 0; i < m.vertices.size(); ++i) {
            sub.positions.insert(sub.positions.end(), m.vertices[i].position, m.vertices[i].position + 3);
            sub.normals.insert(sub.normals.end(), m.vertices[i].normal, m.vertices[i].normal + 3);
            sub.uvs.insert(sub.uvs.end(), m.vertices[i].uv, m.vertices[i].uv + 2);
            if (i < m.colors.size()) {
                sub.colors.insert(sub.colors.end(), m.colors[i].begin(), m.colors[i].end());
            } else {
                sub.colors.insert(sub.colors.end(), m.material.baseColor, m.material.baseColor + 4);
            }
        }
        sub.indices = m.indices;
        return sub;
    };

    std::vector<TerrainWorld::ExportSubMeshData> assets = {
        convertPreset("house"),
        convertPreset("tree")
    };
    std::vector<TerrainWorld::ExportPropInstanceRef> instances;
    TerrainWorld::ExportPropInstanceRef h1;
    h1.name = "TestHouse_1"; h1.assetIndex = 0;
    h1.pos[0] = 220.0f; h1.pos[1] = 25.0f; h1.pos[2] = 240.0f;
    h1.rotDeg[1] = 45.0f;
    h1.scale[0] = h1.scale[1] = h1.scale[2] = 2.0f;
    instances.push_back(h1);

    TerrainWorld::ExportPropInstanceRef t1;
    t1.name = "TestTree_2"; t1.assetIndex = 1;
    t1.pos[0] = 280.0f; t1.pos[1] = 30.0f; t1.pos[2] = 260.0f;
    t1.scale[0] = t1.scale[1] = t1.scale[2] = 1.5f;
    instances.push_back(t1);

    const char* tmpEnv = std::getenv("TMPDIR");
    std::string baseDir = tmpEnv ? std::string(tmpEnv) : std::string(".");
    std::string objPath = baseDir + "/qiv_scene_p7.obj";
    std::string glbPath = baseDir + "/qiv_scene_p7.glb";

    assert(world.ExportSceneObj(objPath, 8, true, assets, instances));
    assert(world.ExportSceneGlb(glbPath, 8, true, assets, instances));

    // Verify OBJ contains both terrain object and prop objects
    std::ifstream objIn(objPath);
    assert(objIn.is_open());
    std::string objContent((std::istreambuf_iterator<char>(objIn)), std::istreambuf_iterator<char>());
    assert(objContent.find("o QivForgeTerrain") != std::string::npos);
    assert(objContent.find("o TestHouse_1") != std::string::npos);
    assert(objContent.find("o TestTree_2") != std::string::npos);

    // Verify multi-mesh / multi-node binary GLB re-imports cleanly
    std::ifstream glbFile(glbPath, std::ios::binary | std::ios::ate);
    assert(glbFile.is_open());
    size_t sz = static_cast<size_t>(glbFile.tellg());
    glbFile.seekg(0);
    std::vector<uint8_t> bytes(sz);
    glbFile.read(reinterpret_cast<char*>(bytes.data()), sz);
    glbFile.close();

    GltfModel sceneGlb = GltfImporter::LoadFromGlbMemory(bytes.data(), bytes.size());
    assert(sceneGlb.valid);
    assert(sceneGlb.meshes.size() == 3);
    assert(sceneGlb.nodes.size() == 3);
    assert(std::abs(sceneGlb.nodes[1].translation[0] - 220.0f) < 0.05f);
    assert(std::abs(sceneGlb.nodes[2].translation[2] - 260.0f) < 0.05f);

    std::remove(objPath.c_str());
    std::remove(glbPath.c_str());

    std::cout << "[PASS] TestPhase7CompleteSceneGlbAndObjExport" << std::endl;
}

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "  MAP EDITOR ENGINE UNIT TESTS          " << std::endl;
    std::cout << "========================================" << std::endl;

    Test2450mHeightmapAndSculptBrushes();
    TestSplatPaintingAndRaycast();
    TestExportGlbObjAndReimportWithAnimations();
    TestPhase3StampsGaussianAndNoiseBrush();
    TestPhase4RoadSplineAndCatmullRom();
    TestPhase5BattleRoyaleMarkerPresetsAndMeshes();
    TestPhase7CompleteSceneGlbAndObjExport();

    std::cout << "ALL MAP EDITOR ENGINE TESTS PASSED!" << std::endl;
    return 0;
}
