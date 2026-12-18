/// @file
/// The "shapes" and "lens" workloads, on the Kanban template filled to 400 cards (as the "morph" workloads): what
/// inferring every collection's shape costs, what switching the board to the calendar lens costs (its morph's capture
/// and plan included), and what a lens adds to an ordinary update (one card's title changed, through the lens and on
/// the board as written).

#include "Bench.hpp"

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/format/Shapes.hpp>
#include <affresco/vcs/Repository.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::bench {

namespace {

/// The cards of the board every workload runs on: "morph/…/400"'s.
constexpr int cards = 400;

/// The lens the board is seen through.
constexpr const char* calendar = "lens.calendar";

/// A workload's name: its kind, then the cards.
/// @param kind E.g. "lens/switch".
/// @return E.g. "lens/switch/400".
std::string named(const std::string& kind) { return kind + "/" + std::to_string(cards); }

/// The 400-card board's document, with an action that retitles one card.
/// @param context The context.
/// @return The document.
json boardDocument(const Context& context) {
	json document = kanbanWithCards(context.templateFolder("kanban"), cards);
	document["actions"]["retitle"] =
	    json::parse(R"([{"update": "issues", "id": "{{event.id}}", "fields": {"title": "{{event.title}}"}}])");
	return document;
}

/// The address of the collection the board's cards are in, as the chooser finds it over a card: on the Kanban
/// template, the board itself, its columns being the groups.
/// @param loaded The board, drawn.
/// @return It.
/// @throws std::logic_error If no card is shown, or the screen finds no collection there.
std::string cardsAddress(const LoadedScreen& loaded) {
	const Panel* card = loaded.window.root().findById("card");
	if(!card) throw std::logic_error("lens: the Kanban template shows no card");
	const std::optional<format::Collection> collection = loaded.screen.collectionAt(*card);
	if(!collection) throw std::logic_error("lens: the Kanban template's cards are in no collection");
	return collection->address;
}

/// The board, loaded into a new hidden window with Morph on and drawn once.
/// @param context The context.
/// @param document The board's document.
/// @return The screen.
LoadedScreen board(Context& context, const json& document) {
	const LoadedScreen loaded = context.load(document, context.templateFolder("kanban"));
	loaded.window.morph().setEnabled(true);
	loaded.window.render();
	return loaded;
}

/// Sets the board's lens, and lays it out.
/// @param loaded The board.
/// @param address The cards' address.
/// @param lens The lens, or "" for none.
/// @throws std::runtime_error If the screen refuses it.
void setLens(const LoadedScreen& loaded, const std::string& address, const std::string& lens) {
	if(!loaded.screen.setLens(address, lens))
		throw std::runtime_error("lens: " + address + " can't be seen as " + lens);
	layOut(loaded.window);
}

/// A screen's runtime of its own, over the board, for what the screen keeps to itself: its shapes.
struct Shapes {
	format::Rules rules{};       ///< The format's rules.
	vcs::Repository repository;  ///< The board's document.
	format::Runtime runtime;     ///< Built on the window.
	std::size_t collections = 0; ///< How many collections the last inference found.

	/// Builds the board.
	/// @param document The board's document.
	/// @param folder Where its relative paths are resolved from.
	/// @param window An empty window.
	Shapes(const json& document, const std::filesystem::path& folder, Window& window)
	    : repository(rules, screenDocument(document, folder)), runtime(repository, folder) {
		runtime.build(window);
	}
};

/// "shapes/infer/400": every collection of the board and its shape, as the chooser asks when it opens.
/// @param context The context.
/// @return The workload.
Workload inferWorkload(Context& context) {
	const json document = boardDocument(context);
	const auto shapes =
	    std::make_shared<Shapes>(document, context.templateFolder("kanban"), context.openWindow(document));
	Workload workload{.name = named("shapes/infer"), .runs = 15, .cpuTime = true};
	workload.step = [shapes] { shapes->collections = shapes->runtime.collections().size(); };
	workload.report = [shapes](json& result) { result["collections"] = shapes->collections; };
	return workload;
}

/// "lens/switch/400": the board's cards switched to the calendar, laid out, with Morph on (its capture and plan
/// included), from a quiet screen. Between runs, unmeasured, the lens is cleared, the update it leaves for the next
/// frame run (as that frame would, before anyone switches again) and every morph ended.
/// @param context The context.
/// @return The workload.
Workload switchWorkload(Context& context) {
	const LoadedScreen loaded = board(context, boardDocument(context));
	const std::string address = cardsAddress(loaded);
	Workload workload{.name = named("lens/switch"), .runs = 15};
	workload.prepare = [loaded, address = address] { // a copy that moves without throwing
		loaded.window.morph().settle();
		if(!loaded.screen.lenses().empty()) setLens(loaded, address, "");
		runQueuedUpdates(loaded.window); // what the clear left for the next frame: a new panel count's variables
		loaded.window.morph().settle();
	};
	workload.step = [loaded, address = address] { setLens(loaded, address, calendar); };
	workload.report = [&window = loaded.window](json& result) {
		result["movers"] = window.morph().statistics().movers;
		result["participants"] = window.morph().statistics().participants;
	};
	return workload;
}

/// "lens/update/400" and "lens/update/400/off": one card's title changed (a record written, its update run and laid
/// out), with the board seen through the calendar, and as written. The first reports how much longer it takes than
/// the second, which runs first, as a percentage of it: "overNoLens".
/// @param context The context.
/// @param lensed Whether the board is seen through the calendar.
/// @param off Where the update without a lens puts its value, for the lensed one to compare with.
/// @return The workload.
Workload updateWorkload(Context& context, bool lensed, const std::shared_ptr<double>& off) {
	const json document = boardDocument(context);
	const LoadedScreen loaded = board(context, document);
	if(lensed) {
		setLens(loaded, cardsAddress(loaded), calendar);
		loaded.window.morph().settle();
	}
	const std::string id = document.at("models").at("issues").at("seed").at(0).at("id").get<std::string>();
	const auto renamed = std::make_shared<bool>(false);
	Workload workload{.name = named("lens/update") + (lensed ? "" : "/off"), .runs = 15};
	workload.step = [loaded, renamed, id = id] { // a copy that moves without throwing
		*renamed = !*renamed;
		const json event = {{"id", id}, {"title", *renamed ? "Renamed card" : "Card"}};
		loaded.screen.runAction("retitle", loaded.window.root(), event.dump());
		runQueuedUpdates(loaded.window);
		layOut(loaded.window);
	};
	workload.report = [lensed, off](json& result) {
		if(!lensed) *off = result.value("value", 0.0);
		else if(*off > 0.0) result["overNoLens"] = (result.value("value", 0.0) / *off - 1.0) * 100.0;
	};
	return workload;
}

} // namespace

std::vector<Workload> shapesWorkloads(Context& context) { return single(inferWorkload(context)); }

std::vector<Workload> lensWorkloads(Context& context) {
	std::vector<Workload> workloads;
	workloads.push_back(switchWorkload(context));
	const auto off = std::make_shared<double>(0.0);
	workloads.push_back(updateWorkload(context, false, off)); // first: the lensed one compares with it
	workloads.push_back(updateWorkload(context, true, off));
	return workloads;
}

} // namespace affresco::bench
