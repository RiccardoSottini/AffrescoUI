/// @file
/// A connection to PostgreSQL (Connection.hpp).

#include "Connection.hpp"

#include "Cursor.hpp"
#include "PostgresWords.hpp"

#include <affresco/core/Sha256.hpp>
#include <affresco/data/Model.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <poll.h>
#endif

namespace affresco::postgres {

namespace {

constexpr std::size_t maxPlans = 256;            ///< Statements kept prepared.
constexpr int oldest = 150000;                   ///< The oldest release that is spoken to: 15.
constexpr std::chrono::milliseconds again{1000}; ///< How long after a refusal it tries again.

/// Nothing given.
Given nothing() { return {nullptr, &PQclear}; }

/// Waits until a socket has something to read. @param socket It. @param most The longest wait, in ms.
void listen(int socket, std::int64_t most) {
	const int wait = static_cast<int>(std::clamp<std::int64_t>(most, 0, 60'000));
#ifdef _WIN32
	WSAPOLLFD asked{.fd = static_cast<SOCKET>(socket), .events = POLLIN, .revents = 0};
	(void)WSAPoll(&asked, 1, wait);
#else
	pollfd asked{.fd = socket, .events = POLLIN, .revents = 0};
	(void)poll(&asked, 1, wait); // a signal ends it early, which is allowed
#endif
}

/// What kind of refusal an error of the database's is. @param state Its SQLSTATE. @return DataError's code.
const char* codeOf(std::string_view state) {
	if(state == "23505") return "unique";
	if(state == "22P05" || state == "22021" || state == "22P02" || state == "22003") return "invalid";
	if(state.starts_with("54") || state.starts_with("53")) return "limit";
	return "io";
}

/// Whether what was given is no failure. @param given It. @return true if so.
bool isGood(const PGresult* given) {
	const ExecStatusType status = PQresultStatus(given);
	return status == PGRES_COMMAND_OK || status == PGRES_TUPLES_OK || status == PGRES_EMPTY_QUERY;
}

} // namespace

Connection::Connection(const Options& options)
    : settings_(settingsOf(options)), schema_(options.schema), channel_("affresco_" + options.schema),
      connection_(nullptr, &PQfinish) {
	connect();
	checkPlace();
}

void Connection::connect() {
	const auto now = std::chrono::steady_clock::now();
	if(refused_ && now - *refused_ < again) throw data::DataError("io", "data: the store can't be reached");
	std::vector<const char*> names;
	std::vector<const char*> values;
	for(const auto& [name, value] : settings_.told) {
		names.push_back(name.c_str());
		values.push_back(value.c_str());
	}
	names.push_back(nullptr);
	values.push_back(nullptr);
	connection_.reset(PQconnectdbParams(names.data(), values.data(), 0));
	if(PQstatus(connection_.get()) != CONNECTION_OK) {
		refused_ = std::chrono::steady_clock::now();
		const std::string why = connection_ ? PQerrorMessage(connection_.get()) : "out of memory";
		throw data::DataError("io", "data: the store can't be reached: " + why.substr(0, why.find('\n')));
	}
	PQsetNoticeProcessor(connection_.get(), [](void*, const char*) {}, nullptr);
	if(settings_.encrypted && !PQsslInUse(connection_.get()))
		throw data::DataError("io", "data: the connection to the store isn't encrypted");
	refused_.reset();
	++epoch_;
}

void Connection::checkPlace() const {
	const PGconn* const connection = connection_.get();
	const char* const encoding = PQparameterStatus(connection, "server_encoding");
	if(PQserverVersion(connection) < oldest) throw data::DataError("io", "data: the store is older than PostgreSQL 15");
	if(!encoding || std::strcmp(encoding, "UTF8") != 0)
		throw data::DataError("io", "data: the store's database isn't in UTF-8");
	const Given there = simply(std::format("SELECT to_regnamespace('{}') IS NOT NULL", schema_).c_str());
	if(std::strcmp(PQgetvalue(there.get(), 0, 0), "t") == 0) return;
	(void)simply(std::format("CREATE SCHEMA IF NOT EXISTS {}", schema_).c_str());
}

void Connection::reconnect() {
	PGconn* const connection = connection_.get();
	// What the database closed while nobody asked shows only when it is read
	if(connection && PQstatus(connection) == CONNECTION_OK && PQconsumeInput(connection) == 1 &&
	   PQstatus(connection) == CONNECTION_OK)
		return;
	if(!isFresh()) throw data::DataError("io", "data: the connection to the store was lost: nothing was written");
	connect();
}

void Connection::failed(const PGresult* given) {
	const char* const state = given ? PQresultErrorField(given, PG_DIAG_SQLSTATE) : nullptr;
	const char* const message = given ? PQresultErrorField(given, PG_DIAG_MESSAGE_PRIMARY) : nullptr;
	const std::string_view said = message ? message : "the connection to the store was lost";
	throw data::DataError(codeOf(state ? state : ""),
	                      "data: " + std::string(said) + (state ? " (" + std::string(state) + ")" : std::string()));
}

Given Connection::simply(const char* text) const {
	Given given(PQexec(connection_.get(), text), &PQclear);
	if(!isGood(given.get())) failed(given.get());
	return given;
}

/* Tables */

// Each text of tables is run once for a schema, whoever comes first, and every other start only looks: an ALTER would
// wait for whoever reads the table, and have all others wait behind it.
void Connection::run(const char* text) {
	if(!makesTables(text)) {
		const std::string statement(text);
		(void)send(nullptr, {});
		(void)simply(statement.c_str());
		sent_ = sent_ || depth_ > 0;
		return;
	}
	reconnect();
	if(depth_ > 0) throw data::DataError("io", "data: tables aren't made inside a transaction");
	const std::string hash = sha256::hex(text);
	const std::string isMade = std::format("SELECT 1 FROM affresco_made WHERE hash = '{}'", hash);
	const Given known = simply("SELECT to_regclass('affresco_made') IS NOT NULL");
	if(std::strcmp(PQgetvalue(known.get(), 0, 0), "t") == 0 && PQntuples(simply(isMade.c_str()).get()) > 0) return;
	try {
		// One process makes them: the others wait here, then find them made
		(void)simply(
		    std::format("BEGIN; SELECT pg_advisory_xact_lock(hashtext('affresco tables {}'))", schema_).c_str());
		(void)simply("CREATE TABLE IF NOT EXISTS affresco_made(hash text PRIMARY KEY, made timestamptz DEFAULT now())");
		if(PQntuples(simply(isMade.c_str()).get()) == 0) {
			(void)simply(tablesOf(text).c_str());
			(void)simply(std::format("INSERT INTO affresco_made(hash) VALUES('{}')", hash).c_str());
		}
		(void)simply("COMMIT");
	} catch(...) {
		const Given undone(PQexec(connection_.get(), "ROLLBACK"), &PQclear);
		throw;
	}
}

/* Statements */

std::unique_ptr<data::sql::Cursor> Connection::prepare(std::string_view text) {
	if(const auto known = plans_.find(text); known != plans_.end())
		return std::make_unique<Cursor>(*this, known->second);
	if(plans_.size() >= maxPlans) plans_.clear(); // ready() has the database forget them
	auto plan = std::make_shared<Plan>();
	plan->text = numbered(text);
	plan->reads = plan->text.starts_with("SELECT");
	plans_.emplace(text, plan);
	return std::make_unique<Cursor>(*this, std::move(plan));
}

void Connection::ready(Plan& plan) {
	reconnect();
	if(plan.epoch == epoch_) return;
	// A part that was undone has to be before the database hears of anything else
	if(PQtransactionStatus(connection_.get()) == PQTRANS_INERROR) (void)send(nullptr, {});
	if(named_ > 0 && named_ % maxPlans == 0 && depth_ == 0) {
		(void)simply("DEALLOCATE ALL");
		++epoch_;
	}
	plan.name = std::format("s{}", ++named_);
	const Given prepared(PQprepare(connection_.get(), plan.name.c_str(), plan.text.c_str(), 0, nullptr), &PQclear);
	if(!isGood(prepared.get())) failed(prepared.get());
	const Given described(PQdescribePrepared(connection_.get(), plan.name.c_str()), &PQclear);
	if(!isGood(described.get())) failed(described.get());
	plan.types.clear();
	for(int i = 0; i < PQnparams(described.get()); ++i) plan.types.push_back(PQparamtype(described.get(), i));
	plan.epoch = epoch_;
}

Given Connection::ask(Plan& plan, const std::vector<std::optional<std::string>>& values) {
	const bool fresh = isFresh() && (depth_ > 0 || plan.reads); // nothing would be done twice
	try {
		return send(&plan, values);
	} catch(const data::DataError&) {
		if(!fresh || PQstatus(connection_.get()) == CONNECTION_OK) throw;
	}
	ready(plan); // the connection was lost while nobody asked
	return send(&plan, values);
}

Given Connection::read() const {
	Given given(PQgetResult(connection_.get()), &PQclear);
	if(const Given end(PQgetResult(connection_.get()), &PQclear); end) { // one statement gives one result, then none
		while(Given(PQgetResult(connection_.get()), &PQclear)) {
		}
	}
	return given;
}

bool Connection::write(const Plan* plan, const std::vector<std::optional<std::string>>& values) const {
	PGconn* const connection = connection_.get();
	std::vector<const char*> texts;
	texts.reserve(values.size());
	for(const std::optional<std::string>& value : values) texts.push_back(value ? value->c_str() : nullptr);
	if(PQenterPipelineMode(connection) != 1) return false;
	for(const std::string& before : waiting_)
		if(PQsendQueryParams(connection, before.c_str(), 0, nullptr, nullptr, nullptr, nullptr, 0) != 1) return false;
	if(plan && PQsendQueryPrepared(connection, plan->name.c_str(), static_cast<int>(texts.size()), texts.data(),
	                               nullptr, nullptr, 0) != 1)
		return false;
	return PQpipelineSync(connection) == 1;
}

Given Connection::readAll(std::size_t count, Given& bad) const {
	Given last = nothing();
	for(std::size_t i = 0; i < count; ++i) {
		last = read();
		if(!bad && !isGood(last.get()) && PQresultStatus(last.get()) != PGRES_PIPELINE_ABORTED) bad = std::move(last);
	}
	while(PQstatus(connection_.get()) == CONNECTION_OK) { // the end of the message
		const Given end(PQgetResult(connection_.get()), &PQclear);
		if(!end || PQresultStatus(end.get()) == PGRES_PIPELINE_SYNC) break;
	}
	return last;
}

namespace {

/// Adds the time it is there to a sum.
class Waiting {
public:
	/// Begins. @param sum What it is added to, in microseconds.
	explicit Waiting(std::int64_t& sum) : sum_(sum) {}
	~Waiting() {
		const auto took = std::chrono::steady_clock::now() - from_;
		sum_ += std::chrono::duration_cast<std::chrono::microseconds>(took).count();
	}
	Waiting(const Waiting&) = delete;
	Waiting& operator=(const Waiting&) = delete;
	Waiting(Waiting&&) = delete;
	Waiting& operator=(Waiting&&) = delete;

private:
	std::int64_t& sum_;                                                                   ///< See the constructor.
	const std::chrono::steady_clock::time_point from_ = std::chrono::steady_clock::now(); ///< When it began.
};

} // namespace

Given Connection::send(const Plan* plan, const std::vector<std::optional<std::string>>& values) {
	if(!plan && waiting_.empty()) return nothing();
	const Waiting counted(waited_);
	reconnect();
	if(!write(plan, values)) {
		connection_.reset(); // half a message: nothing more can be said on it
		throw data::DataError("io", "data: the connection to the store was lost");
	}
	PGconn* const connection = connection_.get();
	Given bad = nothing();
	Given last = readAll(waiting_.size() + (plan ? 1 : 0), bad);
	const bool lost = PQstatus(connection) != CONNECTION_OK || PQexitPipelineMode(connection) != 1;
	if(!lost) { // one that was lost before it answered may be asked again, with what waited
		waiting_.clear();
		sent_ = sent_ || depth_ > 0;
	}
	if(lost || bad) failed(bad.get());
	if(plan && PQresultStatus(last.get()) == PGRES_COMMAND_OK) {
		const std::string_view count = PQcmdTuples(last.get());
		changes_ = 0; // for what changes no rows it says nothing
		(void)std::from_chars(count.data(), count.data() + count.size(), changes_);
	}
	return last;
}

/* Transactions */

void Connection::begin(data::sql::Holds holds) {
	if(depth_ > 0) {
		waiting_.push_back(std::format("SAVEPOINT a{}", depth_++));
		return;
	}
	waiting_.emplace_back("BEGIN");
	tells_ = holds == data::sql::Holds::Records;
	// One row stands for the records: whoever holds it is alone in writing them, and reads what the last one wrote
	if(tells_) waiting_.emplace_back("SELECT 1 FROM meta WHERE key = 'format' FOR UPDATE");
	sent_ = false;
	depth_ = 1;
}

void Connection::commit() {
	if(depth_ > 1) {
		const std::string part = std::format("a{}", depth_ - 1);
		if(!waiting_.empty() && waiting_.back() == "SAVEPOINT " + part) waiting_.pop_back(); // nothing was asked in it
		else waiting_.push_back("RELEASE " + part);
		--depth_;
		return;
	}
	if(sent_) {
		if(tells_) waiting_.push_back("NOTIFY " + channel_);
		waiting_.emplace_back("COMMIT");
		const Given done = send(nullptr, {});
		if(std::strcmp(PQcmdStatus(done.get()), "COMMIT") != 0) // what had failed is undone, whatever is asked
			throw data::DataError("io", "data: the store kept nothing: a statement before had failed");
	}
	waiting_.clear();
	depth_ = 0;
	sent_ = false;
}

void Connection::rollback() noexcept {
	try {
		if(depth_ > 1) {
			const std::string part = std::format("a{}", --depth_);
			if(!waiting_.empty() && waiting_.back() == "SAVEPOINT " + part) {
				waiting_.pop_back();
				return;
			}
			waiting_.push_back("ROLLBACK TO " + part);
			waiting_.push_back("RELEASE " + part);
			return;
		}
		waiting_.clear();
		const bool open = connection_ && PQtransactionStatus(connection_.get()) != PQTRANS_IDLE;
		depth_ = 0;
		sent_ = false;
		if(open) (void)simply("ROLLBACK");
	} catch(...) { // the database undoes what nobody is connected to any more
		depth_ = std::max(depth_, 0);
		if(depth_ == 0) connection_.reset();
	}
}

/* Hearing of others */

void Connection::wait(std::int64_t most) {
	const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(most);
	try {
		reconnect();
		if(listens_ != epoch_) {
			(void)simply(("LISTEN " + channel_).c_str());
			listens_ = epoch_;
			return; // what was committed before it listened isn't told: look now
		}
	} catch(const data::DataError&) {
		std::this_thread::sleep_until(until);
		throw;
	}
	PGconn* const connection = connection_.get();
	bool told = false;
	const auto drain = [&] {
		while(PGnotify* const one = PQnotifies(connection)) {
			told = true;
			PQfreemem(one);
		}
	};
	drain();
	while(!told) {
		const auto left =
		    std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
		if(left <= 0) return;
		listen(PQsocket(connection), left);
		if(PQconsumeInput(connection) != 1) return; // the next wait connects again
		drain();
	}
}

} // namespace affresco::postgres
