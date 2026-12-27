#pragma once

/// @file
/// DeviceHome::State: an app's home. It follows the running screen, tells each device what changed since what that
/// device has, and takes what devices send, which it trusts no more than anyone's message (modules/screen/README.md,
/// "One app on several devices").

#include "AppFiles.hpp"
#include "ChangeLog.hpp"
#include "MarkedParts.hpp"
#include "Messages.hpp"
#include "Places.hpp"
#include "ScreenImpl.hpp"

#include "affresco/DeviceSync.hpp"

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

/// What a home holds. Its devices are the last things made and the first to go.
struct DeviceHome::State : std::enable_shared_from_this<DeviceHome::State> {
	/// Where the records of a collection go on from, for a device that gets them all.
	struct Page {
		std::string collection; ///< The collection.
		std::int64_t after = 0; ///< The last one sent, in stored order.
	};

	/// What is remembered of a device that connects again: a new connection gives it nothing more.
	struct Visitor {
		devices::Allowance messages{devices::HomeLimits::messagesAtOnce,
		                            devices::HomeLimits::messagesPerSecond}; ///< Its messages.
		devices::Allowance bytes{devices::HomeLimits::bytesAtOnce,
		                         devices::HomeLimits::bytesPerSecond}; ///< Their size.
		devices::Allowance requests{devices::HomeLimits::requestsAtOnce,
		                            devices::HomeLimits::requestsPerSecond}; ///< Requests and changes of the app.
		/// The part the home has it show alone (DeviceHome::showPart()).
		struct Part {
			format::PortalSpec spec{}; ///< The part.
			std::string name{};        ///< What the person calls it.
		};
		std::optional<Part> part{}; ///< It; std::nullopt for the whole app.
		devices::Allowance places{devices::HomeLimits::placesAtOnce,
		                          devices::HomeLimits::placesPerSecond}; ///< The state places it writes.
		devices::Allowance records{devices::HomeLimits::recordsAtOnce,
		                           devices::HomeLimits::recordsPerSecond}; ///< The records it writes.
		devices::Allowance work{devices::HomeLimits::workAtOnce,
		                        devices::HomeLimits::workPerSecond}; ///< The seconds its messages keep the home busy.
		double owed = 0.0;  ///< Those of its last ones, taken from `work` before the next.
		bool begun = false; ///< It was sent the state as it was here: from then on, only what every device shares.
	};

	/// A device connected.
	struct Device {
		std::string id;                   ///< Its id (DeviceHome::add()).
		std::shared_ptr<Visitor> visitor; ///< What is remembered of it.
		std::unique_ptr<Channel> channel; ///< Its channel; closed when this goes.
		devices::Assembler parts{devices::HomeLimits::messageBytes, devices::longestFrom}; ///< Its long messages.
		std::string author;                 ///< Whose its changes are, in the log: this mirror's alone.
		bool ready = false;                 ///< It said hello, and gets what changes.
		bool gone = false;                  ///< Removed: nothing more is sent to it or read from it.
		std::string head;                   ///< The version it shows.
		std::uint64_t known = 0;            ///< The latest change it was sent.
		std::uint64_t pagedAt = 0;          ///< Collections changed whole until here were sent again, or are in pages.
		std::size_t files = 0;              ///< The files it was told of.
		json agents;                        ///< The agents it was told of; null if it wasn't.
		std::deque<Page> pages;             ///< The collections it is being sent whole.
		bool continues = false;             ///< It can go on with what the person does here (devices::canContinue).
		bool showsParts = false;            ///< It can show a part alone (devices::canShowPart).
		json offer;                         ///< What it offers to go on with here (offered()); null for nothing.
		bool opening = false;               ///< It waits for "ready", after a snapshot's pages.
		std::uint64_t sent = 0;             ///< Messages it was sent, but for pieces of files.
		std::uint64_t got = 0;              ///< Those it said it took.
		json answers = json::array();       ///< What became of its writes, for the next message.
		std::set<devices::RecordKey> again; ///< Records it wrote: sent as they are here now.
		std::set<std::string, std::less<>> againPlaces; ///< The same, of shared places it wrote in vain.
		std::deque<json> notices;                       ///< Replies and decisions waiting for room.
		std::deque<json> held;                          ///< Its messages, while the home shows another version.
		std::size_t heldBytes = 0;                      ///< About their size.
		std::size_t written = 0;                        ///< About how much it wrote since the state was last measured.
		std::set<std::string> asks;                     ///< Its requests to the assistant still open, by the home's id.
	};

	/// Starts following a screen.
	/// @param owner The home this is of; outlives it.
	/// @param modules The screen's modules; outlive it.
	State(DeviceHome& owner, Screen::Impl& modules);
	/// Lets go of the screen and closes the channels.
	~State();
	State(const State&) = delete;
	State& operator=(const State&) = delete;
	State(State&&) = delete;
	State& operator=(State&&) = delete;
	/// Connects to the screen's signals: after the constructor, as they hold this weakly.
	void follow();

	/// Notes how long something keeps the program busy.
	class Work {
	public:
		/// Starts.
		/// @param seconds Gets how long it took, added when this goes.
		explicit Work(double& seconds) : seconds_(seconds) {}
		~Work() {
			// The program's own time where the platform tells it: what other programs take isn't the device's doing
			seconds_ += static_cast<double>(std::clock() - from_) / CLOCKS_PER_SEC;
			seconds_ = std::min(seconds_, devices::HomeLimits::workAtOnce);
		}
		Work(const Work&) = delete;
		Work& operator=(const Work&) = delete;
		Work(Work&&) = delete;
		Work& operator=(Work&&) = delete;

	private:
		double& seconds_;                  ///< See the constructor.
		std::clock_t from_ = std::clock(); ///< When it started.
	};

	/* What changed here (Home.cpp) */

	/// Whether the screen shows something that isn't the app as it is: a proposal, a past version, a picture being
	/// drawn. Devices keep what they have meanwhile.
	/// @return It.
	[[nodiscard]] bool elsewhere() const;
	/// The screen was updated.
	void updated();
	/// The review, or who is connected, changed: devices are told of the agents.
	void reviewChanged();
	/// Who would answer a request here: the agents connected, and no other program.
	/// @return Their names, and nothing else of them.
	[[nodiscard]] json agentsHere() const;
	/// Notes what changed since the last time, so that every device is told.
	/// @param author Who changed it: a Device::author, or "" for this home.
	/// @param only The places to look at: what no place meets is left for later. nullptr for all.
	void absorb(const std::string& author, const std::vector<std::string>* only = nullptr);
	/// Notes what changed at some places only, in a version whose shared places are known.
	/// @param author See absorb().
	/// @param places The places, each inside a shared one.
	void absorbPlaces(const std::string& author, const std::vector<std::string>& places);
	/// Notes what changed at a place.
	/// @param author See absorb().
	/// @param place The place.
	/// @param root The shared place it is in.
	/// @param begun Whether the change has its number; set when it takes one.
	void absorbPlace(const std::string& author, const std::string& place, const std::string& root, bool& begun);
	/// Offers the files a value this home wrote names, but for those another device wrote in it.
	/// @param value A part of the state, or a record's fields.
	/// @param marked The parts of it another device wrote.
	void offerFiles(const json& value, const format::MarkedParts& marked);
	/// Notes the records written since the last time.
	/// @param author Who wrote them.
	void absorbRecords(const std::string& author);
	/// Takes the document's shared places, its rules and its files, when another version landed.
	/// @return Whether the shared places are others now: every device then starts again.
	bool followDocument();
	/// Tells every device what it lacks.
	void deliver();
	/// Tells a device what it lacks, as long as there is room.
	/// @param device The device.
	void deliver(Device& device);
	/// Sends a device the app as it is now.
	/// @param device The device.
	void sendSnapshot(Device& device);
	/// Sends some records of the collections a device gets whole.
	/// @param device The device, with pages.
	void sendPage(Device& device);
	/// Whether a device has heard everything there is to tell it.
	/// @param device The device.
	/// @return Whether it has.
	[[nodiscard]] bool upToDate(const Device& device) const;
	/// What a device lacks, as one message.
	/// @param device The device; it counts as told.
	/// @return The message; null when it lacks nothing.
	[[nodiscard]] json changesFor(Device& device);
	/// The version a device lacks.
	/// @param device The device.
	/// @return How to get to it from the one it shows; null if it can't be told.
	[[nodiscard]] json commitFor(const Device& device) const;
	/// Who wrote each definition of the app's program, as far as a device may read it.
	/// @return `{file: {name: author}}`.
	[[nodiscard]] json authorsFor() const;
	/// The shared places a device lacks.
	/// @param device The device.
	/// @return `[[place, value?]]`.
	[[nodiscard]] json stateFor(const Device& device) const;
	/// The records a device lacks.
	/// @param device The device.
	/// @return `[{"collection", "put", "gone"}]`.
	[[nodiscard]] json recordsFor(const Device& device) const;
	/// Sends a message that counts against a device's room.
	/// @param device The device.
	/// @param message The message.
	static void send(Device& device, const json& message);

	/* What a device may read and write (HomeRules.cpp) */

	/// Reads what a version says of devices. Its "permissions" are every version's: no revision changes them.
	/// @param document The document as built.
	void readRules(const json& document);
	/// A state, or a part of one, as a device may read it.
	/// @param state The state.
	/// @return It.
	[[nodiscard]] json readableState(json state) const;
	/// Whether a device may not read a collection's records.
	/// @param collection The collection.
	/// @return It.
	[[nodiscard]] bool hides(const std::string& collection) const;
	/// Whether a device may not read a place of the state, whatever is there.
	/// @param place The place.
	/// @return It.
	[[nodiscard]] bool hidesPlace(const std::string& place) const;
	/// The state a device begins with, the first time: as it is here, but for the person's key bindings.
	/// @return It.
	[[nodiscard]] json firstState() const;
	/// The state a device begins with again: what every device shares as it is, the rest as the app begins.
	/// @return It.
	[[nodiscard]] json laterState() const;
	/// A key of the state that isn't shared, from a commit that added it.
	/// @param operation One of the commit's operations.
	/// @return It, with the value it begins with; std::nullopt for any other operation.
	[[nodiscard]] std::optional<devices::PlaceChange> ownAddition(const json& operation) const;
	/// What a write of a place is judged against.
	/// @param place The place.
	/// @return devices::conflictPlace(), within the shared place it is in; "" if it is in none.
	[[nodiscard]] std::string conflictOf(const std::string& place) const;
	/// conflictOf() each of several places.
	/// @param places The places written.
	/// @return They, none inside another.
	[[nodiscard]] std::vector<std::string> conflictsOf(const std::vector<devices::PlaceChange>& places) const;
	/// Why a device may not write some places, whatever it writes.
	/// @param places The places.
	/// @return The reason, for a person, or std::nullopt.
	[[nodiscard]] std::optional<std::string> placesRefusal(const std::vector<devices::PlaceChange>& places) const;
	/// Why a device may not change the state so: the document's rules, or an item that says what runs.
	/// @param before The keys of the state it changes, as they are.
	/// @param after The same after.
	/// @return The reason, for a person, or std::nullopt.
	[[nodiscard]] std::optional<std::string> stateRefusal(const json& before, const json& after) const;
	/// Why a device may not write some records: see stateRefusal().
	/// @param records The changes, already of the right shape.
	/// @return The reason, for a person, or std::nullopt.
	[[nodiscard]] std::optional<std::string> recordsRefusal(const json& records) const;
	/// What is remembered of a device.
	/// @param id Its id.
	/// @return It, new for one not seen lately.
	std::shared_ptr<Visitor> visitor(const std::string& id);
	/// The time, for an allowance.
	/// @return Seconds of a clock that never goes back.
	[[nodiscard]] static double secondsNow();
	/// Takes the time a device's last messages took from what it may take.
	/// @param visitor The device.
	/// @param now The time (secondsNow()).
	/// @return Whether there was enough: its messages wait otherwise, or it goes.
	[[nodiscard]] static bool settle(Visitor& visitor, double now);

	/* What devices send (HomeMessages.cpp) */

	/// Takes what a channel delivered.
	/// @param device The device.
	/// @param text The text: anything.
	void receive(Device& device, const std::string& text);
	/// Takes a message.
	/// @param device The device.
	/// @param message The message, an object.
	/// @throws DocumentError If it isn't one of this protocol's: the device is let go.
	void take(Device& device, const json& message);
	/// Takes a message about the app, held back while the screen shows something else.
	/// @param device The device.
	/// @param type Its type.
	/// @param message The message.
	void takeForApp(Device& device, const std::string& type, const json& message);
	/// A device begins, or begins again where it was.
	/// @param device The device.
	/// @param message `{"protocol", "mirror", "known"?: {"home", "head", "seq"}}`.
	void hello(Device& device, const json& message);
	/// Answers with a piece of a file.
	/// @param device The device.
	/// @param message `{"sha256", "offset"}`.
	void sendFile(Device& device, const json& message);
	/// Takes a device's changes of the state and the records: all of them, or none.
	/// @param device The device.
	/// @param message `{"n", "base", "state"?, "records"?: [{"collection", "id", "base"?, "fields"?}]}`.
	void write(Device& device, const json& message);
	/// Takes a device's write: checks it, leaves out what others changed meanwhile, and writes the rest.
	/// @param device The device.
	/// @param places The state places; loses those left out.
	/// @param records The records; loses the same.
	/// @param base The latest change the device had.
	/// @param answer The answer to it: gets what was left out.
	/// @return Why nothing was written, or std::nullopt.
	std::optional<std::string> takeWrite(Device& device, std::vector<devices::PlaceChange>& places, json& records,
	                                     std::uint64_t base, json& answer);
	/// Why none of a device's changes can be taken.
	/// @param device The device.
	/// @param places Its changes of the state.
	/// @param records Its changes of the records.
	/// @param base The latest change it knew of.
	/// @return The reason, for a person ("" when the app it changed was replaced meanwhile); std::nullopt if they can.
	[[nodiscard]] std::optional<std::string> refusal(const Device& device,
	                                                 const std::vector<devices::PlaceChange>& places,
	                                                 const json& records, std::uint64_t base) const;
	/// Why a device's changes would make the state too large, measured once in a while.
	/// @param device The device; what it wrote since is counted.
	/// @param places Its changes.
	/// @return The reason, for a person; std::nullopt if they don't.
	[[nodiscard]] std::optional<std::string> excess(Device& device,
	                                                const std::vector<devices::PlaceChange>& places) const;
	/// A record a device made in a collection the app numbers, and what it is here.
	struct Numbered {
		std::string author;        ///< The device.
		devices::RecordKey made;   ///< What it made.
		std::string id;            ///< Its id here.
		std::uint64_t created = 0; ///< When the device stored it, which tells it from another with its id.
		std::uint64_t at = 0;      ///< The latest change before it was written here.
	};
	/// What a device's change of a record is about, when the device made that record and may not know its id here.
	/// @param device The device.
	/// @param key The record, as the device names it.
	/// @param record The change.
	/// @param base The latest change it knew of.
	/// @return It; nullptr if it isn't one of those remembered.
	[[nodiscard]] const Numbered* numberedAs(const Device& device, const devices::RecordKey& key, const json& record,
	                                         std::uint64_t base) const;
	/// Gives the records a device made the next free numbers, where the app numbers them ("devices.numbered") and
	/// someone else made one with the same number meanwhile. They are two records, not one changed twice. A message
	/// tries a number once, and a bounded count of them: a record no free one is found for stays a conflict.
	/// @param device The device.
	/// @param records Its changes of the records: their ids, and the fields that held them, are changed.
	/// @param base The latest change it knew of.
	/// @return Those that are new here, to remember once they are written.
	[[nodiscard]] std::vector<Numbered> renumber(const Device& device, json& records, std::uint64_t base) const;
	/// Makes the references of a device's records those of the records it meant: one it made may have another id here.
	/// @param device The device.
	/// @param records Its changes of the records.
	/// @param base The latest change it knew of.
	/// @param made Those just given their numbers; the ones before are remembered.
	void followNumbers(const Device& device, json& records, std::uint64_t base,
	                   const std::vector<Numbered>& made) const;
	/// Takes out of a device's changes those of what someone else changed meanwhile: what is here is kept.
	/// @param device The device.
	/// @param places Its changes of the state; those are taken out.
	/// @param records Its changes of the records; those are taken out.
	/// @param base The latest change it knew of; a record may say its own.
	/// @return Those taken out, `{"state": [place], "records": [[collection, id]]}`, each only if there are any.
	[[nodiscard]] json takeOutChanged(const Device& device, std::vector<devices::PlaceChange>& places, json& records,
	                                  std::uint64_t base) const;
	/// Why changes of the state don't fit the app, or its rules.
	/// @param places The changes.
	/// @return The reason, or std::nullopt if they fit.
	[[nodiscard]] std::optional<std::string> stateProblem(const std::vector<devices::PlaceChange>& places) const;
	/// Writes a device's records, through the models and their rules.
	/// @param records The changes, already of the right shape.
	/// @return Why they were refused, with nothing written; std::nullopt when written.
	[[nodiscard]] std::optional<std::string> writeRecords(const json& records);
	/// Takes a change of the app made on a device: a proposal by "device" for the person here, whatever the rules let
	/// others land at once.
	/// @param device The device.
	/// @param message `{"n", "head", "revision": {"message", "patch", "assets"?}}`.
	void change(Device& device, const json& message);
	/// Passes on a request to the assistant.
	/// @param device The device.
	/// @param message `{"id", "text", "options"?, "picks"?}`.
	void ask(Device& device, const json& message);
	/// Stops a request to the assistant.
	/// @param device The device.
	/// @param message `{"request"}`.
	void cancel(Device& device, const json& message);
	/// Takes an agent's reply, if it answers a device's request: that device alone gets it.
	/// @param reply The reply.
	/// @return Whether it did.
	bool answered(const json& reply);
	/// Tells a device what became of a change it sent.
	/// @param decision The decision.
	void decided(const Decision& decision);

	/* Going on at another device, and a part alone (HomeViews.cpp) */

	/// A device by its id, if it is ready for the app.
	/// @param id The id.
	/// @return It, or nullptr.
	[[nodiscard]] std::shared_ptr<Device> ready(std::string_view id) const;
	/// What a device can do and shows, as it says when it begins: the part it is to show alone is said again to one
	/// that begins anew, and forgotten when its person left it while it was away.
	/// @param device The device.
	/// @param message Its "hello".
	void beginView(Device& device, const json& message);
	/// The places of the state that each device keeps for itself and another may be told of.
	/// @return What must not be told: the shared places, the person's keys, and what holds a password.
	[[nodiscard]] std::vector<std::string> apart() const;
	/// Whether a rule keeps the part with an id from devices.
	/// @param id The id.
	/// @return It.
	[[nodiscard]] bool hidesPart(const std::string& id) const;
	/// Takes out of what is told of the view what a rule keeps from devices.
	/// @param message The "continue" message.
	void readableView(json& message) const;
	/// What the person here is in the middle of, as a device may read it.
	/// @return The "continue" message.
	[[nodiscard]] json viewHere() const;
	/// Keeps what a device offers to go on with, until the person here says.
	/// @param device The device.
	/// @param message `{"state": [[place, value]], "focus"?, "scroll"?}` (format::Handover).
	void offered(Device& device, const json& message);
	/// Goes on with what a device offered.
	/// @param device The device.
	/// @param offer What offered() kept.
	void goOn(Device& device, const json& offer);
	/// The places of an offer that this app would take from a device.
	/// @param device The device.
	/// @param offer See goOn().
	/// @return They.
	[[nodiscard]] std::vector<devices::PlaceChange> takeable(Device& device, const json& offer) const;
	/// A device's person went back to the whole app, or its part is gone.
	/// @param device The device.
	/// @param message `{}`.
	void left(Device& device, const json& message);

	/* What a device may read of a program (HomeReadable.cpp) */

	/// The state's keys that a rule keeps from devices, in whole or in part, as the document begins them.
	/// @return Their names.
	[[nodiscard]] std::set<std::string, std::less<>> hiddenKeys() const;
	/// Takes the values `defstate` gives the hidden keys out of a document's program: it says `nil` there.
	/// @param document The document, as devices may read it; its program, and its features', change.
	void hideInitialValues(json& document) const;
	/// The same, of the changes that bring a device to a version.
	/// @param patch The JSON Patch.
	/// @return It.
	[[nodiscard]] json hidingInitialValues(json patch) const;
	/// Whether the program devices would get still gives a hidden key a value: one a macro defines, for example.
	/// @return Why this version can't be sent then; empty when it can.
	[[nodiscard]] std::string readableProblem() const;

	/// Tells a device something once there is room, before the app's changes.
	/// @param device The device.
	/// @param notice The message.
	void notify(Device& device, json notice);

	/* The devices (DeviceHome.cpp) */

	/// Lets a device go: at once for the others, and its channel once nothing of it runs.
	/// @param device The device.
	/// @param reason What to tell it, or "" for nothing.
	/// @param tell Whether to run DeviceHome::onGone.
	void drop(Device& device, const std::string& reason, bool tell);
	/// Destroys the channels of the devices let go, unless one is running.
	void bury();

	DeviceHome& home;                          ///< See the constructor.
	Screen::Impl& impl;                        ///< See the constructor.
	std::string token = devices::randomName(); ///< This home, for a device that comes back.
	std::vector<std::string> shared;           ///< The state places every device shares.
	json values = json::object();              ///< What they held when last looked at: a state with only those places.
	devices::ChangeLog log;                    ///< When each place and record last changed.
	bool following = false;                    ///< The shared places were read once.
	std::uint64_t sharedSince = 0;             ///< The latest change when the shared places became these.
	std::uint64_t recordsAt = 0;               ///< data::Store::changes() when the records were last looked at.
	const void* readFrom = nullptr;            ///< The store they were read from.
	bool limited = false;                      ///< A data rule of the document keeps something from devices.
	bool useOnly = false;                      ///< See DeviceHome::setUseOnly().
	bool ruled = false;                        ///< The document has "permissions".
	std::vector<std::string> bindings;         ///< Where the person's own key bindings are (format::bindingPlaces()).
	std::string unsendable;                    ///< Why no device can be sent this version; empty when it can.
	std::map<std::string, std::shared_ptr<Visitor>> visitors; ///< The devices seen, by id.
	std::string head;                                         ///< The version whose places and files are known.
	devices::OfferedFiles files;                              ///< The app's files.
	bool behind = true;                          ///< Something may have changed unseen: everything is compared.
	std::vector<std::shared_ptr<Device>> list;   ///< The devices connected, in order.
	std::vector<std::shared_ptr<Device>> buried; ///< Let go, not destroyed yet (bury()).
	int running = 0;                             ///< Messages of channels being taken: none of those is destroyed.
	std::deque<Numbered> numbered;               ///< The latest numbered records devices made.
	std::map<int, std::pair<std::string, std::uint64_t>>
	    proposals;               ///< Who sent each proposal, and their number for it.
	json agents = json::array(); ///< agentsHere(), as last looked at.
	std::uint64_t asked = 0;     ///< Requests to the assistant passed on.
	std::map<std::string, std::pair<std::string, std::string>> asks; ///< Who asked each, and their id for it.
	std::vector<std::pair<Signal<>*, Connection>> updates;           ///< The connections to signals without arguments.
	Connection decisions = 0;                                        ///< To VersionControl::onDecision.
};

} // namespace affresco
