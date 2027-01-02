#pragma once

/// @file
/// A model as a caller knew it before its migrations: they are read backwards to answer it (RFC 0009 section 10.3).

#include <affresco/core/Json.hpp>
#include <affresco/data/Migration.hpp>
#include <affresco/data/Model.hpp>

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace affresco::server {

/// The way back from a model's records to those of an older version of it.
class Older {
public:
	/// Works it out. @param model The model now. @param version The older version.
	Older(const data::Model& model, int version);

	/// The fields to read for one the older model has. @param name Its name there.
	/// @return They, by their names now; std::nullopt if a step on the way can't be undone.
	[[nodiscard]] std::optional<std::set<std::string>> needs(const std::string& name) const;
	/// A record as the older model had it. A field that can't be worked out is left out: it was never given, or a step
	/// failed on it. @param record What was read of it. @param evaluate Runs the steps' code. @return It.
	[[nodiscard]] json of(json record, const data::Evaluator& evaluate) const;

private:
	std::vector<data::MigrationStep> back_; ///< The steps, the newest first; a Drop: what no step gives back.
};

/// Runs the code of a server's migrations: the text of a form that reads `value` and `record`, in `{{}}` as the store
/// marks code. It runs on its own, with nothing of the program and nothing outside. @return What a store takes.
[[nodiscard]] data::Evaluator migrationCode();

} // namespace affresco::server
