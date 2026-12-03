/// @file
/// @brief A small PNG decoder (RFC 2083) with its own inflate (RFC 1950 and 1951), after zlib's "puff": canonical
/// Huffman codes, decoded through a lookup table for codes of up to 10 bits and bit by bit for the rest. The rendering
/// check decodes every golden image, so speed matters; every refusal and its message is the bit-by-bit decoder's,
/// which the `png` fuzz target keeps as its reference (tests/fuzz/PngReference.hpp) and compares with.

#include "PngReader.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

namespace affresco::automation::detail {

namespace {

/// @brief Why a stream or file can't be read; caught at the boundary and turned into an error message.
class Malformed : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

constexpr int maxCodeLength = 15;     ///< Deflate's longest Huffman code.
constexpr int lengthSymbols = 286;    ///< Literal/length symbols deflate can use (0-285).
constexpr int distanceSymbols = 30;   ///< Distance symbols deflate can use (0-29).

/// @brief Base lengths of length symbols 257-285 (RFC 1951, 3.2.5).
constexpr std::array<int, 29> lengthBase = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                            31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
/// @brief Extra bits of length symbols 257-285.
constexpr std::array<int, 29> lengthExtra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                             2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
/// @brief Base distances of distance symbols 0-29.
constexpr std::array<int, 30> distanceBase = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                              193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
/// @brief Extra bits of distance symbols 0-29.
constexpr std::array<int, 30> distanceExtra = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                               6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
/// @brief The order code length code lengths come in (RFC 1951, 3.2.7).
constexpr std::array<int, 19> codeLengthOrder = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

/// @brief Reads a stream least significant bit first, as deflate packs it, through a 64-bit buffer refilled by bytes.
/// Bits past the ones counted are either zero or the stream's own next bits, so looking ahead never invents a bit.
class Bits {
public:
	/// @brief Reads from bytes.
	/// @param bytes The stream; must outlive the reader.
	explicit Bits(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

	/// @brief Fills the buffer with as many whole bytes as fit (at least 57 bits unless the stream ends first).
	void refill() noexcept {
		if(bytes_.size() - next_ >= 8) {
			// One 8-byte load: the bytes that don't fully fit are loaded again by the next refill, at the same places.
			std::uint64_t word = 0;
			for(std::size_t i = 0; i < 8; ++i) word |= std::uint64_t{bytes_[next_ + i]} << (8 * i);
			buffer_ |= word << count_;
			next_ += (63 - count_) / 8;
			count_ |= 56;
			return;
		}
		for(; count_ <= 56 && next_ < bytes_.size(); ++next_, count_ += 8)
			buffer_ |= std::uint64_t{bytes_[next_]} << count_;
	}

	/// @brief The bits ahead, the next one in the lowest bit; only the lowest available() are counted.
	/// @return The buffer.
	[[nodiscard]] std::uint64_t peek() const noexcept { return buffer_; }

	/// @brief How many bits the buffer holds now.
	/// @return The count.
	[[nodiscard]] unsigned available() const noexcept { return count_; }

	/// @brief Consumes bits already in the buffer.
	/// @param count How many, at most available().
	void drop(unsigned count) noexcept {
		buffer_ >>= count;
		count_ -= count;
	}

	/// @brief Reads a number of bits.
	/// @param count How many, up to 16.
	/// @return Them, the first read in the lowest bit.
	/// @throws Malformed If the stream ends first.
	int read(int count) {
		const auto wanted = static_cast<unsigned>(count);
		if(count_ < wanted) refill();
		if(count_ < wanted) throw Malformed("the compressed data ends too early");
		const auto value = static_cast<int>(buffer_ & ((std::uint64_t{1} << wanted) - 1));
		drop(wanted);
		return value;
	}

	/// @brief Skips to the next whole byte, as a stored block starts.
	void alignToByte() noexcept { drop(count_ % 8); }

	/// @brief The whole bytes left, from the next one; only after alignToByte().
	/// @return Them.
	[[nodiscard]] std::span<const std::uint8_t> rest() const noexcept { return bytes_.subspan(next_ - count_ / 8); }

	/// @brief Skips whole bytes; only after alignToByte().
	/// @param count How many, at most rest().size().
	void skip(std::size_t count) noexcept {
		next_ = next_ - count_ / 8 + count;
		buffer_ = 0;
		count_ = 0;
	}

	/// @brief The stream's size.
	/// @return In bytes.
	[[nodiscard]] std::size_t size() const noexcept { return bytes_.size(); }

private:
	std::span<const std::uint8_t> bytes_; ///< The stream.
	std::uint64_t buffer_ = 0;            ///< The bits ahead, the next one lowest.
	unsigned count_ = 0;                  ///< How many bits of buffer_ are counted.
	std::size_t next_ = 0;                ///< The next byte to load.
};

/// @brief A canonical Huffman code: a table that decodes the codes of up to tableBits bits in one lookup, and how many
/// codes each length has with the symbols in code order, for the longer codes and the stream's last bits.
class Huffman {
public:
	/// @brief Builds the code from each symbol's code length.
	/// @param lengths 0 (unused) to 15, per symbol.
	/// @throws Malformed If the lengths overfill the code space.
	explicit Huffman(std::span<const int> lengths) : symbols_(lengths.size()) {
		for(const int length : lengths) ++counts_[static_cast<std::size_t>(length)];
		int left = 1; // codes of the current length still free
		for(std::size_t length = 1; length <= maxCodeLength; ++length) {
			left = left * 2 - counts_[length];
			if(left < 0) throw Malformed("a Huffman code has more codes than fit");
		}
		std::array<int, maxCodeLength + 2> offsets{};
		for(std::size_t length = 1; length <= maxCodeLength; ++length)
			offsets[length + 1] = offsets[length] + counts_[length];
		for(std::size_t symbol = 0; symbol < lengths.size(); ++symbol)
			if(lengths[symbol] != 0)
				symbols_[static_cast<std::size_t>(offsets[static_cast<std::size_t>(lengths[symbol])]++)] =
				    static_cast<int>(symbol);
		fillTable(lengths);
	}

	/// @brief Reads one symbol.
	/// @param bits The stream.
	/// @return The symbol.
	/// @throws Malformed If no code matches, or the stream ends first.
	int decode(Bits& bits) const {
		if(bits.available() < maxCodeLength) bits.refill();
		const Entry entry = table_[bits.peek() & (tableSize - 1)];
		if(entry.length == 0 || entry.length > bits.available()) return walk(bits);
		bits.drop(entry.length);
		return entry.symbol;
	}

private:
	static constexpr unsigned tableBits = 10;                             ///< The longest code one lookup decodes.
	static constexpr std::size_t tableSize = std::size_t{1} << tableBits; ///< Entries in the table.

	/// @brief What a table entry decodes to.
	struct Entry {
		std::uint16_t symbol = 0; ///< The symbol.
		std::uint8_t length = 0;  ///< Its code's length; 0 when the code is longer than tableBits, or none.
	};

	/// @brief Gives every code of up to tableBits bits its entries: one for each value of the bits after it. Codes are
	/// numbered as the canonical walk numbers them, and reversed, since the stream sends a code's first bit lowest.
	/// @param lengths Each symbol's code length.
	void fillTable(std::span<const int> lengths) noexcept {
		std::array<unsigned, maxCodeLength + 1> next{}; // the next code of each length
		for(std::size_t length = 2; length <= maxCodeLength; ++length)
			next[length] = (next[length - 1] + static_cast<unsigned>(counts_[length - 1])) << 1;
		for(std::size_t symbol = 0; symbol < lengths.size(); ++symbol) {
			const auto length = static_cast<unsigned>(lengths[symbol]);
			if(length == 0) continue;
			const unsigned code = next[length]++;
			if(length > tableBits) continue;
			unsigned reversed = 0;
			for(unsigned bit = 0; bit < length; ++bit) reversed |= ((code >> bit) & 1U) << (length - 1 - bit);
			for(std::size_t index = reversed; index < tableSize; index += std::size_t{1} << length)
				table_[index] = Entry{static_cast<std::uint16_t>(symbol), static_cast<std::uint8_t>(length)};
		}
	}

	/// @brief Reads one symbol a bit at a time: the codes longer than the table's, a code the table doesn't have, and
	/// the stream's last bits. Fails as a bit-by-bit reader would: at the first bit the stream lacks, or after 15 bits.
	/// @param bits The stream, refilled.
	/// @return The symbol.
	/// @throws Malformed If no code matches, or the stream ends first.
	int walk(Bits& bits) const {
		const std::uint64_t ahead = bits.peek();
		int code = 0, first = 0, index = 0;
		for(unsigned length = 1; length <= maxCodeLength; ++length) {
			if(length > bits.available()) throw Malformed("the compressed data ends too early");
			code |= static_cast<int>((ahead >> (length - 1)) & 1U);
			const int count = counts_[length];
			if(code - count < first) {
				bits.drop(length);
				return symbols_[static_cast<std::size_t>(index) + static_cast<std::size_t>(code - first)];
			}
			index += count;
			first = (first + count) << 1;
			code <<= 1;
		}
		throw Malformed("a Huffman code that the table doesn't have");
	}

	std::array<int, maxCodeLength + 1> counts_{}; ///< Codes of each length.
	std::vector<int> symbols_;                    ///< Symbols, in canonical code order.
	std::array<Entry, tableSize> table_{};        ///< The codes of up to tableBits bits, by the bits that start them.
};

/// @brief Inflates deflate blocks into a buffer of a known size.
class Inflater {
public:
	/// @brief Reads a stream.
	/// @param bits The deflate data.
	/// @param expected The size the output must have.
	Inflater(Bits& bits, std::size_t expected) : bits_(bits), expected_(expected) {
		// Deflate makes at most 1032 bytes of each byte (258 for two one-bit codes), so a small stream never gets
		// the whole of a large size it names; more room is made as needed.
		out_.resize(bits.size() >= expected / mostPerByte ? expected : bits.size() * mostPerByte);
	}

	/// @brief Inflates every block.
	/// @return The output.
	/// @throws Malformed If the data is malformed or gives another size.
	std::vector<std::uint8_t> run() {
		bool last = false;
		while(!last) {
			last = bits_.read(1) == 1;
			switch(bits_.read(2)) {
			case 0: stored(); break;
			case 1: fixed(); break;
			case 2: dynamic(); break;
			default: throw Malformed("a deflate block of an unknown type");
			}
		}
		if(written_ != expected_) throw Malformed("the image data is shorter than the image");
		out_.resize(written_);
		return std::move(out_);
	}

private:
	static constexpr std::size_t mostPerByte = 1032; ///< The most output one byte of deflate data can give.

	/// @brief Makes room for more output, never past the expected size.
	/// @param count How many bytes.
	/// @return Where they go.
	/// @throws Malformed If they would go past the expected size.
	std::uint8_t* room(std::size_t count) {
		if(count > out_.size() - written_) {
			if(count > expected_ - written_) throw Malformed("the image data is longer than the image");
			out_.resize(std::min(expected_, std::max(written_ + count, out_.size() * 2)));
		}
		return out_.data() + written_;
	}

	/// @brief An uncompressed block.
	void stored() {
		bits_.alignToByte();
		const int lengthLow = bits_.read(8);
		const int length = lengthLow | (bits_.read(8) << 8);
		const int complementLow = bits_.read(8);
		const int complement = complementLow | (bits_.read(8) << 8);
		if(length != (~complement & 0xffff)) throw Malformed("a stored block's length doesn't match its check");
		const std::span<const std::uint8_t> rest = bits_.rest();
		const auto size = static_cast<std::size_t>(length);
		// A byte at a time, the stream's end would be met first unless the output's end comes strictly before it.
		if(size > std::min(rest.size(), expected_ - written_))
			throw Malformed(expected_ - written_ < rest.size() ? "the image data is longer than the image"
			                                                   : "the compressed data ends too early");
		std::copy_n(rest.begin(), size, room(size));
		written_ += size;
		bits_.skip(size);
	}

	/// @brief A block with deflate's fixed codes.
	void fixed() {
		static const std::pair<Huffman, Huffman> fixedCodes = [] {
			std::array<int, 288> lengths{};
			std::fill_n(lengths.begin(), 144, 8);
			std::fill_n(lengths.begin() + 144, 112, 9);
			std::fill_n(lengths.begin() + 256, 24, 7);
			std::fill_n(lengths.begin() + 280, 8, 8);
			std::array<int, distanceSymbols> distances{};
			distances.fill(5);
			return std::pair{Huffman(lengths), Huffman(distances)};
		}();
		codes(fixedCodes.first, fixedCodes.second);
	}

	/// @brief A block with its own codes, which come first, themselves Huffman-coded.
	void dynamic() {
		const int literals = bits_.read(5) + 257, distances = bits_.read(5) + 1, codeLengths = bits_.read(4) + 4;
		if(literals > lengthSymbols || distances > distanceSymbols) throw Malformed("a block with too many codes");
		std::array<int, 19> lengthOfLength{};
		for(int i = 0; i < codeLengths; ++i) lengthOfLength[static_cast<std::size_t>(codeLengthOrder[static_cast<std::size_t>(i)])] = bits_.read(3);
		const Huffman lengthCode(lengthOfLength);
		const std::vector<int> lengths =
		    readLengths(lengthCode, static_cast<std::size_t>(literals) + static_cast<std::size_t>(distances));
		if(lengths[256] == 0) throw Malformed("a block without an end code");
		const std::span<const int> all(lengths);
		const Huffman literal(all.first(static_cast<std::size_t>(literals)));
		const Huffman distance(all.subspan(static_cast<std::size_t>(literals)));
		codes(literal, distance);
	}

	/// @brief Reads a block's code lengths, which repeat themselves with the symbols 16 to 18.
	/// @param lengthCode The code they are written in.
	/// @param total How many there are: the literal/length codes', then the distance codes'.
	/// @return The code lengths.
	/// @throws Malformed If a repeat has nothing before it, or goes past the total.
	std::vector<int> readLengths(const Huffman& lengthCode, std::size_t total) {
		std::vector<int> lengths;
		lengths.reserve(total);
		while(lengths.size() < total) {
			const int symbol = lengthCode.decode(bits_);
			if(symbol < 16) {
				lengths.push_back(symbol);
				continue;
			}
			if(symbol == 16 && lengths.empty()) throw Malformed("a repeated code length with nothing before it");
			const int value = symbol == 16 ? lengths.back() : 0;
			const int repeat = symbol == 16 ? 3 + bits_.read(2) : symbol == 17 ? 3 + bits_.read(3) : 11 + bits_.read(7);
			if(lengths.size() + static_cast<std::size_t>(repeat) > total) throw Malformed("code lengths that overflow");
			lengths.insert(lengths.end(), static_cast<std::size_t>(repeat), value);
		}
		return lengths;
	}

	/// @brief Decodes literals and back-references until the end of the block.
	/// @param literal The literal/length code.
	/// @param distance The distance code.
	void codes(const Huffman& literal, const Huffman& distance) {
		for(int symbol = literal.decode(bits_); symbol != 256; symbol = literal.decode(bits_)) {
			if(symbol < 256) {
				*room(1) = static_cast<std::uint8_t>(symbol);
				++written_;
				continue;
			}
			const auto lengthIndex = static_cast<std::size_t>(symbol - 257);
			if(lengthIndex >= lengthBase.size()) throw Malformed("a length code out of range");
			const int length = lengthBase[lengthIndex] + bits_.read(lengthExtra[lengthIndex]);
			const auto distanceIndex = static_cast<std::size_t>(distance.decode(bits_));
			if(distanceIndex >= distanceBase.size()) throw Malformed("a distance code out of range");
			const std::size_t back = static_cast<std::size_t>(distanceBase[distanceIndex]) +
			                         static_cast<std::size_t>(bits_.read(distanceExtra[distanceIndex]));
			if(back > written_) throw Malformed("a reference before the start of the data");
			copyBack(back, static_cast<std::size_t>(length));
		}
	}

	/// @brief Repeats output that came before: in one copy when the two don't overlap, else a byte at a time, as each
	/// byte copied may be one the reference itself wrote.
	/// @param back How far back it starts, at most the output so far.
	/// @param length How many bytes.
	/// @throws Malformed If they would go past the expected size.
	void copyBack(std::size_t back, std::size_t length) {
		std::uint8_t* to = room(length);
		const std::uint8_t* from = to - back;
		if(back >= length) std::copy_n(from, length, to);
		else if(back == 1) std::fill_n(to, length, *from);
		else
			for(std::size_t i = 0; i < length; ++i) to[i] = from[i];
		written_ += length;
	}

	Bits& bits_;                    ///< The stream.
	std::size_t expected_;          ///< The size the output must have.
	std::vector<std::uint8_t> out_; ///< The output: its first written_ bytes so far.
	std::size_t written_ = 0;       ///< How many bytes of out_ are output.
};

/// @brief Reads a big-endian 32-bit number (PNG's and zlib's order).
/// @param bytes At least 4 bytes.
/// @return The number.
std::uint32_t bigEndian(std::span<const std::uint8_t> bytes) {
	return (std::uint32_t{bytes[0]} << 24) | (std::uint32_t{bytes[1]} << 16) | (std::uint32_t{bytes[2]} << 8) |
	       std::uint32_t{bytes[3]};
}

/// @brief The Adler-32 checksum that ends a zlib stream.
/// @param data The data.
/// @return Its checksum.
std::uint32_t adler32(std::span<const std::uint8_t> data) {
	// Sums of up to 5552 bytes can't overflow 32 bits before the modulo (zlib's NMAX), so it is taken once per run.
	constexpr std::uint32_t modulus = 65521;
	constexpr std::size_t run = 5552;
	std::uint32_t a = 1, b = 0;
	for(std::size_t at = 0; at < data.size(); at += run) {
		for(const std::uint8_t byte : data.subspan(at, std::min(run, data.size() - at))) {
			a += byte;
			b += a;
		}
		a %= modulus;
		b %= modulus;
	}
	return (b << 16) | a;
}

/// @brief Paeth's predictor (PNG filter 4).
/// @param left The byte to the left.
/// @param up The byte above.
/// @param corner The byte above to the left.
/// @return The one closest to left + up - corner.
int paeth(int left, int up, int corner) {
	const int estimate = left + up - corner;
	const int toLeft = std::abs(estimate - left), toUp = std::abs(estimate - up), toCorner = std::abs(estimate - corner);
	if(toLeft <= toUp && toLeft <= toCorner) return left;
	return toUp <= toCorner ? up : corner;
}

/// @brief Undoes one row's filter, in place: each byte is a difference from what the filter predicts from the
/// bytes before it (the pixel to the left, the one above, and the one above the left one, 0 outside the image).
/// @param filter The row's filter: 0 None, 1 Sub, 2 Up, 3 Average, 4 Paeth.
/// @param row The row, without its filter byte.
/// @param above The row above, unfiltered; zeros for the first row.
/// @param channels Bytes per pixel.
void unfilterRow(int filter, std::span<std::uint8_t> row, std::span<const std::uint8_t> above, std::size_t channels) {
	const auto add = [&row](std::size_t i, int prediction) { row[i] = static_cast<std::uint8_t>(row[i] + prediction); };
	const std::size_t first = std::min(channels, row.size()); // the first pixel's bytes, with nothing to the left
	switch(filter) {
	case 1:
		for(std::size_t i = first; i < row.size(); ++i) add(i, row[i - channels]);
		break;
	case 2:
		for(std::size_t i = 0; i < row.size(); ++i) add(i, above[i]);
		break;
	case 3:
		for(std::size_t i = 0; i < first; ++i) add(i, above[i] / 2);
		for(std::size_t i = first; i < row.size(); ++i) add(i, (row[i - channels] + above[i]) / 2);
		break;
	case 4:
		for(std::size_t i = 0; i < first; ++i) add(i, paeth(0, above[i], 0));
		for(std::size_t i = first; i < row.size(); ++i) add(i, paeth(row[i - channels], above[i], above[i - channels]));
		break;
	default:
		break;
	}
}

/// @brief Undoes the row filters, in place.
/// @param data The rows, each after its filter byte.
/// @param stride Bytes per row, without the filter byte.
/// @param channels Bytes per pixel.
/// @throws Malformed If a row names an unknown filter.
void unfilter(std::vector<std::uint8_t>& data, std::size_t stride, std::size_t channels) {
	const std::size_t rows = data.size() / (stride + 1);
	const std::vector<std::uint8_t> zeros(stride); // what the first row sees above it
	for(std::size_t y = 0; y < rows; ++y) {
		const std::span<std::uint8_t> row(data.data() + y * (stride + 1) + 1, stride);
		const std::span<const std::uint8_t> above =
		    y > 0 ? std::span<const std::uint8_t>(row.data() - (stride + 1), stride)
			      : std::span<const std::uint8_t>(zeros);
		const int filter = data[y * (stride + 1)];
		if(filter > 4) throw Malformed("a row with an unknown filter");
		unfilterRow(filter, row, above, channels);
	}
}

/// @brief What a PNG's chunks say: its header's numbers and its compressed image data.
struct Chunks {
	std::uint32_t width = 0, height = 0; ///< In pixels.
	std::size_t channels = 0;            ///< 3 (RGB) or 4 (RGBA).
	std::vector<std::uint8_t> data;      ///< The IDAT chunks, joined.
};

/// @brief Reads a PNG's header chunk (IHDR) into its numbers.
/// @param body The chunk's data.
/// @param chunks Receives the size and the channels.
/// @throws Malformed If it isn't an 8-bit RGB or RGBA image without interlacing.
void readHeader(std::span<const std::uint8_t> body, Chunks& chunks) {
	if(body.size() != 13) throw Malformed("a header of the wrong size");
	chunks.width = bigEndian(body);
	chunks.height = bigEndian(body.subspan(4));
	const bool kind = body[8] == 8 && (body[9] == 2 || body[9] == 6); // 8 bits a sample, RGB or RGBA
	if(!kind || body[10] != 0 || body[11] != 0 || body[12] != 0)
		throw Malformed("not an 8-bit RGB or RGBA image without interlacing");
	chunks.channels = body[9] == 2 ? 3 : 4;
}

/// @brief Checks a picture's size against the pixel limit.
/// @param chunks Its header.
/// @throws Malformed If a side is 0, or it has more pixels than the limit.
void checkSize(const Chunks& chunks) {
	// Each side within the limit first, then their product in 64 bits: a 32-bit size_t (WebAssembly) would wrap.
	if(chunks.width == 0 || chunks.height == 0 || chunks.width > maxPicturePixels || chunks.height > maxPicturePixels ||
	   std::uint64_t{chunks.width} * chunks.height > maxPicturePixels)
		throw Malformed("an image of " + std::to_string(chunks.width) + " x " + std::to_string(chunks.height) +
		                " pixels, more than " + std::to_string(maxPicturePixels));
}

/// @brief Reads a PNG's chunks.
/// @param file The file.
/// @return Its header and image data.
/// @throws Malformed If it isn't a PNG of the kind decodePng() reads.
Chunks readChunks(std::span<const std::uint8_t> file) {
	static constexpr std::array<std::uint8_t, 8> signature = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
	if(file.size() < 8 || !std::equal(signature.begin(), signature.end(), file.begin())) throw Malformed("not a PNG file");
	Chunks chunks;
	for(std::size_t at = 8; at + 12 <= file.size();) {
		const std::uint32_t length = bigEndian(file.subspan(at));
		if(length > file.size() - at - 12) throw Malformed("a chunk longer than the file");
		const std::string_view kind(reinterpret_cast<const char*>(file.data() + at + 4), 4);
		const std::span<const std::uint8_t> body = file.subspan(at + 8, length);
		if(kind == "IHDR") {
			readHeader(body, chunks);
		} else if(kind == "IDAT") {
			chunks.data.insert(chunks.data.end(), body.begin(), body.end());
		} else if(kind == "IEND") {
			break;
		}
		at += 12 + length;
	}
	if(chunks.channels == 0) throw Malformed("no header");
	checkSize(chunks);
	return chunks;
}

/// @brief Decompresses a zlib stream, throwing.
/// @param stream The stream.
/// @param expected The size it must give.
/// @return The bytes.
/// @throws Malformed If it can't.
std::vector<std::uint8_t> inflateOrThrow(std::span<const std::uint8_t> stream, std::size_t expected) {
	if(stream.size() < 6) throw Malformed("the compressed data is too short");
	if((stream[0] & 0x0f) != 8 || (stream[0] >> 4) > 7 || ((stream[0] << 8) | stream[1]) % 31 != 0 || (stream[1] & 0x20))
		throw Malformed("not a zlib stream of deflate data without a dictionary");
	Bits bits(stream.subspan(2, stream.size() - 6));
	std::vector<std::uint8_t> out = Inflater(bits, expected).run();
	if(adler32(out) != bigEndian(stream.subspan(stream.size() - 4))) throw Malformed("the data's checksum is wrong");
	return out;
}

} // namespace

std::optional<std::vector<std::uint8_t>> inflateZlib(std::span<const std::uint8_t> stream, std::size_t expected,
                                                     std::string& error) {
	try {
		return inflateOrThrow(stream, expected);
	} catch(const Malformed& problem) {
		error = problem.what();
		return std::nullopt;
	}
}

std::optional<Pixels> decodePng(std::span<const std::uint8_t> file, std::string& error) {
	try {
		const Chunks chunks = readChunks(file);
		const std::size_t stride = std::size_t{chunks.width} * chunks.channels;
		std::vector<std::uint8_t> data = inflateOrThrow(chunks.data, (stride + 1) * chunks.height);
		unfilter(data, stride, chunks.channels);

		Pixels pixels{static_cast<int>(chunks.width), static_cast<int>(chunks.height), {}};
		const std::size_t rowBytes = std::size_t{chunks.width} * 3;
		pixels.rgb.resize(rowBytes * chunks.height);
		for(std::size_t y = 0; y < chunks.height; ++y) {
			const std::uint8_t* row = data.data() + y * (stride + 1) + 1;
			std::uint8_t* to = pixels.rgb.data() + y * rowBytes;
			if(chunks.channels == 3) {
				std::copy_n(row, rowBytes, to);
				continue;
			}
			for(std::size_t x = 0; x < chunks.width; ++x) std::copy_n(row + x * chunks.channels, 3, to + x * 3);
		}
		return pixels;
	} catch(const Malformed& problem) {
		error = problem.what();
		return std::nullopt;
	}
}

} // namespace affresco::automation::detail
