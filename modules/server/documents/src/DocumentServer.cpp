/// @file
/// DocumentServer: documents on disk, shared with authenticated people.

#include "affresco/documents/DocumentServer.hpp"

#include <affresco/lisp/Document.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

namespace affresco::documents {

namespace {

/// What a new personal document is: a screen with nothing on it but its state.
/// @return The document.
json personalDocument() {
	return {{"format", "affrescoui-screen"},
	        {"version", 2},
	        {"state", json::object()},
	        {"root", {{"type", "panel"}, {"id", "main"}}}};
}

/// Tells whether a name may be a document's: the same characters as a person's.
/// @param name The name, without '~'.
/// @return true if it may.
bool validDocumentName(std::string_view name) noexcept { return TokenFile::validName(name); }

/// A string member of a message, or "" if it has none or it isn't a string.
/// @param message The message.
/// @param key The member.
/// @return The value.
std::string text(const json& message, const char* key) {
	const auto value = message.find(key);
	return value != message.end() && value->is_string() ? value->get<std::string>() : std::string();
}

/// An error answer, the way a Session words them.
/// @param what Why.
/// @param id The message's id, echoed (null: none).
/// @return The message.
json error(const std::string& what, const json& id = nullptr) {
	return {{"type", "error"}, {"message", what}, {"id", id}};
}

/// A message's id, echoed in its answer.
/// @param message The message (an object).
/// @return Its "id", or null if it has none.
json idOf(const json& message) { return message.contains("id") ? message["id"] : json(nullptr); }

/// Whether an author can name a folder under "people": each "/" segment a name the token file allows, so
/// never "..", empty or a path of its own.
/// @param author The author.
/// @return true if it can.
bool validAuthor(std::string_view author) noexcept {
	for(;;) {
		const std::size_t slash = author.find('/');
		if(!TokenFile::validName(author.substr(0, slash))) return false;
		if(slash == std::string_view::npos) return true;
		author.remove_prefix(slash + 1);
	}
}

/// Whether a message type is the server's own rather than its document Session's.
/// @param type The type.
bool isServerMessage(const std::string& type) {
	return type == "open" || type == "presence" || type == "getPresence" || type == "lease" || type == "release";
}

/// The document as revisions address it: its live state as "state".
/// @param repository The repository.
/// @return The view.
json view(const vcs::Repository& repository) {
	json document = repository.document();
	document["state"] = repository.state();
	return document;
}

/// Makes a person's folder and their document in it, unless they are there already.
/// @param directory Their folder.
/// @param file The document.
/// @return Whether both are there; false if the disk refuses (e.g. the folder's path is a file).
bool makePersonal(const std::filesystem::path& directory, const std::filesystem::path& file) {
	std::error_code failed;
	if(std::filesystem::create_directories(directory, failed)) { // nobody else of this machine reads it
		std::error_code ignored;
		std::filesystem::permissions(directory, std::filesystem::perms::owner_all,
		                             std::filesystem::perm_options::replace, ignored);
	}
	const bool exists = !failed && std::filesystem::exists(file, failed);
	if(failed) return false;
	if(!exists) std::ofstream(file) << personalDocument().dump(1, '\t') << '\n';
	return true;
}

} // namespace

DocumentServer::DocumentServer(Executor& executor, std::filesystem::path folder,
                               const std::shared_ptr<TokenFile>& tokens, std::string_view address,
                               net::PeerServerOptions options)
    : DocumentServer(
          executor, std::move(folder), tokens,
          [tokens] { return tokens ? tokens->people() : std::vector<std::string>(); }, address, std::move(options)) {}

DocumentServer::DocumentServer(Executor& executor, std::filesystem::path folder,
                               std::shared_ptr<net::TokenVerifier> verifier,
                               std::function<std::vector<std::string>()> people, std::string_view address,
                               net::PeerServerOptions options)
    : executor_(executor), folder_(std::move(folder)), people_(std::move(people)) {
	if(!verifier || !people_) throw std::runtime_error("the document server needs a token verifier");
	loadDocuments();
	listener_ = std::make_unique<net::PeerServer>(
	    executor_, address, std::move(verifier),
	    [this, alive = alive_](std::unique_ptr<Channel> socket, std::string author) {
		    if(*alive) adopt(std::move(socket), std::move(author));
	    },
	    std::move(options));
}

DocumentServer::~DocumentServer() {
	*alive_ = false;
	listener_.reset();
	peers_.clear(); // before the documents their sessions use
}

std::vector<std::string> DocumentServer::documents() const {
	std::vector<std::string> names;
	for(const auto& [key, document] : documents_)
		if(!key.starts_with('~')) names.push_back(key);
	return names;
}

void DocumentServer::loadDocuments() {
	const std::filesystem::path directory = folder_ / "documents";
	std::filesystem::create_directories(directory);
	for(const std::string_view ending : {".screen.lisp", ".screen.json"}) // the Lisp one of two
		for(const auto& entry : std::filesystem::directory_iterator(directory)) {
			const std::string file = entry.path().filename().string();
			if(!entry.is_regular_file() || !file.ends_with(ending)) continue;
			const std::string name = file.substr(0, file.size() - ending.size());
			if(!validDocumentName(name) || documents_.contains(name) || documents_.size() >= maxDocuments) continue;
			load(name, entry.path(), folder_ / "history" / name);
		}
}

DocumentServer::Document& DocumentServer::load(const std::string& key, const std::filesystem::path& file,
                                               const std::filesystem::path& history) {
	std::ifstream input(file);
	if(!input) throw std::runtime_error("can't read " + file.string());
	const std::string text{std::istreambuf_iterator<char>(input), {}};
	// What the server keeps itself is JSON, as a history is; what a person puts there is Lisp
	json content = notation::notationOf(file) == notation::Notation::Lisp ? lisp::readDocument(text, file)
	                                                                      : json::parse(text);
	auto document = std::make_unique<Document>(rules_, people_);
	document->repository = std::make_unique<vcs::Repository>(document->rules, std::move(content));
	const vcs::Repository::OpenedHistory opened = document->repository->openHistory(history);
	if(!opened.memoryOnly.empty())
		throw std::runtime_error(key + ": the history can't be written: " + opened.memoryOnly);
	return *documents_.emplace(key, std::move(document)).first->second;
}

void DocumentServer::adopt(std::unique_ptr<Channel> socket, std::string author) {
	auto owned = std::make_unique<Peer>(Peer{nextPeer_++, std::move(author), std::move(socket),
	                                         channel::TokenBucket(20.0, 40.0, channel::TokenBucket::Clock::now()),
	                                         nullptr, nullptr, nullptr});
	Peer& peer = *owned;
	peers_.push_back(std::move(owned));
	peer.socket->onMessage.connect([this, &peer](const std::string& line) { handle(peer, line); });
	peer.socket->onClosed.connect([this, peer = &peer] {
		executor_.post([this, peer, alive = alive_] {
			if(*alive) remove(peer);
		});
	});
	peer.socket->send(json{{"type", "documents"}, {"documents", documents()}, {"author", peer.author}}.dump());
}

void DocumentServer::handle(Peer& peer, const std::string& line) {
	try {
		answer(peer, line);
	} catch(...) { // a peer's message never ends the server, whatever the disk or a document does
		peer.socket->send(error("the server couldn't handle that message").dump());
	}
}

void DocumentServer::answer(Peer& peer, const std::string& line) {
	if(line.size() > maxServerMessageBytes) return forward(peer, line); // a revision: the Session holds it to its limits
	const json message = json::parse(line, nullptr, false);
	const std::string type = message.is_object() ? text(message, "type") : std::string();
	if(!isServerMessage(type)) return forward(peer, line);
	const json id = idOf(message);
	if(!peer.rate.take(channel::TokenBucket::Clock::now())) {
		peer.socket->send(error("too many messages: at most 20 a second", id).dump());
		return;
	}
	if(type == "open") open(peer, message);
	else if(!peer.document) peer.socket->send(error("open a document first", id).dump());
	else handleServerMessage(peer, message, type);
}

void DocumentServer::forward(Peer& peer, const std::string& line) {
	if(peer.session) peer.inner->onMessage(line);
	else peer.socket->send(error("open a document first").dump());
}

void DocumentServer::handleServerMessage(Peer& peer, const json& message, const std::string& type) {
	Document& document = *peer.document;
	if(type == "getPresence") {
		peer.socket->send(state(document, "presence").dump());
		peer.socket->send(state(document, "leases").dump());
	} else if(type == "presence") {
		if(!document.presence.set(peer.id, text(message, "where"), text(message, "doing")))
			peer.socket->send(error(R"("where" is at most 256 bytes, "doing" at most 64)").dump());
		else broadcast(document, "presence");
	} else lease(peer, message, type);
}

void DocumentServer::open(Peer& peer, const json& message) {
	const json id = idOf(message);
	if(peer.document) {
		peer.socket->send(error("a connection opens one document; connect again for another", id).dump());
		return;
	}
	Document* document = find(text(message, "document"), peer.author);
	if(!document) {
		peer.socket->send(error("no document is called '" + text(message, "document") + "'", id).dump());
		return;
	}
	if(!document->presence.join(peer.id, peer.author)) {
		peer.socket->send(error("too many people on this document", id).dump());
		return;
	}
	peer.document = document;
	peer.inner = std::make_unique<Inner>(*peer.socket);
	peer.session = std::make_unique<channel::Session>(*peer.inner, *document->repository, peer.author);
	broadcast(*document, "presence");
	peer.socket->send(state(*document, "leases").dump());
}

DocumentServer::Document* DocumentServer::find(const std::string& name, const std::string& author) {
	const bool personal = name.starts_with('~');
	const std::string bare = personal ? name.substr(1) : name;
	if(!validDocumentName(bare)) return nullptr;
	const std::string key = personal ? "~" + author + "/" + bare : bare; // a person reaches only their own
	if(const auto found = documents_.find(key); found != documents_.end()) return found->second.get();
	if(!personal || documents_.size() >= maxDocuments || !validAuthor(author)) return nullptr;
	// One person can't fill the server's documents with their own: theirs are the keys under "~<person>/".
	const std::string mine = "~" + author.substr(0, author.find('/')) + "/";
	if(std::ranges::count_if(documents_, [&](const auto& entry) { return entry.first.starts_with(mine); }) >=
	   static_cast<std::ptrdiff_t>(maxPersonalDocuments))
		return nullptr;
	const std::filesystem::path directory = folder_ / "people" / author;
	const std::filesystem::path file = directory / (bare + ".screen.json");
	try {
		if(!makePersonal(directory, file)) return nullptr;
		return &load(key, file, directory / (bare + ".history"));
	} catch(const std::exception&) {
		return nullptr;
	}
}

void DocumentServer::lease(Peer& peer, const json& message, const std::string& type) {
	Document& document = *peer.document;
	const json id = idOf(message);
	const std::string target = text(message, "target");
	const std::string holder = std::string(peer.author.substr(0, peer.author.find('/')));
	if(type == "release") {
		const bool released = document.leases.release(target, holder);
		peer.socket->send(released ? json{{"type", "released"}, {"target", target}, {"id", id}}.dump()
		                           : error("you hold no lease on " + target, id).dump());
		if(released) broadcast(document, "leases");
		return;
	}
	const auto seconds = message.contains("seconds") && message["seconds"].is_number_integer()
	                         ? message["seconds"].get<std::int64_t>()
	                         : std::int64_t{300};
	auto result = document.leases.acquire(view(*document.repository), target, holder, peer.id,
	                                      std::chrono::seconds{std::clamp<std::int64_t>(seconds, 0, 86400)},
	                                      vcs::Leases::Clock::now());
	if(const auto* refused = std::get_if<std::string>(&result)) {
		peer.socket->send(json{{"type", "rejected"}, {"error", *refused}, {"target", target}, {"id", id}}.dump());
		return;
	}
	peer.socket->send(json{{"type", "leased"}, {"target", target}, {"seconds", seconds}, {"id", id}}.dump());
	broadcast(document, "leases");
}

void DocumentServer::broadcast(const Document& document, const std::string& what) {
	const std::string message = state(document, what).dump();
	for(const auto& peer : peers_)
		if(peer->document == &document) peer->socket->send(message);
}

json DocumentServer::state(const Document& document, const std::string& what) {
	if(what == "presence") return {{"type", "presence"}, {"peers", document.presence.toJson()}};
	return {{"type", "leases"}, {"leases", document.leases.toJson(vcs::Leases::Clock::now())}};
}

void DocumentServer::remove(const Peer* peer) {
	const auto found = std::ranges::find_if(peers_, [peer](const auto& p) { return p.get() == peer; });
	if(found == peers_.end()) return;
	Document* document = (*found)->document;
	const int id = (*found)->id;
	peers_.erase(found); // the session first, then its channels (Peer's member order)
	if(!document) return;
	document->presence.leave(id);
	const bool leased = document->leases.releasePeer(id) > 0;
	broadcast(*document, "presence");
	if(leased) broadcast(*document, "leases");
}

} // namespace affresco::documents
