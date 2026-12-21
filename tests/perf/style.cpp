/// @file
/// The "style" workloads, on the Kanban template filled to 400 cards: what backdrops, elevation and momentum cost. A
/// full frame of the board with no style ("style/none/400", which the others compare with), with every card raised to
/// elevation 2 ("style/elevation-frame/400") and with a 360 by 480 translucent menu that blurs what is behind it over
/// the board ("style/backdrop-frame/400", with the GPU's time through a timer query where the driver has one); a scroll
/// of a column under that menu ("style/backdrop-scroll/400"); a tick of a held morph in which every card in view moves,
/// without and with momentum on every card, so springing ("style/spring-tick/400/none" and "style/spring-tick/400");
/// and one pointer move while a card is carried ("style/carry/400"). Each reports the draw calls and the backdrop
/// counters of a frame of its kind, drawn after its runs. Frames are drawn without being presented: the library's
/// cost, in the main thread's CPU time.

#include "Bench.hpp"

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <glad/glad.h> // the timer query of "style/backdrop-frame/400"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::bench {

namespace {

/// The cards of the board every workload runs on: "frame/400"'s.
constexpr int cards = 400;

/// The translucent menu's place over the board, in window units: 360 by 480, over the second and third columns.
constexpr Rect menuBounds{460.0f, 140.0f, 820.0f, 620.0f};

/// The menu's backdrop: what is behind it blurred by 24 and a little more saturated.
constexpr Backdrop menuBackdrop{.blur = 24.0f, .saturation = 1.2f};

/// The shadow every card has in "style/elevation-frame/400": what "elevation": 2 gives (format's elevationShadow()).
constexpr Shadow raised{.offset = {0.0f, 1.0f}, .blur = 3.0f, .color = {0.0f, 0.0f, 0.0f, 0.3f}};

/// A workload's name: its kind, then the cards.
/// @param kind E.g. "style/none".
/// @return E.g. "style/none/400".
std::string named(const std::string& kind) { return kind + "/" + std::to_string(cards); }

/// The 400-card board, with a translucent menu over it when asked: a part added to the window's root (the template's
/// program builds the document's root, so the part isn't written there).
/// @param context The context.
/// @param menu Whether to add the menu.
/// @return The board, drawn once.
LoadedScreen board(Context& context, bool menu) {
	const std::filesystem::path folder = context.templateFolder("kanban");
	const LoadedScreen loaded = context.load(kanbanWithCards(folder, cards), folder);
	if(menu) {
		Panel& translucent = loaded.window.root().addChild(std::make_unique<Panel>());
		translucent.setId("styleMenu");
		translucent.setPosition(px(menuBounds.left), px(menuBounds.top));
		translucent.setSize(px(menuBounds.width()), px(menuBounds.height()));
		translucent.setColor({1.0f, 1.0f, 1.0f, 0.6f});
		translucent.setBackdrop(menuBackdrop);
	}
	loaded.window.render();
	return loaded;
}

/// Calls a function for every part of a tree with an id.
/// @param panel The tree's root.
/// @param id The id, as "card".
/// @param each What to call.
void forEachWithId(Panel& panel, const std::string& id, const std::function<void(Panel&)>& each) {
	if(panel.id() == id) each(panel);
	for(const auto& child : panel.children()) forEachWithId(*child, id, each);
}

/// A full frame of a window: its layout and drawing, not presented.
/// @param window The window.
void fullFrame(Window& window) {
	window.invalidate();
	detail::renderWithoutPresenting(window);
}

/// What a frame of a workload's kind drew, added to its result after its runs: one such frame is drawn and presented,
/// as only a presented frame counts in frameStatistics(), then its draw calls ("drawCalls") and backdrop counters
/// ("backdropPasses", "backdropPixels", "backdropFallbacks") are read.
/// @param result The result.
/// @param window The window.
/// @param frame Draws a frame of the workload's kind, presented.
void addFrameCounters(json& result, const Window& window, const std::function<void()>& frame) {
	frame();
	const FrameStatistics& statistics = window.frameStatistics();
	result["drawCalls"] = detail::lastDrawCalls(window);
	result["backdropPasses"] = statistics.backdropPasses;
	result["backdropPixels"] = statistics.backdropPixels;
	result["backdropFallbacks"] = statistics.backdropFallbacks;
}

/// The GPU's time of a full frame of a window, through a timer query: the median of nine, in microseconds (the
/// workloads' unit).
/// @param window The window, its context current after a frame.
/// @return The time, or none where the driver has no timer query (OpenGL ES, or OpenGL before 3.3).
std::optional<double> gpuMicroseconds(Window& window) {
#ifdef GL_TIME_ELAPSED
	fullFrame(window); // its context current
	if(GLAD_GL_VERSION_3_3 == 0) return std::nullopt;
	GLuint query = 0;
	glGenQueries(1, &query);
	std::vector<double> times;
	for(int run = 0; run < 9; ++run) {
		glFinish(); // the frame before is done: the query times this one alone
		glBeginQuery(GL_TIME_ELAPSED, query);
		fullFrame(window);
		glEndQuery(GL_TIME_ELAPSED);
		GLuint64 nanoseconds = 0;
		glGetQueryObjectui64v(query, GL_QUERY_RESULT, &nanoseconds); // waits for the GPU
		times.push_back(static_cast<double>(nanoseconds) / 1e3);
	}
	glDeleteQueries(1, &query);
	std::ranges::sort(times);
	return times[times.size() / 2u];
#else
	static_cast<void>(window);
	return std::nullopt; // OpenGL ES's loader: the timer query is an extension it doesn't load
#endif
}

/// The full-frame workloads: "style/none/400" first, then "style/elevation-frame/400", which reports how much longer
/// it takes than none and how many draw calls more, as percentages of none's ("overNone", "drawCallsOverNone"), then
/// "style/backdrop-frame/400", which reports how much longer it takes, in its unit ("overNoneTime"), and the window's
/// scale ("scale"). Where there is a timer query, none and backdrop report the GPU's time in their unit ("gpuTime")
/// and backdrop how much longer it is than none's ("gpuOverNone"); else both are left out.
/// @param context The context.
/// @return The workloads.
std::vector<Workload> styleFrameWorkloads(Context& context) {
	struct None {
		double value = 0.0;         ///< none's time.
		std::size_t drawCalls = 0U; ///< none's draw calls.
		std::optional<double> gpu;  ///< none's GPU time, where there is a timer query.
	};
	const auto none = std::make_shared<None>();
	std::vector<Workload> workloads;

	const LoadedScreen flat = board(context, false);
	Workload plain{.name = named("style/none"), .runs = 15, .cpuTime = true};
	plain.step = [&window = flat.window] { fullFrame(window); };
	plain.report = [none, &window = flat.window](json& result) {
		addFrameCounters(result, window, [&window] {
			window.invalidate();
			window.render();
		});
		none->value = result.value("value", 0.0);
		none->drawCalls = result["drawCalls"].get<std::size_t>();
		none->gpu = gpuMicroseconds(window);
		if(none->gpu) result["gpuTime"] = *none->gpu;
	};
	workloads.push_back(std::move(plain));

	const LoadedScreen elevated = board(context, false);
	forEachWithId(elevated.window.root(), "card", [](Panel& card) { card.setShadow(raised); });
	Workload elevationFrame{.name = named("style/elevation-frame"), .runs = 15, .cpuTime = true};
	elevationFrame.step = [&window = elevated.window] { fullFrame(window); };
	elevationFrame.report = [none, &window = elevated.window](json& result) {
		addFrameCounters(result, window, [&window] {
			window.invalidate();
			window.render();
		});
		if(none->value > 0.0) result["overNone"] = (result.value("value", 0.0) / none->value - 1.0) * 100.0;
		if(none->drawCalls > 0U)
			result["drawCallsOverNone"] =
			    (static_cast<double>(result["drawCalls"].get<std::size_t>()) / static_cast<double>(none->drawCalls) -
				 1.0) *
			    100.0;
	};
	workloads.push_back(std::move(elevationFrame));

	const LoadedScreen blurred = board(context, true);
	Workload backdropFrame{.name = named("style/backdrop-frame"), .runs = 15, .cpuTime = true};
	backdropFrame.step = [&window = blurred.window] { fullFrame(window); };
	backdropFrame.report = [none, &window = blurred.window](json& result) {
		addFrameCounters(result, window, [&window] {
			window.invalidate();
			window.render();
		});
		if(none->value > 0.0) result["overNoneTime"] = result.value("value", 0.0) - none->value;
		result["scale"] = window.contentScale();
		const std::optional<double> gpu = gpuMicroseconds(window);
		if(gpu) result["gpuTime"] = *gpu;
		if(gpu && none->gpu) result["gpuOverNone"] = *gpu - *none->gpu;
	};
	workloads.push_back(std::move(backdropFrame));
	return workloads;
}

/// Where a wheel scrolls the column of cards under the translucent menu's middle: in that column, below the menu.
/// @param window The board's window.
/// @return The point, in window units.
/// @throws std::logic_error If no column of cards reaches below the menu there.
Vec2 belowMenu(Window& window) {
	const Vec2 point{(menuBounds.left + menuBounds.right) / 2.0f, menuBounds.bottom + 20.0f};
	bool found = false;
	forEachWithId(window.root(), "cards",
	              [&found, point](Panel& column) { found = found || column.screenBounds().contains(point); });
	if(!found) throw std::logic_error("the Kanban board has no column of cards under the translucent menu");
	return point;
}

/// "style/backdrop-scroll/400": the column of cards under the translucent menu scrolled a notch, one way then back,
/// and the frame drawn. Only the scrolled column and the menu's reach are drawn again; the result tells the pixels of
/// the menu's box and what its blur reads around it ("menuPixels": the box grown by 1.5 times the blur on each side,
/// at the window's scale) beside the pixels the backdrop copied ("backdropPixels"), and those as a percentage of
/// these ("backdropOverMenu").
/// @param context The context.
/// @return The workload.
Workload backdropScrollWorkload(Context& context) {
	const LoadedScreen blurred = board(context, true);
	const Vec2 point = belowMenu(blurred.window);
	const auto down = std::make_shared<bool>(false);
	const auto scroll = [&window = blurred.window, point, down] {
		*down = !*down;
		window.routeScroll({{0.0f, *down ? -1.0f : 1.0f}, point}); // a notch down, then back
	};
	Workload workload{.name = named("style/backdrop-scroll"), .runs = 15, .cpuTime = true};
	workload.step = [scroll, &window = blurred.window] {
		scroll();
		detail::renderWithoutPresenting(window);
	};
	workload.report = [scroll, &window = blurred.window](json& result) {
		addFrameCounters(result, window, [scroll, &window] {
			scroll();
			window.render();
		});
		const double scale = window.contentScale();
		const float spread = menuBackdrop.blur * 1.5f; // what the blur reads around the box: three of its deviations
		const double menuPixels = static_cast<double>((menuBounds.width() + 2.0f * spread) *
		                                              (menuBounds.height() + 2.0f * spread)) *
		                          scale * scale;
		result["menuPixels"] = menuPixels;
		result["backdropOverMenu"] = result["backdropPixels"].get<double>() / menuPixels * 100.0;
	};
	return workload;
}

/// Starts a morph in which every card in view moves, and holds it: the side panel opened beside the board, as
/// "morph/tick/400" does.
/// @param loaded The board, Morph on.
void holdMovingCards(const LoadedScreen& loaded) {
	const json revision = {{"author", "bench"}, {"message", "Open the side panel"}, {"set", {{"/state/peek", true}}}};
	std::string error;
	if(!loaded.screen.applyRevision(revision.dump(), &error)) throw std::runtime_error(error);
	layOut(loaded.window);
	loaded.window.morph().hold();
}

/// "style/spring-tick/400/none" and "style/spring-tick/400": a held morph in which every card in view moves, a step
/// on (its presentations computed, not drawn), as "morph/tick/400"; the first with no momentum, the second with
/// gentle momentum on every card, so each moves on a spring. The second reports how much longer it takes than the
/// first, which runs first, as a percentage of it ("overNone").
/// @param context The context.
/// @param springing Whether every card has momentum.
/// @param none Where the first puts its value, for the second to compare with.
/// @return The workload.
Workload springTickWorkload(Context& context, bool springing, const std::shared_ptr<double>& none) {
	const LoadedScreen loaded = board(context, false);
	loaded.window.morph().setEnabled(true);
	if(springing)
		forEachWithId(loaded.window.root(), "card",
		              [](Panel& card) { card.setMomentum(Momentum{.spring = DragSpring::Gentle}); });
	holdMovingCards(loaded);
	const auto progress = std::make_shared<double>(0.0);
	Workload workload{.name = named("style/spring-tick") + (springing ? "" : "/none"), .runs = 15, .cpuTime = true};
	workload.step = [progress, &window = loaded.window] {
		*progress = *progress >= 0.9 ? 0.1 : *progress + 0.1; // a different frame every run, never settled
		window.morph().setProgress(*progress);
	};
	workload.report = [springing, none, &window = loaded.window](json& result) {
		result["movers"] = window.morph().statistics().movers;
		addFrameCounters(result, window, [&window] { window.render(); });
		if(!springing) *none = result.value("value", 0.0);
		else if(*none > 0.0) result["overNone"] = (result.value("value", 0.0) / *none - 1.0) * 100.0;
	};
	return workload;
}

/// "style/carry/400": one pointer move while a card with momentum is carried, a new place every run. Its result
/// tells what the carry counted ("carries", "steps", "flicks", "frames").
/// @param context The context.
/// @return The workload.
Workload carryWorkload(Context& context) {
	const LoadedScreen loaded = board(context, false);
	Panel* card = loaded.screen.find("card");
	if(card == nullptr) throw std::logic_error("the Kanban board has no card");
	card->setMomentum(Momentum{});
	const Rect bounds = card->screenBounds();
	const Vec2 start{(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
	loaded.window.carry().start(*card, start);
	const auto moves = std::make_shared<int>(0);
	Workload workload{.name = named("style/carry"), .runs = 15, .operations = 100, .cpuTime = true};
	workload.step = [moves, start, &carry = loaded.window.carry()] {
		for(int move = 0; move < 100; ++move, ++*moves) // a small circle of places, never the same twice in a row
			carry.move(
			    {start.x + static_cast<float>(*moves % 37) * 3.0f, start.y + static_cast<float>(*moves % 23) * 2.0f});
	};
	workload.report = [&window = loaded.window](json& result) {
		const CarryStatistics& statistics = window.carry().statistics();
		result["carries"] = statistics.carries;
		result["steps"] = statistics.steps;
		result["flicks"] = statistics.flicks;
		result["frames"] = statistics.frames;
		addFrameCounters(result, window, [&window] { window.render(); });
	};
	return workload;
}

} // namespace

std::vector<Workload> styleWorkloads(Context& context) {
	std::vector<Workload> workloads = styleFrameWorkloads(context);
	workloads.push_back(backdropScrollWorkload(context));
	const auto none = std::make_shared<double>(0.0);
	workloads.push_back(springTickWorkload(context, false, none));
	workloads.push_back(springTickWorkload(context, true, none));
	workloads.push_back(carryWorkload(context));
	return workloads;
}

} // namespace affresco::bench
