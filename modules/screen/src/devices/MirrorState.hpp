#pragma once

/// @file
/// DeviceMirror::State: a home's screen on this device. It opens the app, brings in what changes at the home, and
/// sends what the device's person changes (modules/screen/README.md, "One app on several devices").

#include "AppFiles.hpp"
#include "ChangeLog.hpp"
#include "Messages.hpp"
#include "Places.hpp"
#include "ScreenImpl.hpp"

#include "affresco/DeviceSync.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco {

namespace format {
struct MirroredWrites;
} // namespace format

/// What a mirror holds. The state has three layers: what the home has (`values`), what was sent and not answered
/// (`sent`), and what is still to send (`places`); the screen shows them one over the other, so what the person does
/// shows at once and stays unless the home refuses it.
struct DeviceMirror::State : std::enable_shared_from_this<DeviceMirror::State> {
	/// A record changed here.
	struct RecordWrite {
		std::uint64_t base = 0;  ///< The home's latest change when it was made, and no write before it is unanswered.
		std::uint64_t order = 0; ///< When it was first changed: a record goes after those it may refer to.
		std::optional<json> fields; ///< What it holds; std::nullopt if it was deleted.
		std::int64_t created = 0;   ///< When it was stored, which tells it from another with its id.
		bool made = false;          ///< Whether it was made here: the home never told of it.
	};
	/// Changes sent to the home, until it answers.
	struct Write {
		std::uint64_t number = 0;                          ///< Its number.
		std::uint64_t base = 0;                            ///< The home's latest change its places are based on.
		std::vector<devices::PlaceChange> places;          ///< The state's.
		std::map<devices::RecordKey, RecordWrite> records; ///< The records'.
	};

	/// Nothing yet.
	/// @param mirror The mirror this is of; outlives it.
	/// @param whenOpened See DeviceMirror.
	/// @param sharedFiles See DeviceMirror.
	State(DeviceMirror& mirror, Opened whenOpened, std::filesystem::path sharedFiles)
	    : owner(mirror), onOpened(std::move(whenOpened)), files(std::move(sharedFiles)) {}

	/* The connection (DeviceMirror.cpp) */

	/// Begins over a channel, where the last one left off.
	/// @param next The channel.
	void connect(std::unique_ptr<Channel> next);
	/// The channel closed, or is given up.
	void closed();
	/// Takes what the channel delivered.
	/// @param text The text.
	void receive(const std::string& text);
	/// Takes the messages waiting, in order, as long as the files they need are here.
	void proceed();
	/// Takes one message.
	/// @param message The message.
	/// @return Whether it was taken: false when files are to be fetched first, and it waits.
	bool take(const json& message);
	/// Takes a message about the app it shows.
	/// @param type The message's type.
	/// @param message The message.
	void takeOfApp(std::string_view type, const json& message);
	/// Asks the home for the next piece of a file, if one is missing: one at a time.
	/// @return Whether one is.
	bool fetch();
	/// Sends a message.
	/// @param message The message.
	void send(const json& message) const;
	/// Gives up: the home's app can't be opened here, or it let this device go.
	/// @param reason Why, for the person.
	void fail(const std::string& reason);
	/// Asks the home for the whole app again: what is here can't be brought in line.
	/// @param reason Why, for the log.
	void again(const std::string& reason);

	/* The screen (DeviceMirror.cpp) */

	/// Makes the screen the home sent, without a window yet.
	/// @param message The snapshot.
	void make(const json& message);
	/// Keeps what is this device's own in a state that replaces the one it shows, of the same version.
	/// @param state The state the home sent.
	void keepOwn(json& state) const;
	/// Takes away what a device doesn't have: channels, services, dialogs, other windows.
	/// @param made The screen.
	void confine(Screen& made);
	/// Every record is here: the host opens the screen.
	void open();
	/// Takes a revision made here to the home.
	/// @param revision The revision.
	/// @return Proposed, or Rejected with why.
	RevisionResult forward(const json& revision);
	/// Sends a request to the assistant, or stops one.
	/// @param request What Runtime::onAsk gave.
	void ask(const json& request);
	/// Takes a reply to one.
	/// @param reply The reply.
	void answer(const json& reply);
	/// Takes what became of a change of the app sent home.
	/// @param message `{"status", "error"?}`.
	void decided(const json& message);

	/* Going on here, and a part alone (MirrorViews.cpp) */

	/// Goes on with what the person was in the middle of at the home, once the app is open.
	/// @param message The "continue" message (DeviceHome::continueOn()).
	void goOn(const json& message);
	/// Shows the part the home says, or the whole app.
	/// @param message `{"part": {"address", "item", "name"} | null}`.
	void show(const json& message);
	/// Shows `part` alone, in the form shown if it has the part, else in the first that does, one update after the
	/// other; without one, the whole app, and both people are told.
	void findPart();
	/// The forms a part may be in.
	/// @param spec The part.
	/// @return Their names, the first to try last.
	[[nodiscard]] std::vector<std::string> formsOf(const format::PortalSpec& spec) const;
	/// Shows the whole app again, in the form it was in.
	void showWhole();
	/// Tells the home that the whole app is shown again, by the person here or because the part is gone.
	void tellLeft() const;

	/* What the home changed (MirrorChanges.cpp) */

	/// Takes the home's changes.
	/// @param message `{"seq", "answers"?, "commit"?, "state"?, "records"?}`.
	void apply(const json& message);
	/// Takes the home's answers to what was sent.
	/// @param answers `[{"n", "refused"?, "lost"?, "renumbered"?}]`.
	void takeAnswers(const json& answers);
	/// Takes the home's answer to one: what it took is the home's now, and the person is told of what it didn't.
	/// @param write What was sent.
	/// @param answer See takeAnswers().
	void takeAnswer(const Write& write, const json& answer);
	/// Brings the shared places in line with the three layers.
	void show();
	/// Lands the home's version here.
	/// @param commit `{"head", "patch", "own", "authors", "author", "message"}`.
	/// @return Whether it landed.
	bool land(const json& commit);
	/// Puts the home's records in the store, but for those changed here and not settled.
	/// @param collection The collection.
	/// @param put The records.
	/// @param gone The ids of those deleted.
	/// @param whole Whether they begin all the collection holds.
	void replicate(const std::string& collection, const json& put, const json& gone, bool whole);

	/* What is changed here (MirrorChanges.cpp) */

	/// Shared places were written here: the person's go home, and the app's own are put back as they were.
	/// @param writes They.
	void wrote(const format::MirroredWrites& writes);
	/// Notes the records written here.
	void collectRecords();
	/// Sends what waits, as long as there is room.
	void flush();
	/// The oldest changes that wait, for one message.
	/// @return They, taken from those waiting.
	Write nextWrite();
	/// A write as a message.
	/// @param write The write.
	/// @return `{"type", "n", "base", "state"?, "records"?}`, a record before those that may refer to it.
	[[nodiscard]] static json writeMessage(const Write& write);
	/// Puts what was sent and not answered back among what waits: the channel closed.
	void takeBack();
	/// What a write of a place made now is based on: a home's change between it and one unanswered isn't seen yet.
	/// @param place The place.
	/// @return The home's change.
	[[nodiscard]] std::uint64_t baseOf(const std::string& place) const;
	/// The same, of a record.
	/// @param key The record.
	/// @return The home's change.
	[[nodiscard]] std::uint64_t baseOf(const devices::RecordKey& key) const;
	/// Forgets what waits, telling the person if anything did.
	void dropWaiting();
	/// Whether a record was changed here and isn't settled.
	/// @param key The record.
	/// @return It.
	[[nodiscard]] bool unsettled(const devices::RecordKey& key) const;

	DeviceMirror& owner;                         ///< See the constructor.
	Opened onOpened;                             ///< See the constructor.
	devices::FetchedFiles files;                 ///< The app's files.
	std::unique_ptr<Channel> channel;            ///< To the home; null once closed.
	std::unique_ptr<Channel> last;               ///< The one before, which may be running this.
	std::shared_ptr<int> line;                   ///< This channel's: what comes from an older one is ignored.
	devices::Assembler parts{maxMessageBytes};   ///< The home's long messages.
	std::deque<json> inbox;                      ///< Messages waiting for files.
	bool expected = false;                       ///< The first one's files were listed.
	bool taking = false;                         ///< proceed() runs.
	bool fetching = false;                       ///< A piece of a file was asked for and hasn't come.
	std::uint64_t taken = 0;                     ///< Messages taken over this channel.
	std::unique_ptr<Screen> screen;              ///< The screen.
	Screen::Impl* impl = nullptr;                ///< Its modules.
	bool ready = false;                          ///< The host opened it, and it is in line over this channel.
	bool opened = false;                         ///< The host opened it.
	bool stale = false;                          ///< The whole app was asked for: changes until then are dropped.
	std::string token = devices::randomName();   ///< This mirror, for the home.
	std::string home;                            ///< The home (its name for itself).
	std::string head;                            ///< The home's version shown.
	std::string app;                             ///< See appName().
	std::uint64_t seq = 0;                       ///< The home's latest change taken.
	std::vector<std::string> shared;             ///< The state places every device shares.
	json values = json::object();                ///< What they hold at the home.
	json shown = json::object();                 ///< What they hold here, as last looked at.
	std::map<std::string, std::uint64_t> places; ///< Changed here and still to send: the home's change it was based on.
	std::map<devices::RecordKey, RecordWrite> records; ///< The same, of records.
	std::deque<Write> sent;                            ///< Sent and not answered.
	std::uint64_t written = 0;                         ///< Writes sent.
	int unanswered = 0;                                ///< Links that closed in a row on changes sent.
	std::uint64_t counted = 0;                         ///< Records changed here, for RecordWrite::order.
	std::vector<std::string> asking;                   ///< Requests to the assistant not answered yet.
	std::uint64_t edits = 0;                           ///< Changes of the app sent.
	/// The part of the app shown alone (show()).
	struct Part {
		format::PortalSpec spec{}; ///< The part.
		std::string name{};        ///< What the home's person calls it.
	};
	std::optional<Part> part;                        ///< It, also until the app opens; std::nullopt for the whole app.
	std::optional<std::vector<std::string>> seeking; ///< The forms still to look for it in (findPart()).
	std::optional<std::string> pinned; ///< The form pinned before findPart() chose one; std::nullopt if it didn't.
	json going;                        ///< What to go on with once the app opens; null for nothing.
	bool homeContinues = false;        ///< The home takes what this device offers (devices::canContinue).
	bool landing = false;              ///< A version lands: what it does to the records is the home's.
	std::uint64_t recordsAt = 0;       ///< data::Store::changes() when the records were last looked at.
};

} // namespace affresco
