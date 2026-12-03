#pragma once

/// @file
/// @brief The processor's count of retired instructions, read through the system: an exact cost on a busy machine.
///
/// A wall clock varies by 5 to 17% between runs while other processes share the machine; the number of instructions
/// a piece of work retires barely moves (about 0.2%). The benchmark reports it beside each time, and growth checks in
/// the unit tests compare it, so a "no slower" claim holds under load.
/// - **macOS:** `proc_pid_rusage` (`RUSAGE_INFO_V4`, `ri_instructions`): the whole process, every thread.
/// - **Linux:** `perf_event_open` (hardware instructions, user space only) on the thread that first reads it. A refused
///   open (`perf_event_paranoid`, a container) means unavailable.
/// - **Elsewhere:** unavailable.
///
/// It is not callgrind's count (a different machine model and scope), so the two are never compared.

#include <cstdint>
#include <optional>

#ifdef __APPLE__
#include <libproc.h>
#include <sys/resource.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <linux/perf_event.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace affresco::perf {

#ifdef __linux__
/// @brief The perf event counting this thread's user-space instructions, opened on first use.
/// @return Its file descriptor, or -1 when the system refuses it. Kept open for the process's life: one per process.
inline int instructionEvent() noexcept {
	static const int descriptor = [] {
		perf_event_attr attributes{};
		attributes.type = PERF_TYPE_HARDWARE;
		attributes.size = sizeof(attributes);
		attributes.config = PERF_COUNT_HW_INSTRUCTIONS;
		attributes.exclude_kernel = 1;
		attributes.exclude_hv = 1;
		// pid 0 and cpu -1: the calling thread, on any processor; no group, no flags.
		return static_cast<int>(syscall(SYS_perf_event_open, &attributes, 0, -1, -1, 0UL));
	}();
	return descriptor;
}
#endif

/// @brief The instructions retired so far.
/// @return The count, or nothing when this system can't read it. Only differences between two reads mean anything.
inline std::optional<std::uint64_t> retiredInstructions() noexcept {
#ifdef __APPLE__
	rusage_info_v4 usage{};
	if(proc_pid_rusage(getpid(), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&usage)) != 0) return std::nullopt;
	return usage.ri_instructions;
#endif
#ifdef __linux__
	const int descriptor = instructionEvent();
	if(descriptor < 0) return std::nullopt;
	std::uint64_t count = 0;
	if(read(descriptor, &count, sizeof(count)) != static_cast<ssize_t>(sizeof(count))) return std::nullopt;
	return count;
#endif
#if !defined(__APPLE__) && !defined(__linux__)
	return std::nullopt;
#endif
}

/// @brief Whether the counter really counts here: two reads around a little real work differ.
/// @return The answer, decided once per process: a virtual machine without a performance unit reads 0 every time.
inline bool instructionCounterAvailable() noexcept {
	static const bool available = [] {
		const std::optional<std::uint64_t> before = retiredInstructions();
		volatile std::uint64_t sum = 0; // volatile: the loop must run, not fold into a constant
		for(std::uint64_t index = 0; index < 10'000U; ++index) sum = sum + index;
		const std::optional<std::uint64_t> after = retiredInstructions();
		return before && after && *after > *before;
	}();
	return available;
}

} // namespace affresco::perf
