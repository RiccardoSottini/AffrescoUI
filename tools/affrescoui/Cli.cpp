/// @file
/// What the commands share: arguments, files and the application types (Cli.hpp).

#include "Cli.hpp"
#include "JsonText.hpp"

#include <affresco/affresco.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace affresco::cli {

Arguments::Arguments(std::span<const std::string_view> args, std::span<const std::string_view> valued,
                     std::span<const std::string_view> flags) {
	for(std::size_t i = 0; i < args.size(); ++i) {
		const std::string_view arg = args[i];
		if(!arg.starts_with('-') || arg == "-") {
			positional_.emplace_back(arg);
		} else if(std::ranges::find(valued, arg) != valued.end()) {
			if(i + 1 >= args.size()) throw UsageError(std::string(arg) + " needs a value");
			values_[std::string(arg)] = args[++i];
		} else if(std::ranges::find(flags, arg) != flags.end()) {
			values_[std::string(arg)] = "";
		} else {
			throw UsageError("unknown option " + std::string(arg));
		}
	}
}

std::optional<std::string> Arguments::value(std::string_view name) const {
	const auto it = values_.find(name);
	return it != values_.end() ? std::optional(it->second) : std::nullopt;
}

bool Arguments::flag(std::string_view name) const { return values_.contains(name); }

std::filesystem::path Arguments::file() const {
	if(positional_.size() != 1) throw UsageError("expected one screen file");
	return positional_[0];
}

std::string readFile(const std::filesystem::path& path) {
	const std::ifstream file(path, std::ios::binary);
	if(!file) throw std::runtime_error("can't read " + path.string());
	std::stringstream text;
	text << file.rdbuf();
	return text.str();
}

void writeFile(const std::filesystem::path& path, std::string_view content) {
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	if(!file.write(content.data(), static_cast<std::streamsize>(content.size())))
		throw std::runtime_error("can't write " + path.string());
}

void writeDocument(const std::filesystem::path& path, const json& document, std::string_view before) {
	if(notation::notationOf(path) == notation::Notation::Json) {
		writeFile(path, printText(parseText(document.dump())));
		return;
	}
	std::size_t comment = 0; // where the comment lines and the empty ones after them end
	while(comment < before.size() && (before[comment] == ';' || before[comment] == '\n')) {
		const std::size_t end = before.find('\n', comment);
		comment = end == std::string_view::npos ? before.size() : end + 1;
	}
	if(notation::notationIn(before) == notation::Notation::Json) comment = 0;
	writeFile(path, std::string(before.substr(0, comment)) + notation::write(document, notation::Notation::Lisp));
}

void registerApplicationTypes([[maybe_unused]] Screen& screen) {
	screen.setPlaceholderTypes(true); // other apps' types show as plain panels
}

} // namespace affresco::cli
