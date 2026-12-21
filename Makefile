CXX ?= g++
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra

all:
	cmake --build build_cpp/engine --parallel

check: all
	mkdir -p build_cpp/tests
	$(CXX) $(CXXFLAGS) -Iengine/terrain/include engine/terrain/src/terrain_chunk.cpp engine/terrain/src/terrain_sculptor.cpp engine/terrain/src/vegetation_scatter.cpp engine/terrain/src/navmesh_baker.cpp tests/unit/world/test_terrain_and_sculptor.cpp -o build_cpp/tests/test_terrain && ./build_cpp/tests/test_terrain
	$(CXX) $(CXXFLAGS) -Iengine/terrain/include -Iengine/render/include engine/terrain/src/terrain_chunk.cpp engine/terrain/src/terrain_sculptor.cpp engine/render/src/gltf_importer.cpp tests/unit/world/test_map_editor_features.cpp -o build_cpp/tests/test_map_editor && ./build_cpp/tests/test_map_editor
	$(CXX) $(CXXFLAGS) -Iengine/render/include -Iengine/audio/include engine/render/src/gltf_importer.cpp tests/unit/render/test_asset_pipeline.cpp -o build_cpp/tests/test_assets && ./build_cpp/tests/test_assets
	$(CXX) $(CXXFLAGS) -Iengine/core/include -Iengine/render/include -Iengine/scene/include -Iengine/physics/include build_cpp/engine/libqivengine_core.a tests/unit/render/test_render_lifecycle.cpp -o build_cpp/tests/test_render_lifecycle && ./build_cpp/tests/test_render_lifecycle
	$(CXX) $(CXXFLAGS) -Iengine/anim/include engine/anim/src/skeleton.cpp engine/anim/src/animation_clip.cpp tests/unit/anim/test_skeleton_and_clips.cpp -o build_cpp/tests/test_anim && ./build_cpp/tests/test_anim
	@echo "All C++ checks passed."

distcheck: check
	rm -rf build_cpp
	@echo "Distcheck passed."
