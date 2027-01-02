/// @file
/// The notations (Notation.hpp): which one a file is written in, and reading and writing in either.

#include "affresco/notation/Notation.hpp"

#include "Lisp.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>

namespace affresco::notation {

namespace {

/// Whether documents written in JSON are read (readJsonDocuments()).
std::atomic<bool> jsonIsRead = false; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

} // namespace

NotationError::NotationError(const std::string& file, std::size_t line, std::size_t column, const std::string& message)
    : DocumentError("AffrescoUI screen: " + (file.empty() ? "" : file + ": ") + "line " + std::to_string(line) +
	                ", column " + std::to_string(column) + ": " + message),
      line_(line), column_(column), message_(message) {}

Notation notationOf(const std::filesystem::path& file) {
	std::string extension = file.extension().string();
	std::ranges::transform(extension, extension.begin(),
	                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return extension == ".lisp" ? Notation::Lisp : Notation::Json;
}

std::optional<Notation> notationNamed(std::string_view name) noexcept {
	if(name == "json") return Notation::Json;
	if(name == "lisp") return Notation::Lisp;
	return std::nullopt;
}

std::filesystem::path namedDocument(const std::filesystem::path& folder, std::string_view name) {
	const std::filesystem::path written = folder / (std::string(name) + ".json");
	const std::filesystem::path lisp = folder / (std::string(name) + ".lisp");
	std::error_code error;
	return !std::filesystem::is_regular_file(lisp, error) && std::filesystem::is_regular_file(written, error) ? written : lisp;
}

bool isNamedDocument(const std::filesystem::path& file, std::string_view name) {
	const std::string stem = file.stem().string();
	const std::string extension = file.extension().string();
	return stem == name && (extension == ".json" || extension == ".lisp");
}

std::string_view nameOf(Notation notation) noexcept { return notation == Notation::Lisp ? "lisp" : "json"; }

json read(std::string_view text, Notation notation) {
	return notation == Notation::Lisp ? detail::readLisp(text) : parseUntrusted(text);
}

void readJsonDocuments(bool allowed) noexcept { jsonIsRead = allowed; }

bool readsJsonDocuments() noexcept { return jsonIsRead; }

void refuseJson(const std::filesystem::path& file) {
	if(notationOf(file) == Notation::Lisp || jsonIsRead) return;
	throw DocumentError("AffrescoUI screen: " + file.string() +
	                    " is written in JSON, which AffrescoUI no longer opens: write it in Lisp with "
	                    "`affrescoui_convert <app folder>` (deprecated/README.md)");
}

json readDocument(std::string_view text, const std::filesystem::path& file) {
	refuseJson(file);
	return readData(text, file);
}

json readData(std::string_view text, const std::filesystem::path& file) {
	const Notation notation = notationOf(file);
	if(notation == Notation::Json) return parseUntrusted(text);
	try {
		return read(text, notation);
	} catch(const NotationError& error) { // the same problem, with the file it is in
		throw NotationError(file.string(), error.line(), error.column(), error.message());
	}
}

Notation notationIn(std::string_view text) noexcept {
	const auto skipBlanks = [&text] {
		const std::size_t first = text.find_first_not_of(" \t\r\n");
		text.remove_prefix(first == std::string_view::npos ? text.size() : first);
	};
	skipBlanks();
	if(text.starts_with(';')) return Notation::Lisp;
	if(!text.starts_with('{')) return Notation::Json;
	text.remove_prefix(1);
	skipBlanks();
	return text.starts_with(':') || text.starts_with(';') ? Notation::Lisp : Notation::Json;
}

std::string jsonText(std::string_view text, const std::filesystem::path& file) {
	if(notationOf(file) == Notation::Lisp) return readDocument(text, file).dump();
	if(!jsonIsRead) {
		json document;
		try {
			document = parseUntrusted(text);
			// NOLINTNEXTLINE(bugprone-empty-catch): what isn't JSON, or is too deep, is its reader's to refuse
		} catch(const std::exception&) {
		}
		const json format = document.is_object() ? document.value("format", json()) : json();
		if(format.is_string() && format.get_ref<const std::string&>().starts_with("affrescoui-")) refuseJson(file);
	}
	return std::string(text);
}

std::string write(const json& value, Notation notation) {
	if(nestingDepth(value) > maxNesting)
		throw DocumentError("AffrescoUI screen: a value nested more than " + std::to_string(maxNesting) +
		                    " levels deep can't be written");
	return notation == Notation::Lisp ? detail::writeLisp(value) : value.dump();
}

std::string format(std::string_view text) {
	detail::DocumentComments comments;
	const json value = detail::readLisp(text, comments);
	return detail::writeLisp(value, &comments);
}

} // namespace affresco::notation
