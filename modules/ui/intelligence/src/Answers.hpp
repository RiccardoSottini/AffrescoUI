#pragma once

/// @file
/// Reading a model's answer as the in-process agent does (Agent.cpp): the text without its reasoning, the JSON
/// object of a model without tools found in it (bounded), whether a failure is the server refusing tools, and a
/// text cut to a size. Pure functions of untrusted text, on any thread.

#include "affresco/intelligence/Providers.hpp"

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace affresco::intelligence {

/// A text cut to a size, on a character boundary, saying it was cut.
/// @param text The text.
/// @param size The most bytes.
/// @return It.
[[nodiscard]] std::string cut(std::string text, std::size_t size);

/// The start of a text, at most a size, on a character boundary: nothing says it was cut.
/// @param text The text (UTF-8).
/// @param size The most bytes.
/// @return It.
[[nodiscard]] std::string prefixOf(std::string text, std::size_t size);

/// The most bytes of a model's answer searched for its JSON object.
inline constexpr std::size_t maxAnswerScan = std::size_t{256} * 1024;

/// The most places ("{") an answer's JSON object is looked for from.
inline constexpr int maxObjectStarts = 16;

/// A model's answer without its reasoning: the think blocks some local models write first (one left open runs to the
/// end). A block is `<think>...</think>`.
/// @param text The answer.
/// @return It.
[[nodiscard]] std::string withoutThinking(std::string text);

/// Where the JSON object that opens at a "{" closes: its braces counted outside its strings.
/// @param text The text.
/// @param open Where it opens.
/// @return Where its "}" is, or npos if it doesn't close.
[[nodiscard]] std::size_t objectEnd(std::string_view text, std::size_t open);

/// Whether an object is an answer of the JSON protocol: it has one of the protocol's keys.
/// @param said The object.
/// @return Whether it is.
[[nodiscard]] bool protocolAnswer(const affresco::json& said);

/// The JSON object in a model's answer: the whole answer, else the inside of its first code fence, else the
/// first object of the protocol found in its text (protocolAnswer(), so never a part of a broken answer). Local
/// models wrap their answer in a fence, write text around it or reason first (withoutThinking()); the search in the
/// text is bounded (maxAnswerScan, maxObjectStarts).
/// @param answer The answer.
/// @return It, or a discarded value.
[[nodiscard]] affresco::json firstObject(const std::string& answer);

/// Whether a failure is the server refusing tools: a 4xx (or the 500 some servers give) whose body speaks of
/// tools, as Ollama's "... does not support tools" and llama-server's "tools param requires --jinja flag" do. A
/// refused key (401, 403) or a rate limit (429) isn't one.
/// @param failure The failure.
/// @return Whether it is.
[[nodiscard]] bool refusesTools(const affresco::network::Failure& failure);

} // namespace affresco::intelligence
