#pragma once

/// @file
/// @brief The files a model's revision brings, as the in-process agent checks them (Agent.cpp): the assets and run
/// steps it may send, and the person's attachments as the model is told of them. Pure functions, on any thread.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <optional>
#include <string>

namespace affresco::intelligence {

/// @brief The most bytes of a text asset the model writes (an SVG, a JSON file).
inline constexpr std::size_t maxTextAsset = std::size_t{512} * 1024;

/// @brief The most assets, and run steps, in one revision.
inline constexpr std::size_t maxAssets = 8;

/// @brief Whether a list of attachments holds one of an id.
/// @param list The attachments.
/// @param id The id.
/// @return Whether it does.
[[nodiscard]] bool attachedHas(const affresco::json& list, const std::string& id);

/// @brief Why the model's assets and run steps can't be sent, if they can't: lists of objects, at most maxAssets
/// each; an asset named, written as text (at most maxTextAsset bytes) or linking a file the person attached (in
/// this request or an earlier one), never bytes of its own. The screen checks the rest (names, types, the steps).
/// @param input The model's revision.
/// @param attached The attachments the person gave.
/// @return The reason, or nullopt.
[[nodiscard]] std::optional<std::string> assetProblem(const affresco::json& input, const affresco::json& attached);

/// @brief The attachments of a request, as the model is told of them: what it can know of each file (never its
/// bytes or where it is), at most ProviderAgent::maxAttachments.
/// @param in The request's "attachments".
/// @return [{ id, name, type, size, duration?, width?, height? }].
[[nodiscard]] affresco::json attachmentsOf(const affresco::json& in);

/// @brief Attachments as lines for the model.
/// @param list The attachments.
/// @return One line each.
[[nodiscard]] std::string attachmentLines(const affresco::json& list);

} // namespace affresco::intelligence
