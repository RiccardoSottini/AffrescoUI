#pragma once

/// @file
/// DeviceHome::State: an app's home. It follows the running screen, tells each device what changed since what that
/// device has, and takes what devices send, which it trusts no more than anyone's message (modules/screen/README.md,
/// "One app on several devices").

#include "AppFiles.hpp"
#include "ChangeLog.hpp"
#include "Messages.hpp"
#include "Places.hpp"
#include "ScreenImpl.hpp"

#include "affresco/DeviceSync.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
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

	/// A device connected.
	struct Device {
		std::string id;                                              ///< Its id (DeviceHome::add()).
		std::unique_ptr<Channel> channel;                            ///< Its channel; closed when this goes.
		devices::Assembler parts{devices::HomeLimits::messageBytes}; ///< Its long messages.
		devices::Allowance messages{devices::HomeLimits::messagesAtOnce,
		                            devices::HomeLimits::messagesPerSecond}; ///< Its messages.
		devices::Allowance bytes{devices::HomeLimits::bytesAtOnce,
		                         devices::HomeLimits::bytesPerSecond}; ///< Their size.
		devices::Allowance requests{devices::HomeLimits::requestsAtOnce,
		                            devices::HomeLimits::requestsPerSecond}; ///< Requests and changes of the app.
		std::string author;                 ///< Whose its changes are, in the log: this mirror's alone.
		bool ready = false;                 ///< It said hello, and gets what changes.
		bool gone = false;                  ///< Removed: nothing more is sent to it or read from it.
		std::string head;                   ///< The version it shows.
		std::uint64_t known = 0;            ///< The latest change it was sent.
		std::uint64_t pagedAt = 0;          ///< Collections changed whole until here were sent again, or are in pages.
		std::size_t files = 0;              ///< The files it was told of.
		std::deque<Page> pages;             ///< The collections it is being sent whole.
		bool opening = false;               ///< It waits for "ready", after a snapshot's pages.
		std::uint64_t sent = 0;             ///< Messages it was sent, but for pieces of files.
		std::uint64_t got = 0;              ///< Those it said it took.
		json answers = json::array();       ///< What became of its writes, for the next message.
		std::set<devices::RecordKey> again; ///< Records it wrote: sent as they are here now.
		std::deque<json> notices;           ///< Replies and decisions waiting for room.
		std::deque<json> held;              ///< Its messages, while the home shows another version.
		std::size_t heldBytes = 0;          ///< About their size.
		std::size_t written = 0;            ///< About how much it wrote since the state was last measured.
		std::set<std::string> asks;         ///< Its requests to the assistant still open, by the home's id.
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

	/* What changed here (Home.cpp) */

	/// Whether the screen shows something that isn't the app as it is: a proposal, a past version, a picture being
	/// drawn. Devices keep what they have meanwhile.
	/// @return It.
	[[nodiscard]] bool elsewhere() const;
	/// The screen was updated.
	void updated();
	/// Notes what changed since the last time, so that every device is told.
	/// @param author Who changed it: a Device::author, or "" for this home.
	/// @param only The places to look at: what no place meets is left for later. nullptr for all.
	void absorb(const std::string& author, const std::vector<std::string>* only = nullptr);
	/// Notes the records written since the last time.
	/// @param author Who wrote them.
	void absorbRecords(const std::string& author);
	/// Offers the files the records name, when they are first looked at.
	void offerRecords();
	/// Takes the document's shared places and its files, when another version landed.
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
	/// What a device lacks, as one message.
	/// @param device The device; it counts as told.
	/// @return The message; null when it lacks nothing.
	[[nodiscard]] json changesFor(Device& device);
	/// The version a device lacks.
	/// @param device The device.
	/// @return How to get to it from the one it shows; null if it can't be told.
	[[nodiscard]] json commitFor(const Device& device) const;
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
	/// @param message `{"n", "base", "state"?, "records"?}`.
	void write(Device& device, const json& message);
	/// Why none of a device's changes can be taken.
	/// @param device The device.
	/// @param places Its changes of the state.
	/// @param base The latest change it knew of.
	/// @return The reason, for a person ("" when the app it changed was replaced meanwhile); std::nullopt if they can.
	[[nodiscard]] std::optional<std::string>
	refusal(const Device& device, const std::vector<devices::PlaceChange>& places, std::uint64_t base) const;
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
	/// Takes out of a device's changes those of what someone else changed meanwhile: what is here is kept.
	/// @param device The device.
	/// @param places Its changes of the state; those are taken out.
	/// @param records Its changes of the records; those are taken out.
	/// @param base The latest change it knew of.
	/// @return Those taken out, `{"state": [place], "records": [[collection, id]]}`, each only if there are any.
	[[nodiscard]] json takeOutChanged(const Device& device, std::vector<devices::PlaceChange>& places, json& records,
	                                  std::uint64_t base) const;
	/// Why changes of the state don't fit the app.
	/// @param places The changes.
	/// @return The reason, or std::nullopt if they fit.
	[[nodiscard]] std::optional<std::string> stateProblem(const std::vector<devices::PlaceChange>& places) const;
	/// Writes a device's records, through the models and their rules.
	/// @param records The changes, already of the right shape.
	/// @return Why they were refused, with nothing written; std::nullopt when written.
	[[nodiscard]] std::optional<std::string> writeRecords(const json& records);
	/// Writes one of them.
	/// @param store The store.
	/// @param record The change.
	/// @throws data::DataError If the model or a rule of the data refuses it.
	static void writeRecord(data::Store& store, const json& record);
	/// Takes a change of the app made on a device, under the rules of this home, as DeviceHome's author "device".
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
	std::string head;                          ///< The version whose places and files are known.
	devices::OfferedFiles files;               ///< The app's files.
	bool behind = true;                        ///< Something may have changed unseen: everything is compared.
	std::vector<std::shared_ptr<Device>> list; ///< The devices connected, in order.
	std::vector<std::shared_ptr<Device>> buried; ///< Let go, not destroyed yet (bury()).
	int running = 0;                             ///< Messages of channels being taken: none of those is destroyed.
	std::deque<Numbered> numbered;               ///< The latest numbered records devices made.
	std::map<int, std::pair<std::string, std::uint64_t>>
	    proposals;           ///< Who sent each proposal, and their number for it.
	std::uint64_t asked = 0; ///< Requests to the assistant passed on.
	std::map<std::string, std::pair<std::string, std::string>> asks; ///< Who asked each, and their id for it.
	std::vector<std::pair<Signal<>*, Connection>> updates;           ///< The connections to signals without arguments.
	Connection decisions = 0;                                        ///< To VersionControl::onDecision.
};

} // namespace affresco
