/// @file
/// @brief The media groups' CPU workloads: a scene's world matrices ("scene3d"), and voices mixed and a sound
/// description rendered on an engine the bench pulls ("audio", when the audio module is built). No window.

#include "Bench.hpp"

#include <affresco/scene3d/Scene.hpp>

#ifdef AFFRESCOUI_BENCH_AUDIO
#include "../unit/AudioWav.hpp"

#include <affresco/audio/Engine.hpp>
#include <affresco/audio/Sound.hpp>
#endif

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::bench {
namespace {

/// @brief The nodes of each chain in a scene: well within a scene's depth limit (64).
constexpr std::size_t chainLength = 16;

/// @brief A scene shaped like a large glTF import: half its nodes in chains (each under the one before), half side
/// by side under one root, with each chain's links listed child first, as a file need not list parents first.
/// @param count Its nodes. @return It.
scene3d::Scene importedScene(std::size_t count) {
	scene3d::Scene scene;
	scene.nodes.resize(count);
	const auto idOf = [](std::size_t index) { return "model/node" + std::to_string(index); };
	const std::size_t chained = count / 2u;
	for(std::size_t index = 0; index < count; ++index) {
		scene3d::Node& node = scene.nodes[index];
		node.id = idOf(index);
		node.transform.translation = {static_cast<float>(index % 7u), 0.5f, -static_cast<float>(index % 5u)};
		node.transform.scale = {1.01f, 1.0f, 0.99f};
		node.mesh = index % 3u == 0u ? "mesh" : "";
		if(index < chained) {
			// Within a chain, each node's parent is the next one; the last of a chain is a root
			if((index + 1u) % chainLength != 0u && index + 1u < chained) node.parent = idOf(index + 1u);
		} else if(index != chained) node.parent = idOf(chained);
	}
	return scene;
}

/// @brief The world matrices of a scene of some nodes, once per step.
/// @param count The nodes. @param runs The measured runs. @return The workload.
Workload worldWorkload(std::size_t count, int runs) {
	const auto scene = std::make_shared<const scene3d::Scene>(importedScene(count));
	if(!scene->validate().empty()) throw std::runtime_error("the scene isn't valid: " + scene->validate());
	Workload workload{.name = "scene3d/world-" + std::to_string(count / 1000u) + "k", .unit = "ms", .runs = runs};
	workload.step = [scene] {
		if(scene->worldMatrices().size() != scene->nodes.size()) throw std::runtime_error("a node has no matrix");
	};
	return workload;
}

/// @brief The "scene3d" group: world matrices of 5,000 and 50,000 nodes. @return The workloads.
std::vector<Workload> sceneWorkloads(Context& /*context*/) {
	std::vector<Workload> workloads;
	workloads.push_back(worldWorkload(5000u, 9));
	workloads.push_back(worldWorkload(50000u, 5));
	return workloads;
}

#ifdef AFFRESCOUI_BENCH_AUDIO

/// @brief The frames of one mixed block, as a device asks for them.
constexpr std::size_t blockFrames = 512;
/// @brief The voices mixed at once.
constexpr std::size_t mixedVoices = 32;
/// @brief The seconds mixed in a step.
constexpr std::size_t mixedSeconds = 10;
/// @brief Frames per second of the mix.
constexpr std::uint32_t sampleRate = 48000;

/// @brief Blocks of 512 frames in some seconds at 48 kHz. @param seconds Them. @return The blocks.
constexpr int blocksIn(std::size_t seconds) {
	return static_cast<int>((seconds * sampleRate + blockFrames - 1u) / blockFrames);
}

/// @brief What a mix run holds: the engine and its voices, made fresh for each run.
struct Mix {
	std::unique_ptr<audio::Engine> engine{};           ///< A stereo engine the step pulls.
	std::vector<std::shared_ptr<audio::Voice>> voices{}; ///< Its voices, kept playing.
	std::vector<float> block{};                        ///< One block, interleaved.
};

/// @brief 32 voices of 10-second mono WAV tones in memory, mixed 10 s in 512-frame blocks (a value per block).
/// @return The workload.
Workload mixWorkload() {
	const auto wav = std::make_shared<const std::vector<std::uint8_t>>(
	    test::wavFile(test::toneSamples(mixedSeconds * sampleRate, sampleRate, 220.0), sampleRate, 1));
	const auto mix = std::make_shared<Mix>();
	Workload workload{.name = "audio/mix-32-voices", .unit = "us", .runs = 9, .operations = blocksIn(mixedSeconds)};
	workload.prepare = [wav, mix] {
		mix->voices.clear();
		mix->engine.reset();
		mix->engine = std::make_unique<audio::Engine>(
		    audio::EngineOptions{.output = audio::Output::Manual, .sampleRate = sampleRate, .channels = 2});
		for(std::size_t index = 0; index < mixedVoices; ++index) {
			std::string error;
			auto voice = mix->engine->play(audio::Source::memory(*wav), {.pan = 0.5f, .rate = 1.0f}, error);
			if(!voice) throw std::runtime_error("a voice didn't start: " + error);
			mix->voices.push_back(std::move(voice));
		}
		mix->block.assign(blockFrames * 2u, 0.0f);
	};
	workload.step = [mix] {
		for(int block = 0; block < blocksIn(mixedSeconds); ++block) mix->engine->render(mix->block);
	};
	return workload;
}

/// @brief A sound description of 32 sines held 60 s, rendered stereo at 48 kHz in 512-frame blocks (a value per
/// second rendered). @return The workload.
Workload chordWorkload() {
	std::string text = R"({"tempo": 60, "tracks": [{"instrument": "sine", "notes": [)";
	for(int note = 0; note < 32; ++note)
		text += (note == 0 ? "" : ", ") + std::string(R"({"at": 0, "length": 60, "velocity": 0.5, "note": )") +
		        std::to_string(48 + note) + "}";
	text += "]}]}";
	std::string error;
	auto score = audio::readSound(text, error);
	if(!score) throw std::runtime_error("the chord isn't read: " + error);
	const auto shared = std::make_shared<const audio::SoundScore>(std::move(*score));
	const auto block = std::make_shared<std::vector<float>>(blockFrames * 2u);
	const auto seconds = static_cast<std::size_t>(shared->seconds);
	Workload workload{.name = "audio/render-sound/chord-32", .unit = "ms", .runs = 5,
	                  .operations = static_cast<int>(seconds)};
	workload.step = [shared, block, seconds] {
		const audio::Format format{.sampleRate = sampleRate, .channels = 2};
		for(std::uint64_t first = 0; first < seconds * sampleRate; first += blockFrames)
			audio::renderSound(*shared, *block, first, format);
	};
	return workload;
}

/// @brief The "audio" group: voices mixed and a sound rendered. @return The workloads.
std::vector<Workload> audioWorkloads(Context& /*context*/) {
	std::vector<Workload> workloads;
	workloads.push_back(mixWorkload());
	workloads.push_back(chordWorkload());
	return workloads;
}

#endif

} // namespace

std::vector<Group> mediaGroups() {
	std::vector<Group> groups{{"scene3d", sceneWorkloads}};
#ifdef AFFRESCOUI_BENCH_AUDIO
	groups.push_back({"audio", audioWorkloads});
#endif
	return groups;
}

} // namespace affresco::bench
