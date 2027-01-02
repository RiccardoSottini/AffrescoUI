/// @file
/// The phone's end of "Open on another device" (apps/ui/shared/MirrorLink.hpp), on a page and a network that are fakes:
/// the code connects once and the ticket after it, a lost connection is tried again with growing waits and at once when
/// the person looks, and a refusal is told from a network that is away.

#include "../../apps/ui/shared/MirrorLink.hpp"
#include "Helpers.hpp"

#include <doctest/doctest.h>

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using host::MirrorLink;
using host::MirrorPage;
using host::MirrorState;

namespace {

/// The address a code opens.
constexpr const char* codeAddress = "http://192.168.1.4:7000/device.html#secret";
/// The page's address without it.
constexpr const char* plainAddress = "http://192.168.1.4:7000/device.html";

/// A channel a test plays the other end of.
class FakeChannel final : public affresco::Channel {
public:
	/// Drops what is sent: these tests read only what arrives.
	void send(std::string_view /*message*/) override {}
};

/// A page and a network that keep what is asked of them.
struct FakePage {
	/// A connection asked for.
	struct Opening {
		std::string url;                                  ///< With what address.
		std::string ticket;                               ///< With what ticket.
		std::function<void(const std::string&)> onTicket; ///< Gives it a ticket.
	};
	std::vector<Opening> openings;                               ///< Every connection asked for.
	std::vector<MirrorState> shown;                              ///< Every state told.
	std::vector<std::pair<double, std::function<void()>>> later; ///< The tasks waiting, with their waits.
	std::function<void(bool)> answer;                            ///< The answer the link waits for.
	std::unique_ptr<affresco::Channel> used;                     ///< The connection the app has.
	FakeChannel* wire = nullptr;                                 ///< Its other end.
	std::string kept;                                            ///< The ticket kept.
	bool refuseAddress = false;                                  ///< Whether the address holds no code.

	/// What a link works with.
	/// @param url The page's address.
	/// @return It.
	MirrorPage page(const std::string& url) {
		MirrorPage page;
		page.url = url;
		page.ticket = kept;
		page.open = [this](const std::string& address, const std::string& ticket,
		                   std::function<void(const std::string&)> onTicket) -> std::unique_ptr<affresco::Channel> {
			openings.push_back({address, ticket, std::move(onTicket)});
			if(refuseAddress) return nullptr;
			auto channel = std::make_unique<FakeChannel>();
			wire = channel.get();
			return channel;
		};
		page.use = [this](std::unique_ptr<affresco::Channel> channel) { used = std::move(channel); };
		page.keepTicket = [this](const std::string& ticket) { kept = ticket; };
		page.forgetTicket = [this] { kept.clear(); };
		page.probe = [this](const std::string& address, std::function<void(bool)> asked) {
			CHECK(address == plainAddress); // never with its code
			answer = std::move(asked);
		};
		page.after = [this](double wait, std::function<void()> task) { later.emplace_back(wait, std::move(task)); };
		page.show = [this](MirrorState state) { shown.push_back(state); };
		return page;
	}

	/// Runs the tasks waiting now.
	/// @return The longest wait among them; -1 for none.
	double turn() {
		double longest = -1.0;
		for(const auto& [wait, task] : std::exchange(later, {})) {
			longest = std::max(longest, wait);
			task();
		}
		return longest;
	}
};

/// Connects with the code, gets a ticket and shows the app.
/// @param fake The page.
/// @param link The link.
void openApp(FakePage& fake, MirrorLink& link) {
	link.connect();
	REQUIRE(fake.openings.size() == 1);
	fake.openings[0].onTicket("first");
	fake.wire->onMessage.emit("{}");
	link.opened();
}

} // namespace

TEST_CASE("mirror link: the code connects once, then the ticket does") {
	FakePage fake;
	MirrorLink link(fake.page(codeAddress));
	openApp(fake, link);
	CHECK(fake.openings[0].url == codeAddress);
	CHECK(fake.openings[0].ticket.empty());
	CHECK(fake.kept == "first");
	CHECK(fake.shown == std::vector{MirrorState::Connecting, MirrorState::Open});

	link.closed();
	CHECK(fake.shown.back() == MirrorState::Lost);
	CHECK(fake.turn() == MirrorLink::firstWaitMs);
	REQUIRE(fake.openings.size() == 2);
	CHECK(fake.openings[1].url == plainAddress); // the secret is gone
	CHECK(fake.openings[1].ticket == "first");
	fake.openings[1].onTicket("second");           // which comes first, before anything is said
	CHECK(fake.shown.back() == MirrorState::Lost); // until the computer answers
	fake.wire->onMessage.emit("{}");
	CHECK(fake.shown.back() == MirrorState::Open);
}

TEST_CASE("mirror link: the app hears its connection, and sends on it") {
	FakePage fake;
	MirrorLink link(fake.page(codeAddress));
	link.connect();
	std::string heard;
	int closed = 0;
	fake.used->onMessage.connect([&](const std::string& message) { heard = message; });
	fake.used->onClosed.connect([&] { ++closed; });
	fake.wire->onMessage.emit("hello");
	fake.wire->onClosed.emit();
	CHECK(heard == "hello");
	CHECK(closed == 1);
}

TEST_CASE("mirror link: waits grow while the computer is away, and end when the person looks") {
	FakePage fake;
	fake.kept = "kept";
	MirrorLink link(fake.page(plainAddress));
	link.connect();
	const std::vector<double> waits{500.0, 1000.0, 2000.0, 4000.0, 8000.0, 15000.0, 15000.0};
	for(const double wait : waits) {
		link.closed();
		REQUIRE(fake.answer);
		std::exchange(fake.answer, nullptr)(false); // not there
		CHECK(fake.shown.back() == MirrorState::Lost);
		CHECK(fake.turn() == wait);
	}
	CHECK(fake.kept == "kept"); // away is no refusal

	link.closed();
	std::exchange(fake.answer, nullptr)(false);
	const std::size_t before = fake.openings.size();
	link.woken();
	CHECK(fake.openings.size() == before + 1);
	fake.turn(); // the wait it had is over: nothing more is opened
	CHECK(fake.openings.size() == before + 1);
	link.woken(); // under way already
	CHECK(fake.openings.size() == before + 1);
	link.closed();
	std::exchange(fake.answer, nullptr)(false);
	CHECK(fake.turn() == MirrorLink::firstWaitMs); // the person is here: soon again
}

TEST_CASE("mirror link: a code used before or expired asks for a new one") {
	FakePage fake;
	MirrorLink link(fake.page(codeAddress));
	link.connect();
	link.closed();
	std::exchange(fake.answer, nullptr)(true); // it is there, and said no
	CHECK(fake.shown.back() == MirrorState::Expired);
	CHECK(fake.turn() < 0.0); // nothing is tried again
	link.woken();
	CHECK(fake.openings.size() == 1);
}

TEST_CASE("mirror link: the same code while the computer is away is tried again") {
	FakePage fake;
	MirrorLink link(fake.page(codeAddress));
	link.connect();
	link.closed();
	std::exchange(fake.answer, nullptr)(false);
	fake.turn();
	REQUIRE(fake.openings.size() == 2);
	CHECK(fake.openings[1].url == codeAddress);
}

TEST_CASE("mirror link: a code scanned again falls back on the ticket of the first time") {
	FakePage fake;
	fake.kept = "kept";
	MirrorLink link(fake.page(codeAddress));
	link.connect();
	CHECK(fake.openings[0].ticket.empty()); // the code first: it may be another app's
	link.closed();
	std::exchange(fake.answer, nullptr)(true);
	fake.turn();
	REQUIRE(fake.openings.size() == 2);
	CHECK(fake.openings[1].url == plainAddress);
	CHECK(fake.openings[1].ticket == "kept");
}

TEST_CASE("mirror link: a ticket refused every time is forgotten") {
	FakePage fake;
	fake.kept = "kept";
	MirrorLink link(fake.page(plainAddress));
	link.connect();
	for(int refusal = 1; refusal < MirrorLink::mostRefusals; ++refusal) {
		link.closed();
		std::exchange(fake.answer, nullptr)(true);
		CHECK(fake.shown.back() == MirrorState::Lost);
		CHECK(fake.kept == "kept");
		fake.turn();
	}
	link.closed();
	std::exchange(fake.answer, nullptr)(true);
	CHECK(fake.shown.back() == MirrorState::Expired);
	CHECK(fake.kept.empty());
	CHECK(fake.turn() < 0.0);
}

TEST_CASE("mirror link: a ticket the computer says it takes no more is forgotten at once") {
	FakePage fake;
	fake.kept = "kept";
	MirrorLink link(fake.page(plainAddress));
	link.connect();
	REQUIRE(fake.openings.size() == 1);
	fake.openings[0].onTicket("");
	CHECK(fake.kept.empty());
	link.closed();
	CHECK_FALSE(fake.answer); // it said so itself: nothing to ask the page
	CHECK(fake.shown.back() == MirrorState::Expired);
	CHECK(fake.turn() < 0.0);
}

TEST_CASE("mirror link: without a code or a ticket, or with an address that holds none, a new code is needed") {
	FakePage fake;
	MirrorLink link(fake.page(plainAddress));
	link.connect();
	CHECK(fake.openings.empty());
	CHECK(fake.shown == std::vector{MirrorState::Expired});

	FakePage wrong;
	wrong.refuseAddress = true;
	MirrorLink other(wrong.page(codeAddress));
	other.connect();
	CHECK(wrong.shown.back() == MirrorState::Expired);
}

TEST_CASE("mirror link: an answer or a task that comes after another try, or after the end, does nothing") {
	FakePage fake;
	fake.kept = "kept";
	auto link = std::make_unique<MirrorLink>(fake.page(plainAddress));
	link->connect();
	link->closed();
	const std::function<void(bool)> late = std::exchange(fake.answer, nullptr);
	late(false);
	const std::size_t told = fake.shown.size();
	late(true); // answered already
	CHECK(fake.shown.size() == told);
	const std::size_t before = fake.openings.size();
	link.reset();
	fake.turn();
	fake.openings.back().onTicket("late");
	CHECK(fake.openings.size() == before);
	CHECK(fake.kept == "kept");
}
