/// @file
/// @brief Documents that hold programs (Document.hpp): files read into documents, and what a `program` section builds.

#include <affresco/lisp/Document.hpp>

#include "machine/Namespaces.hpp"
#include "program/DocumentParts.hpp"
#include "program/Rebuild.hpp"
#include "program/TopLevel.hpp"
#include "reader/Reader.hpp"

#include <affresco/notation/Lexer.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <mutex>
#include <optional>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace affresco::lisp {

namespace {

/// @brief How many a thread keeps once a section with features' files is built: a revision on an app with eight
/// features judges each feature's program alone (Composition) and the app's effective program before and after, twice
/// for a proposal's rebase.
constexpr std::size_t keptFeatureBuilds = 24;

/// @brief The prefix of the files a feature's program brings into an effective program.
constexpr std::string_view featuresPrefix = "features/";

/// @brief How many sections builtProgram() built on this thread (programBuilds()).
/// @return The count, to change.
std::size_t& buildsMade() noexcept {
	thread_local std::size_t made = 0;
	return made;
}

/// @brief How many builds the thread keeps now: keptBuilds, then keptFeatureBuilds for good (keepFeatureBuilds()).
/// @return The limit, to change.
std::size_t& keptLimit() noexcept {
	thread_local std::size_t limit = keptBuilds;
	return limit;
}

/// @brief What a program can't build: what is read when a file is, or what only a revision brings.
constexpr std::array<std::string_view, 5> unbuildable = {"include", "assets", "features", "program", "$schema"};

} // namespace

LispError problemIn(const std::string& name, const std::string& message) { return {"", 0, 0, name, message}; }

namespace {

/// @brief Builds a section, under the limits: in part from an earlier build if it can (Program::rebuild()).
/// @param section The section.
/// @param previous The earlier build, or nullptr.
/// @return What it built.
/// @throws LispError If it can't be built, naming the definition.
std::shared_ptr<const BuiltProgram> buildSection(const json& section, const BuiltProgram* previous) {
	Program program = programOf(section);
	Limits limits;
	limits.budget.operations = maxBuildOperations;
	limits.budget.bytes = maxBuildBytes;
	auto built = std::make_shared<BuiltProgram>();
	built->tree = previous && previous->record ? program.rebuild(*previous->record, limits) : program.build(limits);
	built->record = program.record();
	for(const Entry& entry : program.entries()) // the build read each entry, so its kind is the record's
		if(const auto at = built->record->index.find(entry.name);
		   at != built->record->index.end() && built->record->definitions[at->second]->kind == "defmacro")
			built->macros.push_back(entry.text);
	built->undefined = program.undefinedNames();
	built->truth = program.truthTests();
	built->extensions = program.extensions();
	built->namesUsed = program.namesUsed();
	built->namedCalls = program.namedCalls();
	built->defaulted = program.defaulted();
	return built;
}

/// @brief The error of a section or a member the program builds and the document writes differently.
/// @param what The section, or `section.member`.
/// @return The error.
LispError builtAndWritten(const std::string& what) {
	return problemIn("", "\"" + what +
	                         "\" is built by the program and written in the document differently: change its "
	                         "definition under /program");
}

/// @brief Puts the members of a written section into the same section built: a member both give must be the same, but
/// one a `defdefaults` gave, which the written one replaces.
/// @param built The built section, an object.
/// @param key The section's name.
/// @param written The written section, an object.
/// @param defaulted The members a `defdefaults` gave.
/// @throws LispError If a member is both built and written differently.
void mergeWrittenMembers(json& built, const std::string& key, const json& written,
                         const std::set<std::pair<std::string, std::string>>& defaulted) {
	for(const auto& [member, value] : written.items()) {
		const auto found = built.find(member);
		if(found == built.end() || defaulted.contains({key, member})) built[member] = value;
		else if(*found != value) throw builtAndWritten(std::format("{}.{}", key, member));
	}
}

/// @brief Puts one written section into the built tree. A member both give must be the same, but one a `defdefaults`
/// gave, which the written one replaces.
/// @param tree The tree.
/// @param key The section's name.
/// @param written Its value.
/// @param defaulted The members a `defdefaults` gave.
/// @throws LispError If a member is both built and written differently.
void mergeWritten(json& tree, const std::string& key, const json& written,
                  const std::set<std::pair<std::string, std::string>>& defaulted) {
	const auto found = tree.find(key);
	if(found == tree.end()) {
		tree[key] = written;
	} else if(*found == written) {                       // NOLINT(bugprone-branch-clone): nothing to do
	} else if(found->is_array() && written.is_array()) { // a list joins, as an include's does: `persist`
		for(const json& item : written)
			if(std::ranges::find(*found, item) == found->end()) found->push_back(item);
	} else if(found->is_object() && written.is_object()) {
		mergeWrittenMembers(*found, key, written, defaulted);
	} else if(key != "format" && key != "version") {
		throw builtAndWritten(key);
	}
}

/// @brief Blanks a span of a text: each character but a line's end made a space, so every other form keeps its line and
/// column.
/// @param text The text.
/// @param start Where the span starts.
/// @param end Where it ends.
void blank(std::string& text, std::size_t start, std::size_t end) {
	for(std::size_t at = start; at < end; ++at)
		if(text[at] != '\n' && text[at] != '\r') text[at] = ' ';
}

/// @brief Tells whether a program file's first form is an `ns` form, by its first two tokens.
/// @param text The file's text.
/// @return Whether it is.
bool startsWithNamespace(std::string_view text) {
	try {
		notation::Lexer lexer(text, true);
		const notation::Token first = lexer.next();
		if(first.kind != notation::TokenKind::OpenNode) return false;
		const notation::Token second = lexer.next();
		return second.kind == notation::TokenKind::Word && second.text == "ns";
	} catch(const DocumentError&) {
		return false; // the reader says what is wrong
	}
}

/// @brief What a program file's text says beside its definitions: its include forms and its ns form.
struct FileForms {
	json includes = json::array(); ///< The files it names, in order: its include forms', then its ns form's.
	std::string declaration;       ///< Its ns form's text, with the comments above it; "" if it has none.
};

/// @brief Adds the files an ns form requires to a file's includes, after its own include forms', each once.
/// @param declaration What the form says.
/// @param includes The file's includes.
void addRequired(const NamespaceDeclaration& declaration, json& includes) {
	const auto named = [&includes](const std::string& path) {
		const std::string normal = std::filesystem::path(path).lexically_normal().generic_string();
		return std::ranges::any_of(includes, [&](const json& include) {
			return std::filesystem::path(include.get<std::string>()).lexically_normal().generic_string() == normal;
		});
	};
	for(const Required& required : declaration.required)
		if(!required.path.empty() && !named(required.path)) includes.push_back(required.path);
}

/// @brief The word at the head of a list form, as the reader read it.
/// @param form The form.
/// @return The word, or "" if the form is no list with a word first.
std::string_view listHead(const Value& form) {
	if(form.kind() != Kind::List || form.count() == 0 || form.at(0).kind() != Kind::Symbol) return "";
	return form.at(0).text();
}

/// @brief Adds the files an `(include "a.lisp" ...)` form names to a file's includes.
/// @param form The form.
/// @param file The file's name, for errors.
/// @param includes The file's includes.
/// @throws LispError If it names something other than a file.
void addIncluded(const Value& form, const std::string& file, json& includes) {
	for(std::size_t at = 1; at < form.count(); ++at) {
		const Kind kind = form.at(at).kind();
		if((kind != Kind::String && kind != Kind::Symbol) || form.at(at).text().empty()) {
			const Place place = form.at(at).place().line != 0 ? form.at(at).place() : form.place();
			throw LispError(file, place.line, place.column, "", "include names files, each a string");
		}
		includes.push_back(std::string(form.at(at).text()));
	}
}

/// @brief Takes a program file's `(include "a.lisp" ...)` forms and its first form `(ns ...)` out of its text, each
/// character but a line's end made a space, so every other form keeps its line and column. They are read with the
/// file, and are no entry of the program: a revision has no way to add one, so none changes which files the loader
/// reads. An ns form takes the comments above it along, so that its text reads from the file's first line.
/// @param text The file's text.
/// @param file Its name, for errors.
/// @param forms Gets what they say.
/// @return The text without them.
/// @throws LispError If an include names something other than a file, or the ns form doesn't read.
std::string withoutFileForms(std::string_view text, const std::string& file, FileForms& forms) {
	std::string kept(text);
	Heap heap;
	Reader reader(heap, text, file);
	std::optional<NamespaceDeclaration> declared;
	for(bool first = true; const auto read = reader.next(); first = false) {
		const ReadForm& item = *read;
		const Value& form = item.form;
		const std::string_view head = listHead(form);
		if(head == "ns" && first) { // elsewhere, the split into entries refuses it
			declared = readNamespaceForm(form, file);
			const std::size_t start = text.starts_with("\xEF\xBB\xBF") ? 3 : 0;
			const std::size_t end = pastSameLineComment(text, item.end);
			forms.declaration = std::string(text.substr(start, end - start));
			blank(kept, start, end);
			continue;
		}
		if(head != "include") continue;
		addIncluded(form, file, forms.includes);
		blank(kept, item.start, item.end);
	}
	if(declared) addRequired(*declared, forms.includes);
	return kept;
}

} // namespace

bool hasProgram(const json& document) { return document.is_object() && document.contains("program"); }

void checkProgramShape(const json& section) {
	if(!section.is_object()) expect::fail("program", "expected an object: file -> {definition -> its text}");
	std::size_t total = 0;
	for(const auto& [file, entries] : section.items()) {
		if(file.empty() || file.size() > maxEntryNameBytes) expect::fail("program", "a file's name is 1 to 1024 bytes");
		const std::string place = "program." + file;
		if(!entries.is_object()) expect::fail(place, "expected an object: definition -> its text");
		total += entries.size();
		if(total > maxProgramEntries)
			expect::fail("program", "more than " + std::to_string(maxProgramEntries) + " definitions");
		for(const auto& [name, text] : entries.items()) {
			if(name.empty() || name.size() > maxEntryNameBytes)
				expect::fail(place, "a definition's address is 1 to 1024 bytes");
			if(!text.is_string()) expect::fail(std::format("{}.{}", place, name), "expected the definition's text");
			if(text.get_ref<const std::string&>().size() > maxEntryBytes)
				expect::fail(std::format("{}.{}", place, name), "a definition's text is at most 1 MiB");
		}
	}
}

namespace {

/// @brief How many definitions' places are kept, about 4 MB at most: ten times every example's definitions together.
/// Past that, the places are forgotten at once, and an error in a definition read before says its line within it.
constexpr std::size_t keptPlaces = 1U << 16U;

/// @brief Where the definitions read from files lately start in them, so that programOf() gives a definition its
/// file's line and column back and an error in it says where it is in the file. The section holds no places: a
/// definition's place is found by a hash of its file, name and exact text, so one a revision changed starts on its
/// own line 1. Two texts that hash alike only misplace an error's line.
class EntryPlaces {
public:
	/// @brief Notes where a file's definitions start.
	/// @param entries The definitions.
	void keep(const std::vector<Entry>& entries) {
		const std::scoped_lock lock(mutex_);
		for(const Entry& entry : entries) {
			if(places_.size() >= keptPlaces) places_.clear();
			places_.insert_or_assign(keyOf(entry), std::pair(entry.line, entry.column));
		}
	}
	/// @brief Gives a definition its place, if one was noted for it.
	/// @param entry The definition, its file, name and text set.
	void place(Entry& entry) {
		const std::scoped_lock lock(mutex_);
		const auto found = places_.find(keyOf(entry));
		if(found != places_.end()) std::tie(entry.line, entry.column) = found->second;
	}

private:
	/// @brief A definition's key. @param entry It. @return The hash of its file, name and text.
	static std::size_t keyOf(const Entry& entry) {
		const std::hash<std::string_view> hash;
		std::size_t key = hash(entry.file);
		for(const std::string_view part : {std::string_view(entry.name), std::string_view(entry.text)})
			key ^= hash(part) + 0x9e3779b97f4a7c15U + (key << 6U) + (key >> 2U);
		return key;
	}
	std::mutex mutex_;                                                            ///< Files are read on any thread.
	std::unordered_map<std::size_t, std::pair<std::size_t, std::size_t>> places_; ///< Line and column, by key.
};

/// @brief The places of the process.
/// @return Them.
EntryPlaces& entryPlaces() {
	static EntryPlaces places;
	return places;
}

} // namespace

json sourceDocument(std::string_view text, const std::string& file, std::string_view declaration) {
	Program program; // two definitions of one name are an error, which an object's keys wouldn't say
	for(Entry& entry : splitEntries(text, file)) program.addEntryUnread(std::move(entry)); // the split read each
	entryPlaces().keep(program.entries());
	json entries = json::object();
	if(!declaration.empty()) entries[std::string(namespaceEntry)] = declaration; // first, as in the file
	for(const Entry& entry : program.entries()) entries[entry.name] = entry.text;
	return {{"format", "affrescoui-screen"}, {"version", 2}, {"program", {{file, std::move(entries)}}}};
}

namespace {

/// @brief Lisp files read, kept for the process by their exact text, file and name: an app reads its files each time it
/// opens.
constexpr std::size_t keptDocumentBytes = 64U << 20U;

/// @brief The Lisp files read lately (readDocument() is pure: the same text, file and name give the same value).
class KeptDocuments {
public:
	/// @brief Finds one. @param key Its key. @return A copy of its value, or std::nullopt.
	std::optional<json> find(const std::string& key) {
		const std::scoped_lock lock(mutex_);
		const auto found = std::ranges::find(kept_, key, &Kept::key);
		if(found == kept_.end()) return std::nullopt;
		std::rotate(kept_.begin(), found, found + 1); // the most recent first
		return kept_.front().value;
	}
	/// @brief Keeps one, letting the least recent go past keptDocumentBytes. @param key Its key. @param value Its
	/// value.
	void keep(std::string key, const json& value) {
		const std::scoped_lock lock(mutex_);
		const std::size_t bytes = key.size() * 4; // its value costs a few times its text
		if(bytes > keptDocumentBytes / 4 || std::ranges::contains(kept_, key, &Kept::key)) return;
		kept_.insert(kept_.begin(), {std::move(key), value, bytes});
		bytes_ += bytes;
		while(bytes_ > keptDocumentBytes) {
			bytes_ -= kept_.back().bytes;
			kept_.pop_back();
		}
	}

private:
	/// @brief A file read.
	struct Kept {
		std::string key;   ///< Its name, file and text.
		json value;        ///< What it read to.
		std::size_t bytes; ///< What it costs.
	};
	std::mutex mutex_;       ///< Files are read on any thread.
	std::vector<Kept> kept_; ///< The most recent first: an app has tens of files.
	std::size_t bytes_ = 0;  ///< What they cost.
};

/// @brief readDocument() of a Lisp file, not kept.
/// @param text The text.
/// @param file The file.
/// @param name What a program calls it.
/// @return The value.
json readLispDocument(std::string_view text, const std::filesystem::path& file, const std::string& name);

} // namespace

json readDocument(std::string_view text, const std::filesystem::path& file, const std::string& name) {
	if(notation::notationOf(file) != notation::Notation::Lisp) return notation::readDocument(text, file);
	static KeptDocuments kept;
	std::string key = name;
	key.append(1, '\0').append(file.generic_string()).append(1, '\0').append(text);
	if(std::optional<json> found = kept.find(key)) return std::move(*found);
	json value = readLispDocument(text, file, name);
	kept.keep(std::move(key), value);
	return value;
}

namespace {

json readLispDocument(std::string_view text, const std::filesystem::path& file, const std::string& name) {
	// By tokens first: a data file's one form is then read once, by the notation's reader
	const std::optional<bool> byTokens = isProgramByTokens(text);
	bool program = byTokens.value_or(false);
	if(!byTokens) try {
			program = isProgram(text);
			// NOLINTNEXTLINE(bugprone-empty-catch): the notation's reader says what is wrong, naming the file
		} catch(const LispError&) {
		}
	if(program) {
		const std::string named = name.empty() ? file.filename().generic_string() : name;
		FileForms forms;
		const bool taken = text.contains("include") || startsWithNamespace(text);
		// The forms are taken out first: an argument beside the call that fills forms.declaration may be read before it
		const std::string kept = taken ? withoutFileForms(text, named, forms) : std::string(text);
		json document = sourceDocument(kept, named, forms.declaration);
		if(!forms.includes.empty()) document["include"] = std::move(forms.includes);
		return document;
	}
	bool runs = false;
	try {
		runs = byTokens ? firstUnquote(text).has_value() : needsRunning(text).has_value();
		// NOLINTNEXTLINE(bugprone-empty-catch): the notation's reader says what is wrong, naming the file
	} catch(const DocumentError&) {
	}
	return runs ? buildText(text, file.generic_string()) : notation::readDocument(text, file);
}

} // namespace

std::string jsonText(std::string_view text, const std::filesystem::path& file) {
	if(notation::notationOf(file) != notation::Notation::Lisp) return std::string(text);
	return readDocument(text, file).dump();
}

Program programOf(const json& section, const json& authors) {
	checkProgramShape(section);
	Program program;
	for(const auto& [file, entries] : section.items())
		for(const auto& [name, text] : entries.items()) {
			if(name == namespaceEntry) { // the file's ns form, which the loader read with it
				program.declareNamespace(file, text.get<std::string>());
				continue;
			}
			Entry entry;
			entry.file = file;
			entry.name = name;
			entry.text = text.get<std::string>();
			entryPlaces().place(entry); // where it is in its file, if it was read from one
			if(const json* of = authors.is_object() && authors.contains(file) ? &authors[file] : nullptr;
			   of && of->is_object() && of->contains(name) && (*of)[name].is_string())
				entry.author = (*of)[name].get<std::string>();
			program.addEntryUnread(std::move(entry)); // load() and build() read it, and refuse what addEntry() would
		}
	return program;
}

namespace {

/// @brief Tells whether a section holds files a feature brought (effectiveProgram()).
/// @param section The section.
/// @return Whether it does.
bool holdsFeatureFiles(const json& section) {
	if(!section.is_object()) return false;
	return std::ranges::any_of(section.items(), [](const auto& file) { return file.key().starts_with(featuresPrefix); });
}

/// @brief Whether a feature's record is enabled and provides a program.
/// @param record The record, an object.
/// @return true if so.
bool providesProgram(const json& record) {
	const auto enabled = record.find("enabled");
	const auto provides = record.find("provides");
	if(enabled == record.end() || *enabled != true || provides == record.end() || !provides->is_object()) return false;
	const auto program = provides->find("program");
	return program != provides->end() && program->is_object();
}

/// @brief The enabled features of a "features" section that hold a program, among those named, by `order`, then by
/// name; a record of the wrong shape is left out.
/// @param records The section.
/// @param features The features to take.
/// @return `(order, name)`, sorted.
std::vector<std::pair<long long, std::string>> featureOrder(const json& records, std::span<const std::string> features) {
	std::vector<std::pair<long long, std::string>> order;
	for(const std::string& name : features) {
		const auto record = records.find(name);
		if(record == records.end() || !record->is_object() || name.empty() || name.contains('/'))
			continue;
		if(!providesProgram(*record)) continue;
		const auto rank = record->find("order");
		order.emplace_back(rank != record->end() && rank->is_number_integer() ? rank->get<long long>() : 0LL, name);
	}
	std::ranges::sort(order);
	order.erase(std::ranges::unique(order).begin(), order.end());
	return order;
}

} // namespace

std::shared_ptr<const BuiltProgram> builtProgram(const json& section) {
	thread_local std::vector<std::pair<json, std::shared_ptr<const BuiltProgram>>> kept;
	const auto found = std::ranges::find_if(kept, [&](const auto& build) { return build.first == section; });
	if(found != kept.end()) {
		std::rotate(kept.begin(), found, found + 1);
		return kept.front().second;
	}
	// The latest build is most likely the version before this one, which one revision changed
	std::shared_ptr<const BuiltProgram> built =
	    buildSection(section, kept.empty() ? nullptr : kept.front().second.get());
	++buildsMade();
	if(holdsFeatureFiles(section)) keepFeatureBuilds();
	if(kept.size() >= keptLimit()) kept.pop_back();
	kept.emplace(kept.begin(), section, built);
	return built;
}

std::size_t programBuilds() noexcept { return buildsMade(); }

void keepFeatureBuilds() noexcept { keptLimit() = keptFeatureBuilds; }

std::string featureFiles(std::string_view name) { return std::string(featuresPrefix) + std::string(name) + "/"; }

std::string featureOfFile(std::string_view file) {
	if(!file.starts_with(featuresPrefix)) return {};
	const std::string_view rest = file.substr(featuresPrefix.size());
	const std::size_t slash = rest.find('/');
	return slash == std::string_view::npos || slash == 0 ? std::string() : std::string(rest.substr(0, slash));
}

json effectiveProgram(const json& document) {
	std::vector<std::string> all;
	if(const auto features = document.is_object() ? document.find("features") : json::const_iterator();
	   document.is_object() && features != document.end() && features->is_object())
		for(const auto& [name, record] : features->items()) all.push_back(name);
	return effectiveProgram(document, all);
}

json effectiveProgram(const json& document, std::span<const std::string> features) {
	if(!document.is_object()) return nullptr;
	const auto own = document.find("program");
	if(own == document.end()) return nullptr;
	json program = *own;
	const auto records = document.find("features");
	if(!program.is_object() || records == document.end() || !records->is_object()) return program;
	for(const auto& [order, name] : featureOrder(*records, features))
		for(const auto& [file, entries] : records->at(name).at("provides").at("program").items())
			if(entries.is_object()) program[featureFiles(name) + file] = entries;
	return program;
}

json buildDocument(const json& source) {
	const json& section = source.at("program");
	const std::shared_ptr<const BuiltProgram> built = builtProgram(section);
	json tree = built->tree;
	for(const std::string_view key : unbuildable)
		if(tree.contains(key))
			throw problemIn("", "a program can't build \"" + std::string(key) + "\": " +
			                        (key == "include" ? "a data file or an app lists a program's files"
			                                          : "a revision or a file brings it"));
	for(const auto& [key, value] : source.items())
		if(key != "program") mergeWritten(tree, key, value, built->defaulted);
	tree["program"] = section;
	return tree;
}

} // namespace affresco::lisp
