/// @file
/// `affrescoui render --html` and `affrescoui check --html`: a screen as the elements of a web page (modules/ui/html),
/// without a display.

#include "Cli.hpp"

#include <affresco/affresco.hpp>
#include <affresco/automation/Scenarios.hpp> // unconnectedScreen()
#include <affresco/core/Log.hpp>
#include <affresco/html/Document.hpp>
#include <affresco/html/PageReader.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::cli {

namespace {

/// An app without a window on screen, laid out as its page is.
struct Undrawn {
	Application app{ApplicationOptions{.drawn = false}}; ///< Opens windows that are laid out only.
	Screen screen;                                       ///< The app.
	Window& window;                                      ///< Its window.

	/// Opens an app: the file as it is, with no history and no saved state, its channels finding nobody.
	/// @param file The screen, the app's folder or its manifest.
	explicit Undrawn(const std::filesystem::path& file)
	    : screen(automation::unconnectedScreen(automation::screenDocument(file), folderOf(file),
		                                       std::filesystem::temp_directory_path() / "affrescoui-page-no-host")),
	      window((registerApplicationTypes(screen), screen.createWindow(app))) {}

	/// The folder an app's relative paths are found in.
	/// @param file What was named.
	/// @return It.
	static std::filesystem::path folderOf(const std::filesystem::path& file) {
		return std::filesystem::is_directory(file) ? file : file.parent_path();
	}
};

/// Reads a window's size from the command line.
/// @param text "1280x800".
/// @return The width and the height.
/// @throws UsageError If it isn't one, or a side is not from 1 to 16384.
std::pair<int, int> sizeOf(const std::string& text) {
	constexpr int longest = 16384;
	const std::string_view digits = text;
	const std::size_t x = digits.find('x');
	const auto side = [&](std::string_view number) {
		int value = 0;
		const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), value);
		const bool whole = error == std::errc() && end == number.data() + number.size();
		if(!whole || value < 1 || value > longest) throw UsageError("--size: expected WIDTHxHEIGHT, e.g. 1280x800");
		return value;
	};
	if(x == std::string_view::npos) throw UsageError("--size: expected WIDTHxHEIGHT, e.g. 1280x800");
	return {side(digits.substr(0, x)), side(digits.substr(x + 1))};
}

/// Where a panel comes from in its app.
/// @param screen The app.
/// @param panel The panel.
/// @return The nearest node's "#id", or its address, or empty.
std::string addressOf(const Screen& screen, Panel& panel) {
	const Panel* part = screen.partOf(&panel);
	if(!part) return {};
	const json record = screen.describePart(*part);
	if(!record.is_object()) return {};
	if(const auto id = record.find("id"); id != record.end() && id->is_string()) return "#" + id->get<std::string>();
	const auto source = record.find("source");
	return source != record.end() && source->is_object() ? source->value("address", std::string()) : std::string();
}

/// The language an app is written in, when it says one.
/// @param screen The app.
/// @return "strings.locale" as written, which html::document() takes only if it is a language's name; or empty.
std::string languageOf(const Screen& screen) {
	const json document = json::parse(screen.documentJson());
	const auto strings = document.find("strings");
	if(strings == document.end() || !strings->is_object()) return {};
	const auto locale = strings->find("locale");
	return locale != strings->end() && locale->is_string() ? locale->get<std::string>() : std::string();
}

/// How a page shows each part that isn't as in the window: one line each, those of a repeat counted.
using Lines = std::map<std::string, std::size_t>;

/// Gathers the lines of a panel and of what is inside it.
/// @param screen The app.
/// @param panel The panel.
/// @param lines Where they go.
void gather(const Screen& screen, Panel& panel, Lines& lines) { // NOLINT(misc-no-recursion): the panels' tree
	const html::PartReport report = html::report(panel);
	if(report.fidelity != html::Fidelity::Element) {
		const std::string_view how = report.fidelity == html::Fidelity::Simplified ? "simplified"
		                             : report.fidelity == html::Fidelity::Drawn    ? "drawn"
		                                                                           : "a box with its name";
		const std::string address = addressOf(screen, panel);
		std::string line = address.empty() ? "(no address)" : address;
		line += ": ";
		line += report.what;
		line += ", ";
		line += how;
		line += ": without ";
		line += report.lost;
		++lines[line];
	}
	for(const auto& child : panel.children()) gather(screen, *child, lines);
}

} // namespace

Exit renderPage(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 2> valued = {"-o", "--size"};
	static constexpr std::array<std::string_view, 1> flags = {"--html"};
	const Arguments arguments(args, valued, flags);
	const std::optional<std::string> out = arguments.value("-o"), size = arguments.value("--size");
	if(!out) throw UsageError("expected -o page.html");
	Undrawn shown(arguments.file());
	if(size) {
		const auto [width, height] = sizeOf(*size);
		shown.window.setSize(width, height);
	}
	html::PageReader reader(shown.window);
	static_cast<void>(reader.read()); // asks for the images this size shows
	shown.screen.waitForImages();
	const html::Page page = reader.read(true);
	const std::string written =
	    html::document(page, {.title = shown.window.title(), .language = languageOf(shown.screen)});
	writeFile(*out, written);
	std::cout << *out << ": " << written.size() << " bytes, " << page.fonts.size() << " fonts, " << page.images.size()
	          << " pictures\n";
	return Exit::Success;
}

Exit checkPage(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 1> flags = {"--html"};
	const Arguments arguments(args, {}, flags);
	const std::filesystem::path file = arguments.file();
	setLogSink([](LogLevel, std::string_view) {}); // `check` alone reports the app's own problems
	Undrawn shown(file);
	static_cast<void>(html::PageReader(shown.window).read()); // builds what is made once it is laid out
	Lines lines;
	gather(shown.screen, shown.window.root(), lines);
	setLogSink({});
	for(const auto& [line, count] : lines)
		std::cout << file.string() << ": html: " << line
		          << (count > 1 ? " (" + std::to_string(count) + " of them)" : "") << '\n';
	if(lines.empty()) std::cout << file.string() << ": every part is shown as elements of the page\n";
	return Exit::Success;
}

} // namespace affresco::cli
