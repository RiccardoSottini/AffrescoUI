/// @file
/// Fuzzes what a page can send to the app it shows (modules/ui/html): an address on the other end of a connection, or
/// the page of the browser build.
///
/// Each line is what a person did, as JSON, given to a view of a window with a field, an editor, a slider, a switch and
/// an area that scrolls. Whatever comes, the changes the view answers with turn the page it had into the page it has.

#include "Fuzz.hpp"

#include "Headless.hpp"

#include <affresco/html/View.hpp>
#include <affresco/render/Controls.hpp>
#include <affresco/render/Label.hpp>
#include <affresco/render/TextArea.hpp>
#include <affresco/render/TextEditor.hpp>
#include <affresco/render/Window.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

using namespace affresco;

/// Silences the log before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	fuzz::silenceLog();
	return 0;
}

/// libFuzzer's entry point: gives each line to the view, and compares the pages.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace affresco::literals;
	const detail::ManualClock clock;
	const std::unique_ptr<Window> window = detail::createHeadlessWindow(300, 300, clock, "Fuzz");
	Panel& holder = window->add<Panel>();
	holder.setSize(300_px, 100_px);
	holder.setScrollable(false, true);
	holder.add<Label>().setText("A label");
	window->add<TextArea>().setSize(100_px, 20_px);
	window->add<TextEditor>().setSize(100_px, 60_px);
	window->add<Slider>().setSize(100_px, 20_px);
	window->add<Toggle>().setSize(40_px, 20_px);

	html::View view(*window);
	static_cast<void>(view.changes());
	std::string_view text = fuzz::text(data, size);
	while(!text.empty()) {
		const std::size_t end = std::min(text.find('\n'), text.size());
		if(const std::optional<html::Input> input = html::decodeInput(text.substr(0, end)))
			static_cast<void>(view.input(*input));
		text.remove_prefix(std::min(end + 1, text.size()));
		html::Page page; // what the page shows now: what it did by itself is in it
		page.root = view.page().root;
		page.focus = view.page().focus;
		const std::vector<html::Patch> patches = view.changes();
		static_cast<void>(html::encode(patches));
		affresco::html::apply(page, patches);
		if(page.root != view.page().root) fuzz::broken("the changes make the page the view has");
	}
	return 0;
}
