/// @file
/// @brief The scene's id lookups: world matrices, subtrees, picking and draw lists found through an index reach
/// exactly what the linear lookups they replaced reached, on random scenes with cycles, missing parents, self-parents
/// and repeated ids.

#include <affresco/scene3d/Animation.hpp>
#include <affresco/scene3d/Mesh.hpp>
#include <affresco/scene3d/Picking.hpp>
#include <affresco/scene3d/Scene.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <random>
#include <set>
#include <string>
#include <string_view>

using namespace affresco::scene3d;

// NOLINTBEGIN(bugprone-unchecked-optional-access,bugprone-random-generator-seed): REQUIRE checks each optional
// first, and a fixed seed makes every run test the same scenes

namespace {

/// @brief The world matrices as they were found before the index: each parent by a linear search, the first node of
/// an id winning. @param scene The scene. @return By node id, with whether each is visible.
std::map<std::string, std::pair<Mat4, bool>, std::less<>> referenceWorld(const Scene& scene) {
	std::map<std::string, std::pair<Mat4, bool>, std::less<>> world;
	std::set<std::string_view> visiting;
	auto resolve = [&](auto& self, const Node& node) -> std::pair<Mat4, bool> {
		if(const auto done = world.find(node.id); done != world.end()) return done->second;
		std::pair<Mat4, bool> result{node.transform.matrix(), node.visible};
		const auto found = std::ranges::find(scene.nodes, node.parent, &Node::id);
		const Node* parent = node.parent.empty() || found == scene.nodes.end() ? nullptr : &*found;
		if(parent && visiting.insert(node.id).second) {
			const auto [parentMatrix, parentVisible] = self(self, *parent);
			result = {parentMatrix * result.first, parentVisible && node.visible};
			visiting.erase(node.id);
		}
		world.emplace(node.id, result);
		return result;
	};
	for(const Node& node : scene.nodes) resolve(resolve, node);
	return world;
}

/// @brief A subtree as it was found before the index: breadth first, every node scanned for each parent.
/// @param scene The scene. @param id The node. @return The ids, the node first.
std::vector<std::string> referenceSubtree(const Scene& scene, std::string_view id) {
	std::vector<std::string> result;
	if(std::ranges::find(scene.nodes, id, &Node::id) == scene.nodes.end()) return result;
	result.emplace_back(id);
	std::set<std::string, std::less<>> seen{result.front()};
	for(std::size_t next = 0; next < result.size(); ++next)
		for(const Node& child : scene.nodes)
			if(child.parent == result[next] && seen.insert(child.id).second) result.push_back(child.id);
	return result;
}

/// @brief A random scene whose ids repeat, whose parents may be missing, themselves or in a cycle, and whose nodes
/// may be hidden. @param random The generator. @param count Its nodes. @return It.
Scene randomScene(std::mt19937& random, std::size_t count) {
	std::uniform_int_distribution<std::size_t> idOf(0, count + count / 4);
	std::uniform_int_distribution<int> percent(0, 99);
	std::uniform_real_distribution<float> offset(-4.0f, 4.0f);
	Scene scene;
	for(std::size_t index = 0; index < count; ++index) {
		Node node;
		node.id = "node" + std::to_string(idOf(random) % count);
		const int roll = percent(random);
		if(roll < 15) node.parent.clear();
		else if(roll < 20) node.parent = node.id;                                  // itself
		else if(roll < 25) node.parent = "missing" + std::to_string(idOf(random)); // nobody's
		else node.parent = "node" + std::to_string(idOf(random) % count);          // anyone, cycles included
		node.transform.translation = {offset(random), offset(random), offset(random)};
		node.transform.rotation = normalize(Quat{offset(random), offset(random), offset(random), offset(random)});
		node.transform.scale = {1.0f + offset(random) / 8.0f, 1.0f, 1.0f - offset(random) / 8.0f};
		node.visible = percent(random) >= 10;
		node.mesh = percent(random) < 50 ? "box" : "";
		scene.nodes.push_back(std::move(node));
	}
	return scene;
}

} // namespace

TEST_CASE("scene3d: world matrices and subtrees equal the reference on random scenes") {
	std::mt19937 random(20261130u);
	for(int round = 0; round < 60; ++round) {
		const std::size_t count = 1u + static_cast<std::size_t>(round) * 7u;
		const Scene scene = randomScene(random, count);
		const auto expected = referenceWorld(scene);
		const auto actual = scene.worldMatrices();
		REQUIRE(actual.size() == expected.size());
		for(const auto& [id, placed] : expected) {
			const auto found = actual.find(id);
			REQUIRE(found != actual.end());
			for(std::size_t element = 0; element < 16u; ++element)
				CHECK(found->second.first.values[element] == placed.first.values[element]);
			CHECK(found->second.second == placed.second);
		}
		for(const Node& node : scene.nodes) CHECK(scene.subtree(node.id) == referenceSubtree(scene, node.id));
		CHECK(scene.subtree("missing0").empty());
	}
}

TEST_CASE("scene3d: picking a repeated id finds the first node of that id, as before") {
	Assets assets;
	assets.setMesh("box", makeCube());
	Scene scene;
	Node first;
	first.id = "twin";
	first.mesh = "box";
	first.transform.translation = {0.0f, 0.0f, -10.0f};
	Node second = first;
	second.mesh.clear();
	scene.nodes = {first, second};
	const auto hit = pickNode(scene, assets, Ray{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}});
	REQUIRE(hit.has_value());
	CHECK(hit->node == "twin");
	std::swap(scene.nodes[0], scene.nodes[1]); // now the first of the id has no mesh: nothing is picked
	CHECK_FALSE(pickNode(scene, assets, Ray{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}}).has_value());
}

TEST_CASE("scene3d: a clip of many tracks moves the same nodes as its tracks one by one") {
	std::mt19937 random(7);
	std::uniform_int_distribution<std::size_t> idOf(0, 60);
	for(int round = 0; round < 20; ++round) {
		const Scene start = randomScene(random, 50);
		AnimationClip clip; // more tracks than the clip searches along, so it finds them in an index
		for(std::size_t index = 0; index < 30; ++index) {
			Track track;
			track.node = "node" + std::to_string(idOf(random)); // some missing, some repeated
			track.path = static_cast<TrackPath>(index % 3u);
			track.times = {0.0f, 1.0f};
			track.values = track.path == TrackPath::Rotation
			                   ? std::vector<float>{0, 0, 0, 1, 0, 0.6f, 0, 0.8f}
			                   : std::vector<float>{0, 0, 0, static_cast<float>(index), 1, 2};
			clip.tracks.push_back(std::move(track));
		}
		Scene indexed = start, oneByOne = start;
		clip.apply(indexed, 0.5f);
		for(const Track& track : clip.tracks) AnimationClip{.name = "one", .tracks = {track}}.apply(oneByOne, 0.5f);
		for(std::size_t index = 0; index < start.nodes.size(); ++index) {
			const Transform& a = indexed.nodes[index].transform;
			const Transform& b = oneByOne.nodes[index].transform;
			CHECK((a.translation == b.translation && a.scale == b.scale && a.rotation == b.rotation));
		}
	}
}

// NOLINTEND(bugprone-unchecked-optional-access,bugprone-random-generator-seed)
