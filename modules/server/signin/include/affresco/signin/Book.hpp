#pragma once

/// @file
/// The grants a server knows, each with those it was handed on through (RFC 0009 section 9). The server asks it on
/// every call (server::Grants).

#include <affresco/server/Grants.hpp>
#include <affresco/signin/Vault.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace affresco::signin {

/// Signs grants, and says which chains stand. Safe to use from any thread.
class Book final : public server::Grants {
public:
	/// Opens one. @param vault Where the grants and the key are kept.
	explicit Book(std::shared_ptr<Vault> vault);

	/// Signs a grant and keeps it. @param grant It: its parent, if it names one, is in the vault. @param now The time.
	/// @throws std::runtime_error If it can't be kept.
	void keep(Grant grant, std::int64_t now);
	/// The grants from the first one to one of them, their signatures checked. @param place The last one's place.
	/// @return They; none if one is gone, isn't what was signed, or they are more than server::maxGrants.
	[[nodiscard]] std::vector<Grant> chain(const std::string& place) const;

	[[nodiscard]] std::shared_ptr<const server::Standing> standing(const std::string& grant, std::int64_t now) override;
	[[nodiscard]] bool spend(const std::string& grant) override;
	void giveBack(const std::string& grant) override;
	[[nodiscard]] std::int64_t endings() override;

private:
	/// The chain as the server judges it. @param grants chain(). @return It.
	[[nodiscard]] static server::Standing judged(const std::vector<Grant>& grants);
	/// The grants of a chain that count its runs. @param grants chain(). @return Their places, and how many runs each
	/// allows.
	[[nodiscard]] static std::vector<Count> counts(const std::vector<Grant>& grants);

	std::shared_ptr<Vault> vault_;                                         ///< Where they are kept.
	std::mutex mutex_;                                                     ///< Guards the members below.
	std::map<std::string, std::shared_ptr<const server::Standing>> stand_; ///< Those asked for, by the last's place.
	std::int64_t seen_ = 0;                                                ///< Vault::endings() when they were read.
};

} // namespace affresco::signin
