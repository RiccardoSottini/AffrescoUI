/// @file
/// server: gzip, random names and the shelf of files.

#include "affresco/pages/WebFiles.hpp"

#include "Random.hpp" // the net module's own: the system's generator
#include "io/Stb.hpp" // the imaging module's own: deflate

#include <array>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace affresco::pages {

namespace {

/// The check a gzip file ends with (CRC-32).
/// @param bytes What it holds.
/// @return It.
std::uint32_t checkOf(std::string_view bytes) {
	static const std::array<std::uint32_t, 256> table = [] {
		std::array<std::uint32_t, 256> made{};
		for(std::uint32_t i = 0; i < made.size(); ++i) {
			std::uint32_t value = i;
			for(int bit = 0; bit < 8; ++bit) value = (value & 1U) != 0 ? 0xEDB88320U ^ (value >> 1U) : value >> 1U;
			made[i] = value;
		}
		return made;
	}();
	std::uint32_t check = 0xFFFFFFFFU;
	for(const char c : bytes) check = table[(check ^ static_cast<unsigned char>(c)) & 0xFFU] ^ (check >> 8U);
	return check ^ 0xFFFFFFFFU;
}

/// Appends a number's 4 bytes, the smallest first.
/// @param out Where they go.
/// @param value The number.
void appendNumber(std::string& out, std::uint32_t value) {
	for(const unsigned shift : {0U, 8U, 16U, 24U}) out += static_cast<char>((value >> shift) & 0xFFU);
}

} // namespace

std::string gzip(std::string_view bytes) {
	// A zlib stream is the same data between two bytes and an Adler-32
	const std::vector<std::uint8_t> stream =
	    imaging::stb::deflate({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
	constexpr std::size_t before = 2, after = 4;
	if(stream.size() <= before + after) return {};
	std::string out("\x1f\x8b\x08\x00\x00\x00\x00\x00\x02\xff", 10); // no name, no time, best compression, any system
	out.append(reinterpret_cast<const char*>(stream.data()) + before, stream.size() - before - after);
	appendNumber(out, checkOf(bytes));
	appendNumber(out, static_cast<std::uint32_t>(bytes.size()));
	return out;
}

std::string randomName() {
	std::array<std::byte, 16> bytes{};
	net::fillRandom(bytes);
	constexpr std::string_view digits = "0123456789abcdef";
	std::string name;
	for(const std::byte byte : bytes) {
		name += digits[std::to_integer<std::size_t>(byte >> 4)];
		name += digits[std::to_integer<std::size_t>(byte & std::byte{15})];
	}
	return name;
}

WebFile makeWebFile(std::string type, std::string bytes) {
	WebFile file{.type = std::move(type)};
	std::string smaller = gzip(bytes);
	if(!smaller.empty() && smaller.size() + smaller.size() / 8 < bytes.size())
		file.smaller = std::make_shared<const std::string>(std::move(smaller));
	file.bytes = std::make_shared<const std::string>(std::move(bytes));
	return file;
}

const WebFile& FileShelf::Held::file() const {
	std::call_once(made_, [this] {
		file_ = makeWebFile(type_, make_());
		make_ = {}; // and what it was made of
	});
	return file_;
}

std::shared_ptr<const FileShelf::Held> FileShelf::put(std::string type, Maker make) {
	auto held = std::make_shared<const Held>(std::move(type), std::move(make));
	const std::scoped_lock lock(mutex_);
	std::erase_if(files_, [](const auto& entry) { return entry.second.expired(); });
	files_.emplace(held->name(), held);
	return held;
}

std::shared_ptr<const FileShelf::Held> FileShelf::find(std::string_view name) const {
	const std::scoped_lock lock(mutex_);
	const auto found = files_.find(name);
	return found == files_.end() ? nullptr : found->second.lock();
}

std::size_t FileShelf::size() const {
	const std::scoped_lock lock(mutex_);
	std::size_t count = 0;
	for(const auto& [name, file] : files_)
		if(!file.expired()) ++count;
	return count;
}

} // namespace affresco::pages
