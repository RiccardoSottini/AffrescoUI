/// @file
/// @brief How the screen reads a file whole (ScreenFiles.hpp, readAll()): every byte, sized once for a file, up to a
/// limit, from where the stream stands, and a stream that can't be sought read all the same.

#include "ScreenFiles.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <streambuf>
#include <string>
#include <utility>

namespace {

/// @brief A file of some text, in the temporary folder.
/// @param name Its name.
/// @param text What it holds.
/// @return It.
std::filesystem::path fileOf(const std::string& name, const std::string& text) {
	const std::filesystem::path file = std::filesystem::temp_directory_path() / ("affrescoui-read-all-" + name);
	std::ofstream(file, std::ios::binary) << text;
	return file;
}

/// @brief What master read: `std::stringstream << rdbuf()`.
/// @param file The file.
/// @return Its bytes.
std::string streamed(const std::filesystem::path& file) {
	const std::ifstream in(file, std::ios::binary);
	std::stringstream text;
	text << in.rdbuf();
	return text.str();
}

/// @brief A buffer that can't be sought, as a pipe's: it gives its text a few bytes at a time.
class Unseekable : public std::streambuf {
public:
	/// @brief A buffer of a text.
	/// @param text The text.
	explicit Unseekable(std::string text) : text_(std::move(text)) {}

protected:
	/// @brief The next few bytes.
	/// @return The next one, or eof at the end.
	int_type underflow() override {
		if(at_ >= text_.size()) return traits_type::eof();
		const std::size_t count = std::min<std::size_t>(7, text_.size() - at_);
		char* begin = text_.data() + at_;
		setg(begin, begin, begin + count);
		at_ += count;
		return traits_type::to_int_type(*begin);
	}

private:
	std::string text_;   ///< The text.
	std::size_t at_ = 0; ///< How much of it was given.
};

} // namespace

TEST_CASE("read all: a file's bytes, the same as a stream of its buffer, whatever its size") {
	std::string large;
	for(int i = 0; large.size() < 100000; ++i) large += std::to_string(i) + (i % 13 == 0 ? "\r\n" : ",");
	for(const auto& [name, text] : {std::pair<std::string, std::string>{"empty", ""},
	                                {"one", "x"},
	                                {"small", "{ \"a\": 1 }\n"},
	                                {"zeros", std::string("a\0b\0", 4)},
	                                {"large", large}}) {
		const std::filesystem::path file = fileOf(name, text);
		const std::ifstream in(file, std::ios::binary);
		CHECK(affresco::detail::readAll(*in.rdbuf()) == text);
		CHECK(affresco::detail::readAll(*in.rdbuf()).empty()); // read to its end
		CHECK(in.good());                                      // the stream's state as it was
		CHECK(affresco::detail::readAll(*std::ifstream(file, std::ios::binary).rdbuf()) == streamed(file));
	}
}

TEST_CASE("read all: at most the limit, from where the stream stands; a file that isn't open reads nothing") {
	const std::filesystem::path file = fileOf("limit", "0123456789");
	const std::ifstream in(file, std::ios::binary);
	CHECK(affresco::detail::readAll(*in.rdbuf(), 4) == "0123");
	CHECK(affresco::detail::readAll(*in.rdbuf(), 11) == "456789");
	std::ifstream again(file, std::ios::binary);
	again.seekg(8);
	CHECK(affresco::detail::readAll(*again.rdbuf()) == "89");
	CHECK(affresco::detail::readAll(*std::ifstream(file, std::ios::binary).rdbuf(), 0).empty());
	const std::ifstream missing(std::filesystem::temp_directory_path() / "affrescoui-read-all-no-such-file");
	CHECK(affresco::detail::readAll(*missing.rdbuf()).empty());
}

TEST_CASE("read all: a buffer that can't be sought is read whole, and up to the limit") {
	std::string text;
	for(int i = 0; i < 3000; ++i) text += "line " + std::to_string(i) + "\n";
	Unseekable whole(text);
	CHECK(affresco::detail::readAll(whole) == text);
	Unseekable limited(text);
	CHECK(affresco::detail::readAll(limited, 5000) == text.substr(0, 5000));
}
