/// @file
/// @brief detail::takePicture: golden images, pixel for pixel, with a picture of what differs.

#include "Pictures.hpp"

#include "Headless.hpp" // the render module's frame drawn from scratch
#include "Png.hpp"      // the screen module's PNG encoder and PPM reader
#include "PngReader.hpp"

#include "affresco/render/Window.hpp"

#include <cstdint>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace affresco::automation::detail {

namespace {

/// @brief The largest golden image read: far over any picture's (16384 pixels a side, compressed).
constexpr std::uintmax_t maxGoldenBytes = std::uintmax_t{256} << 20U;

/// @brief Reads a whole file as bytes, its size known first.
/// @param path The file.
/// @param error Receives why it can't be read.
/// @return Its bytes, or std::nullopt if it can't be read or is over maxGoldenBytes.
std::optional<std::vector<std::uint8_t>> readBytes(const std::filesystem::path& path, std::string& error) {
	std::error_code failed;
	const std::uintmax_t size = std::filesystem::file_size(path, failed);
	error = failed ? "it can't be read" : "it is over 256 MiB";
	if(failed || size > maxGoldenBytes) return std::nullopt;
	error = "it can't be read";
	std::ifstream file(path, std::ios::binary);
	std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
	file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
	if(!file || file.peek() != std::ifstream::traits_type::eof()) return std::nullopt; // shorter or longer than said
	return bytes;
}

/// @brief Writes a picture as a PNG file.
/// @param path The file.
/// @param width In pixels.
/// @param height In pixels.
/// @param rgb width * height * 3 bytes.
/// @return Whether it was written: never through a link, which would write wherever it points.
bool writePng(const std::filesystem::path& path, int width, int height, std::span<const std::uint8_t> rgb) {
	const std::string png = affresco::detail::encodePng(width, height, rgb);
	if(png.empty()) return false;
#ifndef _WIN32
	// Opened without following a link, so one planted after any check can't take the picture elsewhere
	const int descriptor = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0666);
	if(descriptor < 0) return false;
	bool written = true;
	for(std::size_t offset = 0; written && offset < png.size();) {
		const ::ssize_t count = ::write(descriptor, png.data() + offset, png.size() - offset);
		if(count < 0 && errno == EINTR) continue;
		written = count > 0;
		offset += written ? static_cast<std::size_t>(count) : 0;
	}
	return ::close(descriptor) == 0 && written;
#else
	std::error_code failed;
	if(std::filesystem::is_symlink(std::filesystem::symlink_status(path, failed))) return false;
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file.write(png.data(), static_cast<std::streamsize>(png.size()));
	return static_cast<bool>(file);
#endif
}

/// @brief Compares a frame with its golden image, pixel by pixel, and draws what differs: the golden image faded to
/// grey, the pixels that differ in red.
/// @param frame What was drawn.
/// @param golden The golden image, of the same size.
/// @param diff Receives the picture of what differs (left empty when nothing does).
/// @return How many pixels differ.
std::size_t comparePixels(std::span<const std::uint8_t> frame, std::span<const std::uint8_t> golden,
                          std::vector<std::uint8_t>& diff) {
	if(std::ranges::equal(frame, golden)) return 0;
	std::size_t changed = 0;
	diff.resize(golden.size());
	for(std::size_t i = 0; i + 2 < golden.size(); i += 3) {
		const bool same = frame[i] == golden[i] && frame[i + 1] == golden[i + 1] && frame[i + 2] == golden[i + 2];
		changed += same ? 0 : 1;
		// Faded, so the red stands out: the same formula as tests/render/check.py always used
		const auto grey = static_cast<std::uint8_t>((golden[i] + golden[i + 1] + golden[i + 2]) / 6 + 128);
		diff[i] = same ? grey : 255;
		diff[i + 1] = same ? grey : 0;
		diff[i + 2] = same ? grey : 0;
	}
	return changed;
}

/// @brief Compares a frame with its golden image, which exists.
/// @param frame The frame.
/// @param picture Filled in: the outcome, and the problem when it differs.
/// @param golden The golden image's file.
/// @param options Where frames that differ go.
void compareWithGolden(const affresco::detail::RgbImage& frame, Picture& picture, const std::filesystem::path& golden,
                       const Options& options) {
	picture.outcome = Picture::Outcome::Differs;
	std::string error;
	const std::optional<std::vector<std::uint8_t>> file = readBytes(golden, error);
	const std::optional<Pixels> expected = file ? decodePng(*file, error) : std::nullopt;
	if(!expected) {
		picture.problem = "golden image " + golden.string() + ": " + error;
		return;
	}
	if(expected->width != frame.width || expected->height != frame.height) {
		picture.problem = std::to_string(frame.width) + "x" + std::to_string(frame.height) + ", golden is " +
		                  std::to_string(expected->width) + "x" + std::to_string(expected->height) +
		                  " (another display scale?)";
		return;
	}
	std::vector<std::uint8_t> diff;
	picture.changedPixels = comparePixels(frame.rgb, expected->rgb, diff);
	if(picture.changedPixels == 0) {
		picture.outcome = Picture::Outcome::Same;
		return;
	}
	picture.problem = std::to_string(picture.changedPixels) + " pixels differ";
	if(options.output.empty()) return;
	const std::filesystem::path base = options.output / picture.name;
	if(writePng(base.string() + ".png", frame.width, frame.height, frame.rgb) &&
	   writePng(base.string() + ".diff.png", frame.width, frame.height, diff))
		picture.problem += " (see " + base.string() + ".diff.png)";
}

/// @brief Checks that a frame, drawn from retained geometry where something changed, is the frame drawn from scratch:
/// a pixel a partial frame failed to redraw shows here, whatever the golden image says.
/// @param window The window that drew the frame.
/// @param scale Pixels per window unit.
/// @param frame The frame.
/// @param picture Filled in when they differ: the problem, with the frame drawn from scratch saved next to it.
/// @param options Where that frame goes.
/// @return Whether they are the same.
bool sameAsFromScratch(Window& window, float scale, const affresco::detail::RgbImage& frame, Picture& picture,
                       const Options& options) {
	const std::vector<std::uint8_t> scratch = affresco::detail::drawFromScratch(window, scale);
	if(std::ranges::equal(frame.rgb, scratch)) return true;
	picture.problem = "stale pixels: it differs from the same frame drawn from scratch";
	const std::filesystem::path reference = options.output / (picture.name + ".scratch.png");
	if(!options.output.empty() && scratch.size() == frame.rgb.size() &&
	   writePng(reference, frame.width, frame.height, scratch))
		picture.problem += " (" + reference.string() + ")";
	return false;
}

/// @brief Draws the window offscreen and reads the frame back.
/// @param camera The window, its scale, and the folder for the drawn frame.
/// @return The frame, or std::nullopt if it couldn't be drawn or read.
std::optional<affresco::detail::RgbImage> drawFrame(const Camera& camera) {
	const std::filesystem::path drawn = camera.scratch / "frame.ppm";
	if(!camera.window.saveScreenshot(drawn, camera.scale)) return std::nullopt;
	return affresco::detail::readPpm(drawn);
}

/// @brief Saves a capture in the output folder.
/// @param frame What the window showed.
/// @param picture The picture: Saved, or its problem.
/// @param options Where pictures go.
void saveCapture(const affresco::detail::RgbImage& frame, Picture& picture, const Options& options) {
	const std::filesystem::path path = options.output / (picture.name + ".png");
	if(options.output.empty()) picture.problem = "a capture needs a folder to write to (--out)";
	else if(!writePng(path, frame.width, frame.height, frame.rgb)) picture.problem = "could not write " + path.string();
	else picture.outcome = Picture::Outcome::Saved;
}

} // namespace

void checkGolden(const affresco::detail::RgbImage& frame, Picture& picture, const Options& options) {
	if(options.goldens.empty()) {
		picture.problem = "no golden images folder to compare with (--goldens)";
		return;
	}
	const std::filesystem::path golden = options.goldens / (picture.name + ".png");
	const bool record = options.policy == Goldens::Update ||
	                    (options.policy == Goldens::RecordMissing && !std::filesystem::exists(golden));
	if(record) {
		if(writePng(golden, frame.width, frame.height, frame.rgb)) picture.outcome = Picture::Outcome::Recorded;
		else picture.problem = "could not write " + golden.string();
		return;
	}
	if(!std::filesystem::exists(golden)) {
		picture.problem = "no golden image " + golden.string() + " (record it with --update)";
		return;
	}
	compareWithGolden(frame, picture, golden, options);
}

Picture takePicture(const Camera& camera, const std::string& name, PictureKind kind, const Options& options) {
	Picture picture{name, Picture::Outcome::Differs, 0, {}};
	const std::optional<affresco::detail::RgbImage> frame = drawFrame(camera);
	if(!frame) {
		picture.problem = "could not draw the window";
		return picture;
	}
	if(!sameAsFromScratch(camera.window, camera.scale, *frame, picture, options)) return picture;
	if(kind == PictureKind::Capture) saveCapture(*frame, picture, options);
	else checkGolden(*frame, picture, options);
	return picture;
}

} // namespace affresco::automation::detail
