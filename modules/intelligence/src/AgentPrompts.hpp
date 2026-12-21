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

/// What materials, weight and the light are (SCREEN_FORMAT.md, "Materials, light and weight"): the four kinds, the
/// kit's names, a part's `material` as a name or `{use, ...}`, what "heavier" changes, the light's tokens, where glass
/// shows, and that a material is values only, never a shader.
extern const char* const materialRules;

/// How a program writes a material (`:material`, `defmaterial`, the light in `deftokens`), after materialRules.
extern const char* const programMaterialRules;

/// What layers are (VERSION_CONTROL.md, "Layers"): the person's view of the history, which can hide an agent's
/// changes and shows its proposals as pending layers; never landed by a layer's eye, and never in what an agent reads.
extern const char* const layerRules;

/// How to work from what the person pointed at, when a request has picks.
extern const char* const pickRules;

/// The tools an API model may call, mirroring the MCP server's (mcp/affrescoui_mcp/tools.py).
/// @return Them.
[[nodiscard]] std::vector<ToolSpec> agentTools();

} // namespace affresco::intelligence
