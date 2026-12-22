#pragma once

/// @file
/// What the in-process agent tells a model (Agent.cpp): the rules of its system prompt, each a text sent as it
/// is, and the tools an API model may call. Constant texts and a pure function, on any thread.

#include "affresco/intelligence/Providers.hpp"

#include <vector>

namespace affresco::intelligence {

/// What the agent tells every model first.
extern const char* const rules;

/// How to tell using the app from changing it: the app's commands (Commands.hpp) against a revision.
extern const char* const commandRules;

/// What assets and run-once steps are for, and how to draw a picture.
extern const char* const assetRules;

/// How an API model works, with the tools.
extern const char* const toolRules;

/// How an API model uses the app, with the tools.
extern const char* const commandToolRules;

/// How a model without tools answers (claude-code, or a server that refuses tools).
extern const char* const jsonRules;

/// What a program is, for a model, when the screen is one (SCREEN_FORMAT.md, "A program in the document").
extern const char* const programRules;

/// How to add a form (another shape of the app over the same state, SCREEN_FORMAT.md "Forms") to a JSON screen.
extern const char* const formRules;

/// How to add a form to a program: a `defform` definition, in place of formRules.
extern const char* const programFormRules;

/// What portals are (SCREEN_FORMAT.md, "Portals"): the person's, opened with the Toolbox's Cut out or an app's own
/// `portal` step, never by an agent, and never in what an agent reads.
extern const char* const portalRules;

/// How a part is styled (SCREEN_FORMAT.md, "Backdrop, elevation and momentum"): "translucent" as `backdrop` under a
/// see-through `color`, "a shadow" as `elevation`, and "heavier when dragged" as the drag's `momentum` and `spring`;
/// where a backdrop shows, and that these are values only, never a shader.
extern const char* const styleRules;

/// How a program writes them (`:backdrop`, `:elevation`, the drag's map), after styleRules.
extern const char* const programStyleRules;

/// What layers are (VERSION_CONTROL.md, "Layers"): the person's view of the history, which can hide an agent's
/// changes and shows its proposals as pending layers; never landed by a layer's eye, and never in what an agent reads.
extern const char* const layerRules;

/// How to work from what the person pointed at, when a request has picks.
extern const char* const pickRules;

/// How to work from what the person drew on the app, when a request has a drawing (Picks.hpp, sketchesOf()).
extern const char* const sketchRules;

/// The tools an API model may call, mirroring the MCP server's (mcp/affrescoui_mcp/tools.py).
/// @return Them.
[[nodiscard]] std::vector<ToolSpec> agentTools();

} // namespace affresco::intelligence
