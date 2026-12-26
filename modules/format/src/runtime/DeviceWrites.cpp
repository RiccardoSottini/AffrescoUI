/// @file
/// format::DeviceWrites: the places a device's write changed, and the authority of what they set off.

#include "DeviceWrites.hpp"

#include "Engine.hpp"

#include "affresco/data/Store.hpp"

#include <algorithm>
#include <utility>

namespace affresco::format {

namespace {

constexpr int maxComputedReads = 16;    ///< How many computed values reading each other reached() follows.
constexpr std::size_t maxPlaces = 1024; ///< Places noted one by one; more count as any.

/// Whether a place is a collection's records, or inside them.
/// @param place The place, under places::data.
/// @param store The records.
/// @return false for a query's results.
bool isCollection(std::string_view place, const data::Store& store) {
	std::string_view name = place.substr(std::min(places::data.size() + 1, place.size()));
	name = name.substr(0, name.find('/'));
	return store.models().contains(std::string(name));
}

} // namespace

bool followsDeviceWrite(std::span<const std::string> authors) {
	return std::ranges::find(authors, deviceWriteAuthor) != authors.end();
}

void DeviceWrites::run(const std::function<void()>& write) {
	const StepAuthority device{{std::string(deviceWriteAuthor)}, nullptr};
	const AuthorityScope scope(engine_, &device);
	write();
}

void DeviceWrites::wrote(std::string_view place) {
	if(!engine_.authority || !followsDeviceWrite(engine_.authority->authors)) return;
	if(!noted_.empty() && (noted_.front().empty() || noted_.back() == place)) return; // noted already
	if(place.empty() || noted_.size() >= maxPlaces) noted_.assign(1, std::string());
	else noted_.emplace_back(place);
}

bool DeviceWrites::reached(std::string_view place, int depth) const {
	if(std::ranges::any_of(shown_,
	                       [&](const std::string& written) { return written.empty() || overlaps(place, written); }))
		return true;
	if(contains(places::computed, place) && place.size() > places::computed.size() + 1) {
		const ReadSet* reads = engine_.computed.readsAt(place);
		return !reads || reads->always || depth >= maxComputedReads ||
		       std::ranges::any_of(reads->paths, [&](const std::string& read) { return reached(read, depth + 1); });
	}
	return contains(places::data, place) && !isCollection(place, engine_.data.store()); // a query: of what isn't said
}

std::optional<StepAuthority> DeviceWrites::authority(const ReadSet* reads) const {
	if(shown_.empty()) return std::nullopt;
	if(reads && !reads->always &&
	   std::ranges::none_of(reads->paths, [&](const std::string& read) { return reached(read, 0); }))
		return std::nullopt;
	StepAuthority authority = engine_.authority ? *engine_.authority : StepAuthority{};
	if(!followsDeviceWrite(authority.authors)) authority.authors.emplace_back(deviceWriteAuthor);
	return authority;
}

DeviceWrites::UpdateScope::UpdateScope(DeviceWrites& writes) : writes_(writes) {
	writes.shown_ = std::exchange(writes.noted_, {});
	writes.ledTo_ = !writes.shown_.empty();
}

SetOffScope::SetOffScope(Engine& engine, const ReadSet* reads) : authority_(engine.deviceWrites.authority(reads)) {
	if(authority_) scope_.emplace(engine, &*authority_, false); // a run's own work is judged where it ends
}

} // namespace affresco::format
