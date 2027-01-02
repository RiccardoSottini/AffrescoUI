/// @file
/// Threads with a large stack (DeepThread.hpp).

#include <affresco/server/DeepThread.hpp>

#include <cstddef>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <process.h>
#else
#include <pthread.h>
#endif

namespace affresco::server {

namespace {

constexpr std::size_t stackBytes = std::size_t{8} << 20U; ///< As a first thread has on Linux and macOS.

/// Does what the thread is for. @param body A `std::function<void()>` made with new; it is deleted.
void perform(void* body) {
	const std::unique_ptr<std::function<void()>> held(static_cast<std::function<void()>*>(body));
	(*held)();
}

#ifdef _WIN32
/// Where the thread begins. @param body See perform(). @return 0.
unsigned __stdcall begin(void* body) {
	perform(body);
	return 0;
}
#else
/// Where the thread begins. @param body See perform(). @return Nothing.
void* begin(void* body) {
	perform(body);
	return nullptr;
}
#endif

} // namespace

/// The system's thread.
struct DeepThread::Handle {
#ifdef _WIN32
	HANDLE thread = nullptr; ///< It.
#else
	pthread_t thread{}; ///< It.
#endif
};

DeepThread::DeepThread(std::function<void()> body) : handle_(std::make_unique<Handle>()) {
	auto held = std::make_unique<std::function<void()>>(std::move(body));
#ifdef _WIN32
	handle_->thread = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, static_cast<unsigned>(stackBytes), begin,
	                                                          held.get(), STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr));
	const bool started = handle_->thread != nullptr;
#else
	pthread_attr_t attributes;
	bool started = pthread_attr_init(&attributes) == 0;
	if(started) {
		(void)pthread_attr_setstacksize(&attributes, stackBytes); // refused: the system's own size
		started = pthread_create(&handle_->thread, &attributes, begin, held.get()) == 0;
		(void)pthread_attr_destroy(&attributes);
	}
#endif
	if(!started) {
		handle_.reset();
		throw std::runtime_error("the system gives no thread");
	}
	[[maybe_unused]] const auto* const given = held.release(); // the thread's now
}

DeepThread::~DeepThread() { join(); }

void DeepThread::join() {
	if(!handle_) return;
#ifdef _WIN32
	(void)WaitForSingleObject(handle_->thread, INFINITE);
	(void)CloseHandle(handle_->thread);
#else
	(void)pthread_join(handle_->thread, nullptr);
#endif
	handle_.reset();
}

} // namespace affresco::server
