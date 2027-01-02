#pragma once

/// @file
/// format::Mirror: a runtime that shows, on another device, an app whose home is elsewhere. It tells the writes the
/// device's own person caused from those the app makes by itself, which the home makes too.

#include "Reads.hpp"

#include "affresco/core/Json.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::data {
class Store;
} // namespace affresco::data

namespace affresco::format {

struct Engine;
struct Running;

/// The state places every device shares that were written, by who caused it (MirrorHooks::wrote).
struct MirroredWrites {
	std::vector<std::string> person; ///< Written by the device's person, or by what follows from their input.
	std::vector<std::string> others; ///< Written by the app itself: a timer, `onLoad`, a watch the home runs too.
};

/// What a mirrored runtime asks of its host.
struct MirrorHooks {
	std::vector<std::string> shared; ///< The state places every device shares (sharedPlaces()).
	/// Shared places were written: called once the event that wrote them ends, and before an update reads the state, so
	/// a value put back here is never shown nor watched. A place around the ones written may be named, "" for all.
	std::function<void(const MirroredWrites& writes)> wrote;
	/// Something the person should know, in a sentence: an undo that took nothing back.
	std::function<void(const std::string& notice)> notice;
};

/// A runtime as the mirror of an app whose home is another device's.
///
/// `every`, `onLoad` and `watch` steps run in both runtimes. What they write to a place every device shares is the
/// home's to write, or it would be done twice: a mirrored runtime tells each write caused by its own person (their
/// input, and what follows from it: `after`, `debounce`, `animate`, a call's callbacks, a reply to what they asked, the
/// handlers of an update their input led to) from the others, and skips the record writes of the others. A step that
/// reaches the machine the app is on (a service, a folder, a file, a program, a decision on its versions) is refused as
/// "notAllowed".
/// Invariants: off (the default) it does nothing, and everything counts as the person's. Main thread only.
class Mirror {
public:
	/// The mirror of an engine, off.
	/// @param engine The runtime; outlives this object.
	explicit Mirror(Engine& engine) : engine_(engine) {}

	/// Turns the runtime into a mirror, before its window is built: its program is loaded again with the authority
	/// its definitions have in the app's home (Repository::commitFollowed()).
	/// @param hooks What to ask of the host.
	/// @throws DocumentError If the program can't be loaded.
	void set(MirrorHooks hooks);
	/// Sets the state places every device shares, when a version changed them.
	/// @param places They.
	void share(std::vector<std::string> places) { hooks_.shared = std::move(places); }
	/// Whether the runtime is a mirror.
	/// @return It.
	[[nodiscard]] bool on() const noexcept { return on_; }
	/// Whether what runs now follows from the device's person: always, when it isn't a mirror.
	/// @return It.
	[[nodiscard]] bool person() const;

	/// A place of the state was written.
	/// @param place The place, "" for any.
	void wrote(std::string_view place);
	/// An event handler begins, or a nested one.
	void enter() noexcept { ++depth_; }
	/// An event handler ends: with the outermost, the host is told what was written.
	void leave();
	/// Sets who answers this device's requests, at the home: the `peers` variable here, as this device has none.
	/// @param names Their names; anything else in the list is left out.
	void setPeers(const json& names);
	/// They, as the `peers` variable has them.
	/// @return `[{"author"}]`.
	[[nodiscard]] const json& peers() const noexcept { return peers_; }
	/// Tells the device's person something, if this is a mirror.
	/// @param notice The sentence.
	void notify(const std::string& notice) const {
		if(on_ && hooks_.notice) hooks_.notice(notice);
	}
	/// Forgets the writes noted and not told yet: the host's own (it brought the state in line with the home's).
	void forget();

	/// Writes a place of the state as what the home, or another device, wrote: what reads it is updated.
	/// @param place The place, a JSON Pointer; the objects around it are made if they aren't there.
	/// @param value Its value, or nullptr to remove it.
	/// @return Whether the state has a place there: false for one inside a value that isn't an object or a list, or
	///         an item beyond a list's end.
	bool replace(const std::string& place, const json* value);
	/// The records of main, which the home's writes come to (never a preview's copy).
	/// @return The store.
	[[nodiscard]] data::Store& records();
	/// The language the host chose (Runtime::setLocale()).
	/// @return Its tag, "" if it chose none.
	[[nodiscard]] const std::string& locale() const;
	/// Where a picture or a sound the app names is, if the app may read it: in its own folder, its assets' or one the
	/// host allows for pictures.
	/// @param name The name, as the app writes it, or a folder's.
	/// @return It, whether or not it is there; std::nullopt for one outside.
	[[nodiscard]] std::optional<std::filesystem::path> file(const std::string& name) const;
	/// The folder the app's files are named from.
	/// @return It; empty without one.
	[[nodiscard]] const std::filesystem::path& folder() const;

	/// Whether the home runs a `watch` handler too: its value reads only what every device shares.
	/// @param reads What its value read.
	/// @return It.
	[[nodiscard]] bool homeWatches(const ReadSet& reads) const;
	/// See Runtime::allowReview(). A mirror runs none of those steps anyway.
	/// @param allowed Whether they run.
	void allowReview(bool allowed) noexcept { review_ = allowed; }
	/// Refuses or skips a step a mirror doesn't run, or one that isn't for the person in front of this runtime.
	/// @param step The step.
	/// @return Whether to keep going; std::nullopt for a step that runs.
	[[nodiscard]] std::optional<bool> stop(const Running& step) const;

	/// Sets whether what runs follows from the person, as long as it lives (later work: a timer, a callback).
	class CauseScope {
	public:
		/// Sets it.
		/// @param mirror The mirror; outlives the scope.
		/// @param person Whether it does.
		CauseScope(Mirror& mirror, bool person) noexcept : mirror_(mirror), outer_(mirror.cause_) {
			mirror.cause_ = person ? Cause::Person : Cause::Others;
		}
		/// Puts back what it was.
		~CauseScope() { mirror_.cause_ = outer_; }
		CauseScope(const CauseScope&) = delete;
		CauseScope& operator=(const CauseScope&) = delete;
		CauseScope(CauseScope&&) = delete;
		CauseScope& operator=(CauseScope&&) = delete;

	private:
		Mirror& mirror_; ///< The mirror.
		int outer_;      ///< What it was (Cause).
	};

	/// An update, as long as it lives: the host is told what was written before it reads the state, and what the
	/// update leads to (`onShow`, `watch`) follows from the person if anything they did led to it.
	class UpdateScope {
	public:
		/// Begins it.
		/// @param mirror The mirror; outlives the scope.
		explicit UpdateScope(Mirror& mirror) : mirror_(mirror) { mirror.beginUpdate(); }
		/// Ends it.
		~UpdateScope() { mirror_.endUpdate(); }
		UpdateScope(const UpdateScope&) = delete;
		UpdateScope& operator=(const UpdateScope&) = delete;
		UpdateScope(UpdateScope&&) = delete;
		UpdateScope& operator=(UpdateScope&&) = delete;

	private:
		Mirror& mirror_; ///< The mirror.
	};

private:
	/// Refuses a step: its `onError` runs with "notAllowed".
	/// @param step The step.
	/// @param message Why.
	/// @return True: the steps after it run.
	static bool refuse(const Running& step, const std::string& message);
	/// Begins an update (UpdateScope).
	void beginUpdate();
	/// Ends an update (UpdateScope): what it wrote itself starts no other of the person's.
	void endUpdate() noexcept { update_ = personActed_ = false; }
	/// What the running work follows from, when a scope says so.
	struct Cause {
		static constexpr int Unsaid = 0; ///< No scope says: the input being delivered decides.
		static constexpr int Person = 1; ///< The person.
		static constexpr int Others = 2; ///< Not the person.
	};
	/// Tells the host what was written since it was last told.
	void tell();
	/// Whether one place read is among those every device shares.
	/// @param place The place, of the state or of a computed value or a record.
	/// @param depth How many computed values led here.
	/// @return It.
	[[nodiscard]] bool sharedRead(std::string_view place, int depth) const;

	Engine& engine_;             ///< The runtime.
	MirrorHooks hooks_;          ///< See MirrorHooks.
	MirroredWrites writes_;      ///< Written since the host was last told.
	json peers_ = json::array(); ///< See peers().
	bool on_ = false;            ///< See on().
	bool review_ = true;         ///< See allowReview().
	int cause_ = Cause::Unsaid;  ///< See CauseScope.
	int depth_ = 0;              ///< Handlers running.
	bool personActed_ = false;   ///< The person did something since the last update.
	bool update_ = false;        ///< An update runs that follows from the person.
	bool telling_ = false;       ///< The host is being told: what it writes isn't noted.
};

} // namespace affresco::format
