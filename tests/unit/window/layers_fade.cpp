/// @file
/// A layer faded by the person's hand (format::Runtime::fadeLayer()), in a hidden window: Morph waits between the
/// view without the layer and the view with it, later calls only move its progress, and letting go settles at the
/// nearer end. And the picture an agent asks for (`render_screen`, detail::OffscreenImages) shows main's head, never
/// the person's view, which is the same once the picture is drawn.

#include "LayeredVersions.hpp"
#include "pictures/OffscreenImages.hpp" // modules/screen/src

#include <affresco/affresco.hpp>
#include <affresco/format/Runtime.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace {

using affresco::json;
using affresco::LayerFade;
using affresco::LayerView;

/// A title and the agent's note under it; hiding the agent's layer takes the note out.
/// @return The document.
json notedApp() {
	return json::parse(R"json({
		"format": "affrescoui-screen",
		"version": 2,
		"window": { "title": "layers fade", "width": 320, "height": 200 },
		"root": { "type": "column", "id": "main", "children": [
			{ "type": "label", "id": "title", "text": "Title", "width": 200, "height": 30 },
			{ "type": "label", "id": "note", "text": "Agent note", "width": 200, "height": 30 } ] }
	})json");
}

/// What hiding the agent's layer makes of the document.
/// @param source main's head.
/// @param view The view.
/// @return The document.
json withoutNote(json source, const LayerView& view) {
	if(std::ranges::find(view.hidden, "agent") == view.hidden.end()) return source;
	source["root"]["children"].erase(1U);
	return source;
}

/// A view hiding the agent's layer.
/// @return It.
LayerView hidingAgent() {
	LayerView view;
	view.hidden = {"agent"};
	return view;
}

} // namespace

TEST_CASE("layers fade: Morph waits between the two views, a later call only moves it, and letting go settles") {
	affresco::Application app({nullptr, true}); // hidden windows
	affresco::test::LayeredVersions versions(notedApp());
	versions.compose = withoutNote;
	affresco::format::Runtime runtime(versions, ".");
	affresco::Window& window = app.createWindow("layers fade", 320, 200);
	window.morph().setEnabled(true);
	runtime.build(window);
	window.render();
	affresco::Morph& morph = window.morph();
	morph.resetStatistics();

	SUBCASE("let go past half way: the layer stays") {
		REQUIRE(runtime.fadeLayer("agent", 0.25f));
		CHECK(morph.running());
		CHECK(morph.statistics().enters == 1U); // the note grows back in, held at a quarter
		const std::uint64_t morphs = morph.statistics().morphs;
		REQUIRE(runtime.layerView().fade);
		const LayerFade fade = runtime.layerView().fade.value_or(LayerFade{});
		CHECK(fade.key == "agent");
		CHECK(fade.progress == doctest::Approx(0.25));
		CHECK(runtime.layerView().hidden.empty()); // the view with the layer is the one built
		CHECK(runtime.find("note") != nullptr);
		const int compositions = versions.compositions;

		REQUIRE(runtime.fadeLayer("agent", 0.75f));
		CHECK(versions.compositions == compositions); // only the progress moved
		CHECK(morph.running());
		CHECK(morph.statistics().morphs == morphs);
		CHECK(runtime.layerView().fade.value_or(LayerFade{}).progress == doctest::Approx(0.75));
		window.render();

		runtime.endFade();
		CHECK_FALSE(runtime.layerView().fade);
		CHECK(runtime.layerView().hidden.empty());
		CHECK(runtime.find("note") != nullptr);
	}
	SUBCASE("let go before half way: the layer goes at once") {
		REQUIRE(runtime.fadeLayer("agent", 0.6f));
		REQUIRE(runtime.fadeLayer("agent", 0.2f));
		window.render();
		runtime.endFade();
		CHECK_FALSE(runtime.layerView().fade);
		CHECK(runtime.layerView() == hidingAgent());
		CHECK_FALSE(morph.running());
		CHECK(runtime.find("note") == nullptr);
	}
	SUBCASE("a view chosen ends the fade; the base and unknown layers don't fade") {
		CHECK_FALSE(runtime.fadeLayer(affresco::baseLayerKey, 0.5f));
		CHECK_FALSE(runtime.fadeLayer("someone", 0.5f));
		CHECK_FALSE(runtime.layerView().fade);
		REQUIRE(runtime.fadeLayer("agent", 0.9f));
		CHECK(runtime.setLayerView(hidingAgent()) == std::nullopt);
		CHECK_FALSE(runtime.layerView().fade);
		CHECK(runtime.layerView() == hidingAgent());
	}
	CHECK(versions.log().size() == 1U); // no commit came of it
	CHECK(versions.proposals().empty());
}

TEST_CASE("layers fade: an agent's picture shows main's head, and the person's view is the same after it") {
	affresco::Application app({nullptr, true}); // hidden windows
	affresco::test::LayeredVersions versions(notedApp());
	versions.compose = withoutNote;
	affresco::format::Runtime runtime(versions, ".");
	affresco::Window& window = app.createWindow("layers picture", 320, 200);
	runtime.build(window);
	window.render();
	affresco::detail::OffscreenImages images(versions, runtime);
	affresco::Image head;
	REQUIRE_FALSE(images.render({}, head).has_value());

	REQUIRE(runtime.setLayerView(hidingAgent()) == std::nullopt);
	window.render();
	REQUIRE(runtime.find("note") == nullptr);
	affresco::Image layered;
	REQUIRE_FALSE(images.render({}, layered).has_value());
	CHECK(layered.width == head.width);
	CHECK(layered.height == head.height);
	CHECK(layered.png == head.png);

	CHECK(runtime.layerView() == hidingAgent());
	window.render();
	CHECK(runtime.find("note") == nullptr);
}
