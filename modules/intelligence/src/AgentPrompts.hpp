#pragma once

/// @file
/// @brief What the in-process agent tells a model (Agent.cpp): the rules of its system prompt, each a text sent as it
/// is, and the tools an API model may call. Constant texts and a pure function, on any thread.

#include "affresco/intelligence/Providers.hpp"

#include <vector>

namespace affresco::intelligence {

/// @brief What the agent tells every model first.
extern const char* const rules;

/// @brief How to tell using the app from changing it: the app's commands (Commands.hpp) against a revision.
extern const char* const commandRules;

/// @brief What assets and run-once steps are for, and how to draw a picture.
extern const char* const assetRules;

/// @brief How an API model works, with the tools.
extern const char* const toolRules;

/// @brief How an API model uses the app, with the tools.
extern const char* const commandToolRules;

/// @brief How a model without tools answers (claude-code, or a server that refuses tools).
extern const char* const jsonRules;

/// @brief What a program is, for a model, when the screen is one (SCREEN_FORMAT.md, "A program in the document").
extern const char* const programRules;

/// @brief How to work from what the person pointed at, when a request has picks.
extern const char* const pickRules;

/// @brief The tools an API model may call, mirroring the MCP server's (mcp/affrescoui_mcp/tools.py).
/// @return Them.
[[nodiscard]] std::vector<ToolSpec> agentTools();

} // namespace affresco::intelligence
