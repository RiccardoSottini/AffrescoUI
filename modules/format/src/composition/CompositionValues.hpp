#pragma once

/// @file
/// @brief What composition reads and rewrites of a document's values (Composition.cpp): the exports a feature's parts
/// name as `app.<name>`, the imports they use, the ids and contribution points of a tree, the same value whatever the
/// order of its keys, and what each feature's program built, kept while it doesn't change.

#include "FeaturePrograms.hpp"

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format::composing {

/// @brief Escapes a key for a JSON Pointer (RFC 6901).
/// @param key The key.
/// @return It, with '~' as "~0" and '/' as "~1".
[[nodiscard]] std::string pointerKey(std::string_view key);

/// @brief The expression inside "{{...}}".
/// @param value "{{ expr }}".
/// @return "expr", or std::nullopt if the text isn't exactly one expression.
[[nodiscard]] std::optional<std::string> soleExpression(const std::string& value);

/// @brief Replaces `app.<name>` with the exports' expressions in every text of a value: `(expr)` inside "{{...}}",
/// the bare expression in a path ("in": "app.workspace.files").
/// @param value The value, changed in place.
/// @param exports The exports, longest names first.
/// @param room How many bytes the replacements may still add, lowered by what they add.
/// @param depth How deep the walk is, bounded by maxNesting.
/// @return false if the replacements would add more than `room` (the value is then partly replaced).
[[nodiscard]] bool replaceExports(json& value, const std::vector<std::pair<std::string, std::string>>& exports,
                                  std::size_t& room, int depth = 0);

/// @brief Gives every `"use": "<alias>.<component>"` in a value the feature's name instead of the alias.
/// @param value The value, changed in place.
/// @param aliases Alias to feature.
/// @param depth How deep the walk is, bounded by maxNesting.
void resolveImports(json& value, const std::map<std::string, std::string, std::less<>>& aliases, int depth = 0);

/// @brief Collects the ids in a node tree.
/// @param node The node.
/// @param ids Receives them.
/// @param depth How deep the walk is, bounded by maxNesting.
void idsIn(const json& node, std::vector<std::string>& ids, int depth = 0);

/// @brief Collects the contribution points of a node tree.
/// @param node The node.
/// @param pointer Its JSON Pointer.
/// @param points Receives point name to node pointer.
/// @param problems Receives a point declared twice.
/// @param depth How deep the walk is, bounded by maxNesting.
void pointsIn(const json& node, const std::string& pointer, std::map<std::string, std::string, std::less<>>& points,
              std::vector<std::string>& problems, int depth = 0);

/// @brief Removes "point" from every node of a tree: it is only composition's to read.
/// @param node The node.
/// @param depth How deep the walk is, bounded by maxNesting.
void dropPoints(json& node, int depth = 0);

/// @brief Tells whether an object has a key starting with a prefix.
/// @param object The object (or anything else, which has none).
/// @param prefix The prefix.
/// @return The first such key, or std::nullopt.
[[nodiscard]] std::optional<std::string> keyStartingWith(const json& object, const std::string& prefix);

/// @brief Tells whether two values are the same, whatever the order of their keys.
/// @param a One.
/// @param b The other.
/// @return true if they are.
[[nodiscard]] bool sameValue(const json& a, const json& b);

/// @brief What a feature's program built, kept for the next composition: a revision recomposes the screen, and each
/// feature's program builds once while it doesn't change.
/// @param feature The feature.
/// @param provides Its record's `provides`, with a `program`.
/// @return What its build gave.
[[nodiscard]] const BuiltFeature& cachedBuild(const std::string& feature, const json& provides);

} // namespace affresco::format::composing
