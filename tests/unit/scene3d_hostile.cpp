/// @file
/// @brief scene3d against hostile input: numbers past a float's range, meshes whose indices or coordinates are out of
/// range, triangles with NaN corners, and links out of a glTF file's folder.

#include <affresco/scene3d/Bounds.hpp>
#include <affresco/scene3d/Gltf.hpp>
#include <affresco/scene3d/Mesh.hpp>
#include <affresco/scene3d/Picking.hpp>
#include <affresco/scene3d/PolyMesh.hpp>
#include <affresco/scene3d/SceneJson.hpp>

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

using namespace affresco::scene3d;
using affresco::json;

// NOLINTBEGIN(bugprone-unchecked-optional-access,bugprone-random-generator-seed): REQUIRE checks each optional
// first, and a fixed seed makes every run test the same scenes

namespace {

/// @brief The message a scene's JSON is refused with, or "". @param text The JSON. @return It.
std::string sceneError(const std::string& text) {
	try {
		static_cast<void>(sceneFromJson(json::parse(text)));
	} catch(const std::exception& error) {
		return error.what();
	}
	return {};
}

/// @brief The message a polygon mesh's JSON is refused with, or "". @param text The JSON. @return It.
std::string meshError(const std::string& text) {
	try {
		static_cast<void>(polyMeshFromJson(json::parse(text)));
	} catch(const std::exception& error) {
		return error.what();
	}
	return {};
}

/// @brief A triangle facing +z at z = 0, the corners (0,0), (1,0) and (0,1). @return It.
MeshData triangle() {
	MeshData mesh;
	mesh.positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
	mesh.indices = {0, 1, 2};
	mesh.computeBounds();
	return mesh;
}

/// @brief A ray down -z onto the triangle's inside. @return It.
Ray downOnto() { return {{0.25f, 0.25f, 5.0f}, {0, 0, -1}}; }

} // namespace

TEST_CASE("scene3d: a node translation of 1e300 and a vertex of 1e39 are refused") {
	const auto node = [](const std::string& translation) {
		return R"({"nodes": [{"id": "a", "translation": )" + translation + "}]}";
	};
	CHECK(sceneError(node("[1, 2, 3]")).empty());
	CHECK(sceneError(node("[3.4028234e38, 0, 0]")).empty()); // the largest float
	CHECK(sceneError(node("[1e300, 0, 0]")).ends_with("expected finite numbers"));
	CHECK(sceneError(node("[0, -1e39, 0]")).ends_with("expected finite numbers"));
	CHECK(sceneError(R"({"nodes": [{"id": "a", "light": {"type": "point", "intensity": 1e39}}]})")
	          .ends_with("expected a finite number"));

	const auto mesh = [](const std::string& vertex) {
		return R"({"id": "m", "vertices": [)" + vertex + R"(, [1, 0, 0], [0, 1, 0]], "faces": [[0, 1, 2]]})";
	};
	CHECK(meshError(mesh("[0, 0, 0]")).empty());
	CHECK(meshError(mesh("[1e39, 0, 0]")).ends_with("vertices: expected numbers"));
	CHECK(meshError(mesh("[0, 0, -1e300]")).ends_with("vertices: expected numbers"));
}

TEST_CASE("scene3d: a mesh with an index out of range is never uploaded or picked") {
	MeshData bad = triangle();
	bad.positions.push_back({0, 0, 0});
	bad.indices = {0, 1, 2, 0, 1, 7}; // its first triangle is fine, its second reads past the positions
	CHECK(bad.validate() == "an index is out of range");
	CHECK_FALSE(bad.raycast(downOnto())); // GpuResources uploads only a mesh that validates, so it is never drawn
	CHECK(triangle().raycast(downOnto()));

	MeshData strange = triangle();
	strange.texCoords = {{0, 0}, {1, 0}, {std::numeric_limits<float>::quiet_NaN(), 1}};
	CHECK(strange.validate() == "a texture coordinate isn't finite");

	Scene scene;
	scene.nodes.resize(2);
	scene.nodes[0].id = scene.nodes[0].mesh = "bad";
	scene.nodes[1].id = scene.nodes[1].mesh = "good";
	scene.nodes[1].transform.translation = {0, 0, -1};
	Assets assets;
	assets.setMesh("bad", bad);
	assets.setMesh("good", triangle());
	const auto hit = pickNode(scene, assets, downOnto());
	REQUIRE(hit);
	CHECK(hit->node == "good"); // the bad mesh is nearer, and never hit
}

TEST_CASE("scene3d: a ray never hits a triangle with NaN corners") {
	constexpr float nan = std::numeric_limits<float>::quiet_NaN();
	const Vec3 a{0, 0, 0}, b{1, 0, 0}, c{0, 1, 0};
	CHECK(intersect(downOnto(), a, b, c));
	CHECK_FALSE(intersect(downOnto(), {nan, 0, 0}, b, c));
	CHECK_FALSE(intersect(downOnto(), a, {1, nan, 0}, c));
	CHECK_FALSE(intersect(downOnto(), a, b, {0, 1, nan}));
	CHECK_FALSE(intersect(downOnto(), {nan, nan, nan}, {nan, nan, nan}, {nan, nan, nan}));
	CHECK_FALSE(intersect({{0.25f, 0.25f, nan}, {0, 0, -1}}, a, b, c));
	constexpr float infinity = std::numeric_limits<float>::infinity();
	CHECK_FALSE(intersect(downOnto(), {infinity, 0, 0}, b, c));
}

#ifndef _WIN32
TEST_CASE("scene3d: a glTF buffer that is a link out of its folder is refused") {
	const std::filesystem::path root = std::filesystem::temp_directory_path() / "affrescoui-gltf-links";
	std::filesystem::remove_all(root);
	std::filesystem::create_directories(root / "model");
	std::filesystem::create_directories(root / "outside");
	std::ofstream(root / "outside" / "data.bin", std::ios::binary) << std::string(16, '\0');
	std::ofstream(root / "model" / "inside.bin", std::ios::binary) << std::string(16, '\0');
	std::filesystem::create_symlink(root / "outside" / "data.bin", root / "model" / "out.bin");
	std::filesystem::create_symlink(root / "outside" / "later.bin", root / "model" / "dangling.bin");
	std::filesystem::create_symlink(root / "model" / "inside.bin", root / "model" / "in.bin");
	const auto withBuffer = [](const std::string& uri) {
		const std::string text =
		    R"({"asset":{"version":"2.0"},"buffers":[{"uri":")" + uri + R"(","byteLength":4}]})";
		return std::vector<std::uint8_t>(text.begin(), text.end());
	};
	const auto refusal = [&](const std::string& uri) {
		try {
			static_cast<void>(loadGltf(withBuffer(uri), root / "model"));
		} catch(const GltfError& error) {
			return std::string(error.what());
		}
		return std::string();
	};
	CHECK(refusal("inside.bin").empty());
	CHECK(refusal("in.bin").empty()); // a link within the folder is read
	CHECK(refusal("out.bin") == R"(glTF: refused the file "out.bin": it leads outside its directory)");
	CHECK_FALSE(refusal("dangling.bin").empty()); // nothing to read yet
	std::ofstream(root / "outside" / "later.bin", std::ios::binary) << std::string(16, '\0');
	CHECK(refusal("dangling.bin") == R"(glTF: refused the file "dangling.bin": it leads outside its directory)");
	std::filesystem::remove_all(root);
}
#endif

TEST_CASE("scene3d: a glTF whose parse needs more memory than its bound is refused") {
	// About 3 MB of empty nodes: the parser needs some 100 bytes for each byte of them
	std::string text = R"({"asset":{"version":"2.0"},"nodes":[{})";
	for(int i = 1; i < 1000000; ++i) text += ",{}";
	text += "]}";
	GltfLimits limits;
	limits.nodes = std::size_t{1} << 21;
	std::string message;
	try {
		static_cast<void>(loadGltf(std::vector<std::uint8_t>(text.begin(), text.end()), {}, limits));
	} catch(const GltfError& error) {
		message = error.what();
	}
	CHECK(message == "glTF: reading the file needs more than " + std::to_string(46 * text.size()) +
	                     " bytes of memory");

	// Every glTF file of the examples still loads under its bound
	const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_ASSETS;
	std::size_t loaded = 0;
	for(const auto& entry : std::filesystem::recursive_directory_iterator(examples)) {
		const auto extension = entry.path().extension();
		if(extension != ".gltf" && extension != ".glb") continue;
		CHECK_NOTHROW_MESSAGE(static_cast<void>(loadGltfFile(entry.path())), entry.path().string());
		++loaded;
	}
	CHECK(loaded >= 5u);
}

// NOLINTEND(bugprone-unchecked-optional-access,bugprone-random-generator-seed)
