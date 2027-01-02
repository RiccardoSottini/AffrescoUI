#pragma once

/// @file
/// What each app keeps on the device: one folder per app, deleted whole when the person asks.

#include <filesystem>
#include <string>
#include <vector>

namespace player {

/// The apps' data. An app is named by its folder in the program's files ("flow"), which the callers take from the
/// player's own list, never from a document's words.
class AppData {
public:
	/// Creates nothing yet.
	/// @param folder The folder that holds one per app.
	explicit AppData(std::filesystem::path folder) : folder_(std::move(folder)) {}

	/// An app's folder.
	/// @param app The app.
	/// @return It, whether it is there or not.
	/// @throws std::invalid_argument If the name isn't a plain folder's: a way out of the data folder, or empty.
	[[nodiscard]] std::filesystem::path of(const std::string& app) const;
	/// Which of the apps keep something.
	/// @param apps The apps.
	/// @return Those, in their order.
	[[nodiscard]] std::vector<std::string> kept(const std::vector<std::string>& apps) const;
	/// Says where an app's files are now, before it opens. A screen's data belongs to the place its app is at
	/// (Screen::fromApp()), and a phone gives a program another place with each update.
	/// @param app The app.
	/// @param place Its folder in the program's files.
	void moved(const std::string& app, const std::filesystem::path& place) const;
	/// Deletes what an app keeps.
	/// @param app The app, not open.
	/// @throws std::filesystem::filesystem_error If some of it can't be deleted.
	void remove(const std::string& app) const;

private:
	std::filesystem::path folder_; ///< See the constructor.
};

} // namespace player
