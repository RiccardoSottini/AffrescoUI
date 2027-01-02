/// @file
/// The watch backend of a browser and a phone: there is none. A page's files (MEMFS) and an app's own folders change
/// only through the program itself; the `watch` provider isn't registered there either.

#include "files/Watcher.hpp"

#include <stdexcept>

namespace affresco::services {

std::unique_ptr<WatchBackend> startWatchBackend(const std::filesystem::path&, WatchSink, std::chrono::milliseconds) {
	throw std::runtime_error("folders can't be watched in a browser or on a phone");
}

} // namespace affresco::services
