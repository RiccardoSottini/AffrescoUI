#pragma once

/// @file
/// Where the tests keep their records: in SQLite, or, when the build has the PostgreSQL module and the environment
/// names a server (AFFRESCOUI_TEST_POSTGRES, `postgresql://user:password@127.0.0.1:5432/database`), in schemas of their
/// own there, dropped afterwards. The same tests run on both (RFC 0009 section 12.2).

#include <affresco/data/Store.hpp>
#include <affresco/data/Where.hpp>

#ifdef AFFRESCOUI_WITH_POSTGRES
#include <affresco/postgres/Postgres.hpp>
#endif

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>

namespace affresco::places {

/// The PostgreSQL the tests use. @return Its address, or "" for SQLite.
inline std::string_view postgresAddress() {
#ifdef AFFRESCOUI_WITH_POSTGRES
	const char* address = std::getenv("AFFRESCOUI_TEST_POSTGRES"); // NOLINT(concurrency-mt-unsafe): nobody sets it
	return address ? std::string_view(address) : std::string_view();
#else
	return "";
#endif
}

/// A name nothing else has, of small letters, digits and _. @param start Its start. @return It.
inline std::string placeName(const std::string& start) {
	static std::atomic<int> made = 0;
	const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
	return start + std::to_string(now) + "_" + std::to_string(++made);
}

/// Records that several stores open at once, as several processes do: a file, or a schema. Gone with it.
class Place {
public:
	/// A new, empty one.
	Place() : name_(placeName("affrescoui_test_")) {
		if(postgresAddress().empty()) std::filesystem::create_directories(folder());
	}
	Place(const Place&) = delete;
	Place& operator=(const Place&) = delete;
	/// Removes what was kept.
	~Place() { // NOLINT(bugprone-exception-escape): with no memory left, a test may as well end
		if(postgresAddress().empty()) {
			std::error_code ignored;
			std::filesystem::remove_all(folder(), ignored);
			return;
		}
#ifdef AFFRESCOUI_WITH_POSTGRES
		try {
			postgres::openPostgres(options())->run(("DROP SCHEMA IF EXISTS " + name_ + " CASCADE").c_str());
		} catch(const data::DataError& error) { // a test may leave no server to ask
			std::cerr << name_ << " is left behind: " << error.what() << '\n';
		}
#endif
	}

	/// Where it is, for a server. @return It.
	[[nodiscard]] data::Where where() const {
#ifdef AFFRESCOUI_WITH_POSTGRES
		if(!postgresAddress().empty())
			return {[options = options()] { return postgres::openPostgres(options); }, "a PostgreSQL"};
#endif
		return {folder() / "main.sqlite"};
	}
	/// Opens it, as one process does. @return A store of its own on it.
	[[nodiscard]] data::Store open() const { return where().open(); }

#ifdef AFFRESCOUI_WITH_POSTGRES
	/// How its schema is reached. @return It.
	[[nodiscard]] postgres::Options options() const {
		postgres::Options options;
		options.url = postgresAddress();
		options.schema = name_;
		return options;
	}
#endif

private:
	/// Its folder, where it is a file's. @return It.
	[[nodiscard]] std::filesystem::path folder() const { return std::filesystem::temp_directory_path() / name_; }

	std::string name_; ///< The folder's, or the schema's.
};

/// An empty store for one test: in memory, or in a schema dropped when the tests end. @return It.
inline data::Store openStore() {
	if(postgresAddress().empty()) return data::Store{{}};
	static std::deque<Place> places; // one may be open until its test ends
	return places.emplace_back().open();
}

} // namespace affresco::places
