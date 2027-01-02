"""AffrescoUI MCP server: connects an AI agent to a running AffrescoUI host, in both directions.

    requests   the app's chat ──"request"──▶ affrescoui_launcher ──agent.sock──▶ this server ──channel event──▶ AI agent
                                                                                 (or wait_for_request)
    changes    AI agent ──tools (submit_revision, reply, ...)──▶ this server ──agent.sock──▶ affrescoui_launcher ──▶ screen

The host (apps/ui/launcher/host.cpp) renders a screen and doesn't care where changes come from. A person asks for a change in
plain words in the app's chat (or from any client on studio.sock); the request reaches the agent through this server;
the agent reads the screen, sends revisions (JSON Patch), and replies. Revisions follow the screen's permission rules
(allow / ask / deny): in the example templates the agent's changes become proposals the person reviews on their card
in the app's chat, unless the mode is acceptEdits or the reviewer said "don't ask again" for that kind of change. A proposal is a
branch the agent can keep pushing to. There is no tool to accept or reject: that is the reviewer's decision.

Requests reach the agent two ways:
  - pushed, as Claude Code channel events (research preview: start Claude Code with
    `--dangerously-load-development-channels server:affrescoui`);
  - pulled, with the wait_for_request tool, which works with any MCP client.

Usage:
    python3 mcp/affrescoui_mcp.py [--socket DIR] [--root DIR]... [--launch PROGRAM [--launch-arg ARG]...]
    claude mcp add affrescoui -- python3 /path/to/AffrescoUI/mcp/affrescoui_mcp.py

DIR is where the host listens: --socket, else $AFFRESCOUI_SOCKET_DIR, else /tmp/affrescoui-<uid> on macOS and Linux
and %LOCALAPPDATA%\\affrescoui\\sockets on Windows. With --launch, the program is started (with its --launch-arg arguments) if no host is running. Only
the Python standard library is needed (3.9+). The host is reached through a Unix domain socket (AF_UNIX), which no
released CPython offers on Windows yet: there the server starts, but its tools say why they can't reach the host.
"""

# The package's modules, one concern each (see README.md). Every name the server had when it was one file is
# still here, for the scripts and tests that import it.
from .document import (
    compact, diff, changes_since, by_id, find_node, trees, walk_nodes, node_type, short, summary, TYPE_WORDS,
    describe_type, state_types, definition_kind, definitions, outline, locate, pruned, find_nodes, pointer_parts,
    apply_patch, source_of, OUTLINE_FIRST_MAP, OUTLINE_MAP, outline_map, first_outline,
)
from .commands import (
    MAX_COMMAND_LINES, MAX_PATCH_LINES, OLDER_HOST, type_text, argument_text, command_line, command_list, patch_lines,
    list_commands, run_command, undo_run,
)
from .guide import GUIDE_TOPIC, guide_sections, format_guide
from .host import (
    TIMEOUT, MAX_EVENTS, MAX_RUNS, NO_UNIX_SOCKETS, printable, log, default_socket_dir, check_socket_dir, connect_unix,
    Host,
)
from .picks import SOURCE_DEPTH, picks_of, pick_lines, source_reply
from .replies import scenarios_report, DENIALS, explain_denial, describe, screen_info, malformed, client_name
from .repository import ROOT, guide_path, find_cli, repository_path, confined_path
from .server import OUTSIDE, USAGE, PROTOCOLS, UnknownTool, coordination_tool, non_finite, Server, main
from .tools import object_schema, TOOLS, COORDINATION_TOOLS, PROMPTS, SERVE_PROMPT, INSTRUCTIONS

__all__ = [
    "compact", "diff", "changes_since", "by_id", "find_node", "trees", "walk_nodes", "node_type", "short", "summary",
    "TYPE_WORDS", "describe_type", "state_types", "definition_kind", "definitions", "outline", "locate", "pruned",
    "find_nodes", "pointer_parts", "apply_patch", "GUIDE_TOPIC", "guide_sections", "format_guide", "TIMEOUT",
    "MAX_EVENTS", "NO_UNIX_SOCKETS", "log", "default_socket_dir", "check_socket_dir", "connect_unix", "Host",
    "scenarios_report", "DENIALS", "explain_denial", "describe", "screen_info", "malformed", "client_name", "ROOT",
    "guide_path", "find_cli", "repository_path", "confined_path", "OUTSIDE", "USAGE", "PROTOCOLS", "UnknownTool",
    "coordination_tool", "Server", "main", "object_schema", "TOOLS", "COORDINATION_TOOLS", "PROMPTS", "SERVE_PROMPT",
    "INSTRUCTIONS", "picks_of", "pick_lines", "SOURCE_DEPTH", "source_reply", "MAX_RUNS", "printable",
    "MAX_COMMAND_LINES", "MAX_PATCH_LINES", "OLDER_HOST", "type_text", "argument_text", "command_line", "command_list",
    "patch_lines", "list_commands", "run_command", "undo_run", "OUTLINE_FIRST_MAP", "OUTLINE_MAP", "outline_map",
    "first_outline",
]
