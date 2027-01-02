/// @file
/// `affrescoui site`: an app's first view as the pages of a web site (affresco/pages/StillPage.hpp), without a display.

#include "Cli.hpp"
#include "MainLoop.hpp"

#include <affresco/pages/StillPage.hpp>
#include <affresco/render/Application.hpp>

#include <array>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::cli {

Exit writeSite(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 2> valued = {"-o", "--network"};
	const Arguments arguments(args, valued, {});
	const std::optional<std::string> out = arguments.value("-o"), network = arguments.value("--network");
	if(!out) throw UsageError("expected -o FOLDER");
	pages::ServedApp app{.folder = arguments.file(), .network = {}};
	if(network) app.network.push_back(*network);
	server::MainLoop loop;
	Application application({.morph = MorphMode::Off, .drawn = false});
	const pages::WrittenSite site = pages::writeSite(application, loop, app, *out);
	for(const std::string& page : site.pages) std::cout << page << '\n';
	std::cout << site.pages.size() << (site.pages.size() == 1 ? " page, " : " pages, ") << site.bytes << " bytes in "
	          << *out << '\n';
	return Exit::Success;
}

} // namespace affresco::cli
