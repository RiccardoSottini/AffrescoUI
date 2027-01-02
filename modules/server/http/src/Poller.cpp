/// @file
/// Waiting for many sockets at once: kqueue on Apple's systems, epoll on Linux, WSAPoll on Windows and poll elsewhere.
/// AFFRESCOUI_HTTP_POLL makes it poll everywhere, to try there what Windows runs.

#include "Sockets.hpp"

#include <algorithm>
#include <climits>
#include <cstddef>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#else
#include <cerrno>
#include <stdexcept>
#include <string>
#include <unistd.h>
#if defined(__APPLE__) && !defined(AFFRESCOUI_HTTP_POLL)
#include <array>
#include <ctime>
#include <sys/event.h>
#define AFFRESCOUI_HTTP_KQUEUE
#elif defined(__linux__) && !defined(AFFRESCOUI_HTTP_POLL)
#include <array>
#include <sys/epoll.h>
#define AFFRESCOUI_HTTP_EPOLL
#else
#include <poll.h>
#endif
#endif

namespace affresco::http {

#if defined(AFFRESCOUI_HTTP_KQUEUE) || defined(AFFRESCOUI_HTTP_EPOLL)

/* The system keeps the sockets: a slot is what is waited for on one, 1 to read and 2 to write */

namespace {

/// The most sockets one wait tells of; the others are told of by the next.
constexpr std::size_t together = 256;

} // namespace

/// The system's object.
struct Poller::System {
	/// Takes it.
	/// @param made What the system returned.
	/// @throws std::runtime_error If it is a failure.
	explicit System(int made) : object(made) {
		if(made < 0)
			throw std::runtime_error("The wait for sockets couldn't be made: " + std::system_category().message(errno));
	}
	~System() { ::close(object); }
	System(const System&) = delete;
	System& operator=(const System&) = delete;
	System(System&&) = delete;
	System& operator=(System&&) = delete;

	int object; ///< A descriptor.
};

#ifdef AFFRESCOUI_HTTP_KQUEUE

Poller::Poller() : system_(std::make_unique<System>(::kqueue())) {}

std::optional<std::uint64_t> Poller::want(Slot& slot, Handle handle, std::uint64_t id, Wanted wanted) {
	const Slot now = (wanted.read ? 1U : 0U) | (wanted.write ? 2U : 0U);
	const Slot before = slot == none ? 0 : slot;
	std::array<struct kevent, 2> changes{};
	int count = 0;
	const auto change = [&](Slot bit, std::int16_t filter) {
		if(((now ^ before) & bit) == 0) return;
		// The name travels as the pointer the system gives back, and is never followed
		// NOLINTNEXTLINE(performance-no-int-to-ptr)
		EV_SET(&changes[static_cast<std::size_t>(count++)], static_cast<uintptr_t>(handle), filter,
		       (now & bit) != 0 ? EV_ADD : EV_DELETE, 0, 0, reinterpret_cast<void*>(static_cast<std::uintptr_t>(id)));
	};
	change(1, EVFILT_READ);
	change(2, EVFILT_WRITE);
	if(count > 0) ::kevent(system_->object, changes.data(), count, nullptr, 0, nullptr);
	slot = now == 0 ? none : now;
	return std::nullopt;
}

bool Poller::wait(std::optional<std::chrono::milliseconds> most, std::vector<Ready>& ready) {
	ready.clear();
	timespec wait{};
	if(most) {
		wait.tv_sec = static_cast<time_t>(most->count() / 1000);
		wait.tv_nsec = static_cast<long>(most->count() % 1000) * 1'000'000L;
	}
	std::array<struct kevent, together> events; // NOLINT(*-member-init): the system fills it
	const int count =
	    ::kevent(system_->object, nullptr, 0, events.data(), static_cast<int>(events.size()), most ? &wait : nullptr);
	if(count < 0) return errno == EINTR;
	for(std::size_t i = 0; std::cmp_less(i, count); ++i) {
		const struct kevent& event = events[i];
		ready.push_back({.id = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(event.udata)),
		                 .read = event.filter == EVFILT_READ,
		                 .write = event.filter == EVFILT_WRITE});
	}
	return true;
}

#else

Poller::Poller() : system_(std::make_unique<System>(::epoll_create1(EPOLL_CLOEXEC))) {}

std::optional<std::uint64_t> Poller::want(Slot& slot, Handle handle, std::uint64_t id, Wanted wanted) {
	const Slot now = (wanted.read ? 1U : 0U) | (wanted.write ? 2U : 0U);
	const Slot before = slot == none ? 0 : slot;
	if(now == before) return std::nullopt;
	epoll_event event{};
	event.events = (wanted.read ? static_cast<std::uint32_t>(EPOLLIN) : 0U) |
	               (wanted.write ? static_cast<std::uint32_t>(EPOLLOUT) : 0U);
	event.data.u64 = id;
	const int change = before == 0 ? EPOLL_CTL_ADD : (now == 0 ? EPOLL_CTL_DEL : EPOLL_CTL_MOD);
	::epoll_ctl(system_->object, change, static_cast<int>(handle), &event);
	slot = now == 0 ? none : now;
	return std::nullopt;
}

bool Poller::wait(std::optional<std::chrono::milliseconds> most, std::vector<Ready>& ready) {
	ready.clear();
	const int wait = most ? static_cast<int>(std::clamp<long long>(most->count(), 0, INT_MAX)) : -1;
	std::array<epoll_event, together> events; // NOLINT(*-member-init): the system fills it
	const int count = ::epoll_wait(system_->object, events.data(), static_cast<int>(events.size()), wait);
	if(count < 0) return errno == EINTR;
	for(std::size_t i = 0; std::cmp_less(i, count); ++i) {
		const std::uint32_t happened = events[i].events;
		const bool broke = (happened & (EPOLLERR | EPOLLHUP)) != 0;
		ready.push_back({.id = events[i].data.u64,
		                 .read = broke || (happened & EPOLLIN) != 0,
		                 .write = broke || (happened & EPOLLOUT) != 0});
	}
	return true;
}

#endif

#else

/* The sockets are a list the system reads at every wait: a slot is a place in it */

#ifdef _WIN32

using PollEntry = WSAPOLLFD; ///< A socket that is waited for.

/// Waits for sockets.
/// @param entries They. @param count How many. @param milliseconds The longest wait; -1 for as long as it takes.
/// @return As poll().
static int pollNative(PollEntry* entries, std::size_t count, int milliseconds) {
	return WSAPoll(entries, static_cast<ULONG>(count), milliseconds);
}
/// Whether the last wait was only interrupted.
/// @return true if so.
static bool interrupted() noexcept { return WSAGetLastError() == WSAEINTR; }

#else

using PollEntry = pollfd; ///< A socket that is waited for.

/// Waits for sockets.
/// @param entries They. @param count How many. @param milliseconds The longest wait; -1 for as long as it takes.
/// @return As poll().
static int pollNative(PollEntry* entries, std::size_t count, int milliseconds) {
	return poll(entries, static_cast<nfds_t>(count), milliseconds);
}
/// Whether the last wait was only interrupted.
/// @return true if so.
static bool interrupted() noexcept { return errno == EINTR || errno == EAGAIN; }

#endif

/// The list.
struct Poller::System {
	std::vector<PollEntry> watched; ///< One for each socket.
	std::vector<std::uint64_t> ids; ///< Whose each is.
};

Poller::Poller() : system_(std::make_unique<System>()) {}

std::optional<std::uint64_t> Poller::want(Slot& slot, Handle handle, std::uint64_t id, Wanted wanted) {
	std::vector<PollEntry>& watched = system_->watched;
	std::vector<std::uint64_t>& ids = system_->ids;
	const auto events = static_cast<short>((wanted.read ? POLLIN : 0) | (wanted.write ? POLLOUT : 0));
	if(events != 0) {
		if(slot == none) {
			slot = watched.size();
			PollEntry entry{};
			entry.fd = static_cast<decltype(entry.fd)>(handle);
			watched.push_back(entry);
			ids.push_back(id);
		}
		watched[slot].events = events;
		return std::nullopt;
	}
	if(slot == none) return std::nullopt;
	const Slot left = slot;
	slot = none;
	watched[left] = watched.back();
	ids[left] = ids.back();
	watched.pop_back();
	ids.pop_back();
	return left < ids.size() ? std::optional(ids[left]) : std::nullopt;
}

bool Poller::wait(std::optional<std::chrono::milliseconds> most, std::vector<Ready>& ready) {
	std::vector<PollEntry>& watched = system_->watched;
	ready.clear();
	const int wait = most ? static_cast<int>(std::clamp<long long>(most->count(), 0, INT_MAX)) : -1;
	const int count = pollNative(watched.data(), watched.size(), wait);
	if(count < 0) return interrupted();
	for(std::size_t i = 0, left = static_cast<std::size_t>(count); left > 0 && i < watched.size(); ++i) {
		const short happened = watched[i].revents;
		if(happened == 0) continue;
		--left;
		const bool broke = (happened & (POLLERR | POLLNVAL)) != 0;
		ready.push_back({.id = system_->ids[i],
		                 .read = broke || (happened & (POLLIN | POLLHUP)) != 0,
		                 .write = broke || (happened & (POLLOUT | POLLHUP)) != 0});
	}
	return true;
}

#endif

Poller::~Poller() = default;

} // namespace affresco::http
