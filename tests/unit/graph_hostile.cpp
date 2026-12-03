/// @file
/// @brief Hostile-input tests for GraphView: node positions and sizes that are NaN or infinite, and an owner that
/// answers an edit by replacing the model with a smaller one from inside the handler, through the keys, a drag, the
/// minimap and painting.

#include "Headless.hpp"

#include <affresco/render/GraphView.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <limits>
#include <memory>
#include <string>
#include <vector>

using affresco::Action;
using affresco::GraphEvent;
using affresco::GraphModel;
using affresco::GraphNode;
using affresco::GraphView;
using affresco::Key;
using affresco::Mods;
using affresco::MouseButton;
using affresco::px;
using affresco::Vec2;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

constexpr float notANumber = std::numeric_limits<float>::quiet_NaN(); ///< A NaN.
constexpr float infinity = std::numeric_limits<float>::infinity();    ///< Positive infinity.

/// @brief A node with one input and one output of any kind.
/// @param id Its id.
/// @param position Its top-left corner.
/// @param width Its width.
/// @param body Its body's height.
/// @return It.
GraphNode node(std::string id, Vec2 position, float width = 120.0f, float body = 0.0f) {
	return {std::move(id), "", position, width, body, {{"in", "", "any", 0}}, {{"out", "", "any", 0}}};
}

/// @brief Nodes at NaN and infinite places and of NaN and infinite sizes, between ordinary ones, linked in a chain.
/// @return The model.
GraphModel hostileModel() {
	GraphModel model;
	model.nodes.push_back(node("a", {0.0f, 0.0f}));
	model.nodes.push_back(node("nan", {notANumber, notANumber}));
	model.nodes.push_back(node("inf", {infinity, -infinity}));
	model.nodes.push_back(node("wide", {50.0f, 300.0f}, infinity, notANumber));
	model.nodes.push_back(node("narrow", {200.0f, 100.0f}, notANumber, -infinity));
	model.nodes.push_back(node("b", {300.0f, 40.0f}));
	for(std::size_t i = 0; i + 1 < model.nodes.size(); ++i)
		model.links.push_back({model.nodes[i].id, "out", model.nodes[i + 1].id, "in"});
	return model;
}

/// @brief A graph in a 600 by 400 window, with the minimap on.
struct HostileGraph {
	ManualClock clock;                        ///< The window's clock.
	std::unique_ptr<affresco::Window> window; ///< 600 by 400.
	GraphView* view = nullptr;                ///< The graph.

	/// @brief Opens the window with a model.
	/// @param model The model.
	explicit HostileGraph(GraphModel model)
	    : window(createHeadlessWindow(600, 400, clock)), view(&window->root().add<GraphView>()) {
		view->setSize(px(600), px(400));
		view->setMinimap(true);
		view->setModel(std::move(model));
		window->render();
		window->setFocus(view);
	}

	/// @brief Presses a key, then draws.
	/// @param key The key.
	/// @param mods The modifier keys held.
	void press(Key key, Mods mods = {}) const {
		window->routeKey({key, 0, Action::Press, mods});
		window->render();
	}

	/// @brief Drags with the left button, then draws.
	/// @param from Where it is pressed.
	/// @param to Where it is released.
	void drag(Vec2 from, Vec2 to) const {
		window->routeMouseButton({MouseButton::Left, Action::Press, {}, from});
		window->routeMouseMove({(from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f});
		window->routeMouseMove(to);
		window->routeMouseButton({MouseButton::Left, Action::Release, {}, to});
		window->render();
	}

	/// @brief Every key the graph reads, alone and with Shift, then a drag from each node's header.
	void exercise() const {
		for(const Key key : {Key::PageDown, Key::RightBracket, Key::LeftBracket, Key::PageDown, Key::Right, Key::Down,
		                     Key::Left, Key::Up, Key::Enter, Key::RightBracket, Key::Enter, Key::Escape, Key::Home,
		                     Key::Equal, Key::Minus, Key::PageUp}) {
			press(key);
			press(key, Mods{0x0001});
		}
		for(std::size_t i = 0; i < view->model().nodes.size(); ++i) {
			const affresco::Rect box = view->nodeBox(i);
			const Vec2 header = view->camera().toView({box.left + 10.0f, box.top + 5.0f});
			drag(header, {header.x + 30.0f, header.y + 20.0f});
		}
		drag({590.0f, 390.0f}, {5.0f, 5.0f}); // a marquee over everything
	}
};

} // namespace

TEST_CASE("render: a graph with NaN and infinite node places and sizes paints, steps, fits and drags without fault") {
	const HostileGraph graph(hostileModel());
	CHECK(graph.view->model().nodes.size() == 6);
	graph.exercise();
	graph.press(Key::Delete);
	CHECK(graph.view->model().nodes.size() == 6); // the owner changes the model, not the view
}

TEST_CASE("render: a graph's owner may answer any edit with a smaller model, from inside the handler") {
	const HostileGraph graph(hostileModel());
	std::size_t answered = 0;
	graph.view->onEdit.connect([&](const GraphEvent&) {
		GraphModel smaller = graph.view->model();
		if(smaller.nodes.empty()) return;
		smaller.nodes.pop_back();
		smaller.links.clear();
		++answered;
		graph.view->setModel(std::move(smaller));
	});
	graph.exercise();
	CHECK(answered > 0);
	CHECK(graph.view->model().nodes.size() < 6);
	graph.view->setModel({});
	graph.exercise(); // an empty graph hears the same keys and drags
	CHECK(graph.view->model().nodes.empty());
}
