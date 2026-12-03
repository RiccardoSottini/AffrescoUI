/// @file
/// @brief Tasks, underRoot(), genericUtf8(), isUtf8() and EitherStop: what the general providers share.

#include "Providers.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <system_error>

namespace affresco::services {

namespace {

/// @brief The length of the UTF-8 sequence a byte leads.
/// @param lead The byte.
/// @return 1 to 4, or 0 if the byte leads none (a continuation byte, or 0xF8 and above).
constexpr std::size_t sequenceLength(std::uint8_t lead) noexcept {
	if(lead < 0x80) return 1;
	if((lead >> 5) == 0x6) return 2;
	if((lead >> 4) == 0xE) return 3;
	if((lead >> 3) == 0x1E) return 4;
	return 0;
}

/// @brief Whether one sequence encodes a Unicode scalar value: continuation bytes after its lead, in its shortest
/// form (not overlong), at most U+10FFFF and not a surrogate.
/// @param sequence The sequence, as long as its lead byte says.
/// @return Whether it does.
// NOLINTNEXTLINE(bugprone-exception-escape): substr(1) of a non-empty sequence never throws
constexpr bool isScalar(std::string_view sequence) noexcept {
	const auto lead = static_cast<std::uint8_t>(sequence.front());
	std::uint32_t codepoint = sequence.size() == 1 ? lead : lead & (0xFFu >> (sequence.size() + 1));
	for(const char next : sequence.substr(1)) {
		const auto byte = static_cast<std::uint8_t>(next);
		if((byte >> 6) != 0x2) return false;
		codepoint = (codepoint << 6) | (byte & 0x3Fu);
	}
	constexpr std::array<std::uint32_t, 5> smallest{0, 0, 0x80, 0x800, 0x10000};
	return codepoint >= smallest[sequence.size()] && codepoint <= 0x10FFFF &&
	       (codepoint < 0xD800 || codepoint > 0xDFFF);
}

} // namespace

void failQuietly(Call& call, const char* message) noexcept {
	try {
		call.fail("failed", message);
		// NOLINTNEXTLINE(bugprone-empty-catch): nothing more can be said: the call is left to its timeout or its screen
	} catch(...) {
	}
}

Tasks::Tasks(std::size_t limit, bool now) noexcept : limit_(limit), now_(now) {}

Tasks::~Tasks() {
	for(Task& task : tasks_) task.thread.request_stop();
	tasks_.clear(); // joins
}

bool Tasks::run(std::function<void(std::stop_token)> work) {
	std::erase_if(tasks_, [](const Task& task) { return task.done->load(); });
	if(tasks_.size() >= limit_) return false;
#ifdef __EMSCRIPTEN__ // the browser build has one thread: every work runs now, on it (web/README.md)
	static_cast<void>(now_);
#else
	if(!now_) {
		auto done = std::make_shared<std::atomic<bool>>(false);
		std::jthread thread([work = std::move(work), done](std::stop_token stop) {
			work(std::move(stop));
			done->store(true);
		});
		tasks_.push_back({std::move(done), std::move(thread)});
		return true;
	}
#endif
	work(std::stop_token{}); // now, on this thread
	return true;
}

std::optional<std::filesystem::path> underRoot(const std::filesystem::path& root, std::string_view relative) {
	// A NUL ends the name the system opens: "a\0b" would be checked as one name and open "a"
	if(relative.contains('\0')) return std::nullopt;
	const std::filesystem::path given{std::u8string(relative.begin(), relative.end())};
	if(given.is_absolute() || given.has_root_name() || given.has_root_directory()) return std::nullopt;
	std::error_code error;
	std::filesystem::path resolved = std::filesystem::weakly_canonical(root / given, error);
	if(error) return std::nullopt;
	const std::filesystem::path inside = resolved.lexically_relative(root);
	if(inside.empty() || *inside.begin() == "..") return std::nullopt;
	return resolved;
}

std::string genericUtf8(const std::filesystem::path& path) {
	const std::u8string text = path.generic_u8string();
	std::string bytes(text.size(), '\0');
	std::ranges::transform(text, bytes.begin(), [](char8_t unit) { return static_cast<char>(unit); });
	return bytes;
}

std::filesystem::path pathFromUtf8(std::string_view text) {
	std::u8string units(text.size(), u8'\0');
	std::ranges::transform(text, units.begin(), [](char byte) { return static_cast<char8_t>(byte); });
	return std::filesystem::path(units);
}

// NOLINTNEXTLINE(bugprone-exception-escape): substr() from an index inside the bytes never throws
bool isUtf8(std::string_view bytes) noexcept {
	std::size_t index = 0;
	while(index < bytes.size()) {
		// ASCII, the most of most texts, eight bytes at a time: none of them has its top bit set
		for(std::uint64_t word = 0; bytes.size() - index >= sizeof word; index += sizeof word) {
			std::memcpy(&word, bytes.data() + index, sizeof word);
			if((word & 0x8080808080808080u) != 0) break;
		}
		if(index == bytes.size()) break;
		const std::size_t length = sequenceLength(static_cast<std::uint8_t>(bytes[index]));
		if(length == 0 || length > bytes.size() - index || !isScalar(bytes.substr(index, length))) return false;
		index += length;
	}
	return true;
}

ReadStatus readBounded(const std::filesystem::path& path, std::uintmax_t limit, std::string& text) {
	std::error_code error;
	if(!std::filesystem::is_regular_file(path, error)) return ReadStatus::notFound;
	const std::uintmax_t size = std::filesystem::file_size(path, error);
	if(error || size > limit) return ReadStatus::tooLarge;
	std::ifstream file(path, std::ios::binary);
	if(!file) return ReadStatus::failed;
	text.resize(static_cast<std::size_t>(size));
	file.read(text.data(), static_cast<std::streamsize>(size));
	auto total = static_cast<std::uintmax_t>(file.gcount());
	// A file that grew since its size was taken: read on, to one byte past the limit at most
	constexpr std::uintmax_t step = std::uintmax_t{64} << 10;
	while(file && total <= limit) {
		text.resize(static_cast<std::size_t>(std::min(limit + 1, total + step)));
		file.read(text.data() + total, static_cast<std::streamsize>(text.size() - total));
		total += static_cast<std::uintmax_t>(file.gcount());
	}
	text.resize(static_cast<std::size_t>(total));
	return total > limit ? ReadStatus::tooLarge : ReadStatus::read;
}

std::optional<std::string> readTextFile(const std::filesystem::path& path, Call& call) {
	constexpr std::uintmax_t largestText = std::uintmax_t{8} << 20;
	std::string text;
	switch(readBounded(path, largestText, text)) {
	case ReadStatus::notFound:
		call.fail("notFound", "no such file");
		return std::nullopt;
	case ReadStatus::tooLarge:
		call.fail("tooLarge", "the file is over 8 MiB");
		return std::nullopt;
	case ReadStatus::failed:
		call.fail("failed", "the file couldn't be read");
		return std::nullopt;
	case ReadStatus::read:
		break;
	}
	if(!isUtf8(text)) {
		call.fail("notText", "the file isn't UTF-8 text");
		return std::nullopt;
	}
	return text;
}

EitherStop::EitherStop(const std::stop_token& first, const std::stop_token& second, std::function<void()> action)
    : action_(std::move(action)) {
	first_.emplace(first, [this] { fire(); });
	second_.emplace(second, [this] { fire(); });
}

bool EitherStop::requested() const noexcept { return fired_.load(); }

// NOLINTNEXTLINE(bugprone-exception-escape): a stop callback must not throw, and the actions given don't
void EitherStop::fire() noexcept {
	if(fired_.exchange(true)) return;
	if(action_) action_();
}

} // namespace affresco::services
