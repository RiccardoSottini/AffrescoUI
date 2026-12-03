/// @file
/// @brief The documents the `lsp` service has open with its server (LspDocuments.hpp).

#include "lsp/LspDocuments.hpp"
#include "lsp/LspProtocol.hpp"
#include "Providers.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>

namespace affresco::services::lsp {

namespace {

constexpr std::size_t mostDocuments = 256; ///< Documents open at once; then the least recent closes.

/// @brief A line of a document.
/// @param document The document.
/// @param line The line, from 0, within it.
/// @return Its text, without its line break.
std::string_view lineOf(const Document& document, std::size_t line) {
	const std::size_t start = document.lineStarts[line];
	const std::size_t end =
	    line + 1 < document.lineStarts.size() ? document.lineStarts[line + 1] - 1 : document.text.size();
	return std::string_view(document.text).substr(start, end - start);
}

/// @brief A line or a column a call gives.
/// @param value Its value.
/// @return It, within 0 and largestPosition, or 0 if it isn't a whole number.
std::size_t count(const json& value) {
	return value.is_number_integer()
	           ? static_cast<std::size_t>(std::clamp(value.get<long long>(), 0LL, largestPosition))
			   : std::size_t{0};
}

} // namespace

Documents::Documents(std::filesystem::path root, std::string language, Notify notify)
    : root_(std::move(root)), language_(std::move(language)), notify_(std::move(notify)) {}

long long Documents::sync(const std::string& path, const json& text, const json& language) {
	std::string given = text.is_string() ? text.get<std::string>() : read(path);
	if(given.size() > largestText) throw std::runtime_error("the text is over 8 MiB");
	const auto found = documents_.find(path);
	if(found == documents_.end()) return open(path, std::move(given), language).version;
	Document& document = found->second;
	document.used = ++clock_;
	if(document.text == given) return document.version;
	document.text = std::move(given);
	index(document); // before the notification: if it throws, the lines still match the text
	++document.version;
	if(sends_)
		notify_("textDocument/didChange",
		        {{"textDocument", {{"uri", uriOf(root_, path)}, {"version", document.version}}},
		         {"contentChanges", json::array({{{"text", document.text}}})}});
	return document.version;
}

Document& Documents::open(const std::string& path, std::string text, const json& language) {
	if(documents_.size() >= mostDocuments) closeLeastRecent();
	Document opened{std::move(text), {}, language.is_string() ? language.get<std::string>() : language_, 1, ++clock_};
	if(opened.languageId.empty()) opened.languageId = "plaintext";
	if(sends_)
		notify_("textDocument/didOpen", {{"textDocument",
		                                  {{"uri", uriOf(root_, path)},
		                                   {"languageId", opened.languageId},
		                                   {"version", opened.version},
		                                   {"text", opened.text}}}});
	Document& document = documents_.emplace(path, std::move(opened)).first->second;
	index(document);
	return document;
}

void Documents::index(Document& document) {
	document.lineStarts.assign(1, 0);
	for(std::size_t i = 0; i < document.text.size(); ++i)
		if(document.text[i] == '\n') document.lineStarts.push_back(i + 1);
}

void Documents::close(const std::string& path) {
	if(documents_.erase(path) && sends_)
		notify_("textDocument/didClose", {{"textDocument", {{"uri", uriOf(root_, path)}}}});
}

json Documents::position(const std::string& path, const json& line, const json& column, bool utf16) const {
	const Document& document = documents_.at(path);
	const std::size_t row = std::min(count(line), document.lineStarts.size() - 1);
	const std::size_t at = count(column);
	return {{"line", row}, {"character", utf16 ? utf16Units(lineOf(document, row), at) : at}};
}

std::size_t Documents::codePoints(const std::string& path, std::size_t line, std::size_t column) const {
	const auto found = documents_.find(path);
	if(found == documents_.end() || line >= found->second.lineStarts.size()) return column;
	return codePointsOf(lineOf(found->second, line), column);
}

std::string Documents::read(const std::string& path) const {
	const std::optional<std::filesystem::path> file = underRoot(root_, path);
	std::string text;
	switch(file ? readBounded(*file, largestText, text) : ReadStatus::notFound) {
	case ReadStatus::read:
		break;
	case ReadStatus::notFound:
		throw std::runtime_error(path + " isn't a file");
	case ReadStatus::tooLarge:
		throw std::runtime_error(path + " is over 8 MiB");
	case ReadStatus::failed:
		throw std::runtime_error(path + " can't be read");
	}
	if(!isUtf8(text)) throw std::runtime_error(path + " isn't UTF-8 text");
	return text;
}

void Documents::closeLeastRecent() {
	const auto oldest = std::ranges::min_element(documents_, {}, [](const auto& entry) { return entry.second.used; });
	if(oldest != documents_.end()) close(std::string(oldest->first));
}

} // namespace affresco::services::lsp
