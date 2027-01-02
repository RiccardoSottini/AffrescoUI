/// @file
/// player::AppData: the apps' folders.

#include "AppData.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace player {

std::filesystem::path AppData::of(const std::string& app) const {
	const bool plain = !app.empty() && std::ranges::all_of(app, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
	});
	if(!plain) throw std::invalid_argument("not an app's name");
	return folder_ / app;
}

std::vector<std::string> AppData::kept(const std::vector<std::string>& apps) const {
	std::vector<std::string> kept;
	std::ranges::copy_if(apps, std::back_inserter(kept), [this](const std::string& app) {
		std::error_code ignored;
		const std::filesystem::path folder = of(app);
		return std::filesystem::is_directory(folder, ignored) && !std::filesystem::is_empty(folder, ignored);
	});
	return kept;
}

void AppData::moved(const std::string& app, const std::filesystem::path& place) const {
	std::error_code error, ignored;
	const std::filesystem::path now = std::filesystem::weakly_canonical(place, error);
	if(error) return;
	// The app's folder holds its data alone, so whatever record is there is this app's
	for(std::filesystem::directory_iterator entry(of(app) / "apps", error), end; !error && entry != end;
	    entry.increment(error)) {
		const std::filesystem::path record = entry->path() / "location";
		if(entry->is_directory(ignored) && std::filesystem::is_regular_file(record, ignored))
			std::ofstream(record, std::ios::binary | std::ios::trunc) << now.string() << '\n';
	}
}

void AppData::remove(const std::string& app) const { std::filesystem::remove_all(of(app)); }

} // namespace player
