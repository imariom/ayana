# M3-B0: Ayana MCP, outside AI agents working in the editor

> **Status:** done 2026-12-15: built in steps 1 to 8, and the owner ran the "done when" with Claude Code.
> Planned as D-163 to D-166. The owner chose to start M3-B with this (2026-12-13); the four open
> questions were settled with the recommended answers, recorded in the decisions and open to change.

## What it is

An MCP server in the editor, so any AI agent that speaks the Model Context Protocol (Claude Code, Codex, Grok's
CLI, Cursor, ...) can look at the open project and propose changes while you build your game. It comes before
B1's built-in Assist provider (D-163):

* You keep the agent and subscription you already use. The editor needs no API keys, HTTPS client or keychain,
  which leaves D-046's three open questions for B1.
* The tools, Proposals and undo steps built here are the core that B1's panel, B2's "Fix with AI" and B3's Flow
  editing use later.

Everything here is editor-only (D-043): CMake keeps it out of `ayana-player` and the engine libraries.

## How it fits together

```
 Claude Code / Codex / ...  ──stdio──►  ayana-mcp  ──localhost TCP + token──►  ayana-editor
     (starts ayana-mcp)                 (relay)                                  editor/assist/
                                                                                   McpServer   (JSON-RPC, MCP)
                                                                                   Tools       (read, propose, run)
                                                                                   Proposals   (→ EditorCommands)
```

* **`ayana-mcp`** is a small program the agent starts as a stdio MCP server, the way agents run every local
  server: `claude mcp add ayana -- ayana-mcp`, or `[mcp_servers.ayana]` in Codex's `config.toml`. It finds the
  running editor for the project (`--project DIR`, else the working folder and its parents) through
  `<project>/Library/mcp.json`, which the editor writes while the server is on: port, token and process id. It
  relays newline-delimited JSON-RPC both ways. When no editor is running it still answers, with a tool error that
  says to open the project in Ayana and turn the server on.
* **The editor** listens on `127.0.0.1` only, on a random port, and accepts a connection only with the token.
  A background thread reads and writes the socket; requests go through a queue to the main thread, which owns
  the scene, once per frame. Requests that wait for you (a Proposal) answer when you decide.
* **Protocol versions.** MCP 2026-07-28 is stateless (no `initialize`, a version in each request's `_meta`,
  `server/discover`); most agents released before it use the 2025-11-25 handshake. The server speaks both:
  a client that sends `initialize` gets 2025-11-25 (or the older version it asks for, back to 2025-03-26),
  anything else the 2026-07-28 rules. Only tools are offered: no resources, prompts, sampling or roots (the
  last two are deprecated).

## Tools (first version)

Tool names are short verbs on the editor's own vocabulary. Inputs and outputs have JSON Schemas; component and
field schemas are generated from the reflection manifest (M3 readiness item a), so new engine API shows up
without tool code. `tools/list` is in a fixed order.

| Kind | Tools |
|---|---|
| Read | `get_project` (name, folders, scenes, languages), `get_scene` (hierarchy with ids), `get_entity` (components and field values), `get_selection`, `list_assets`, `get_console` (structured errors, readiness item e), `get_api` (component types and script API from the manifest), `get_hot_reload` (readiness item f), `screenshot` (Scene or Game view, PNG) |
| Change (Proposals) | `propose`: a batch of operations, shown as one card and applied as one undo step: create / delete / rename / reparent an object, add / remove a component, set fields, instantiate a prefab, create a script from a template, edit a script (unified diff), save the scene |
| Run and check | `play`, `stop`, `playtest` (the headless player, readiness item d: scene, seconds, inputs, watched values; returns its JSON report) |

`propose` waits up to 120 s for your answer and returns accepted (with the undo step's name and the ids of new
objects), rejected (with your note, if any), or pending with an id that `get_proposal` reports on later.

## Proposals from agents (D-165)

* A Proposal is a list of operations. The editor checks all of them before showing the card (unknown ids, types,
  fields or values are a tool error the agent can fix), so a card never fails halfway.
* The card shows the agent's name ("Claude Code"), a summary line per operation, and diffs for script edits. It
  appears in the Assist panel, which comes forward; the status bar counts waiting cards.
* **Accept** applies every operation through `EditorCommands` (and the asset operations) between `beginStep` and
  `endStep`: one undo step named "Claude Code: Create Crate". **Reject** changes nothing.
* **Strict:** every card is accepted by hand. There is no auto-accept in this version (D-044).
* In Play mode, cards wait until Stop; the editor doesn't apply edits to a running game.
* Agents can still edit script files directly with their own file tools, as any external editor does; the editor
  hot-reloads them. Those edits aren't Proposals and aren't in the editor's undo; the docs say so, and `propose`'s
  script edits are the reviewed, undoable path.

## Safety and consent (D-164)

* **Off by default**, turned on per project in Project Settings > AI. Turning it on is the project's opt-in to
  sending project data (D-046): the data goes to whatever model the agent uses, which the editor can't see.
* Loopback only, a new random token each time the server starts, `Library/mcp.json` removed when it stops.
* The first connection from each client name asks: "Claude Code wants to work in this project. Allow / Deny".
  A banner shows while an agent is connected, with Disconnect.
* Every tool call is logged in the Console, and a project-local log keeps the requests and Proposals.
* Read tools never return files outside the project, or the editor's settings and keys.

## Dependency (D-166)

**nlohmann/json 3.12.0** (MIT, header-only), pinned in `cmake/Dependencies.cmake`, linked by the editor and
`ayana-mcp` only. The project has no JSON parser today (the manifest is written by hand and read by Python).
Sockets use the OS APIs (Winsock, BSD sockets): no other dependency.

## Steps

Each step ends with a clean build, the full `ctest`, and a commit.

1. **Plan and decisions** (this document, D-163 to D-166).
2. **Proposal core** in `editor/assist/`: operations, validation, applying through `EditorCommands` as one undo
   step. Unit tests without a window.
3. **Read tools and schemas**: the tool registry, JSON Schemas from the manifest, the read tools. Unit tests.
4. **MCP server**: JSON-RPC, both protocol versions, the localhost listener, the token, `Library/mcp.json`, the
   main-thread queue. Project Settings > AI, the allow prompt and the banner.
5. **`ayana-mcp`**: the stdio relay. A Python test acts as the agent (`tests/mcp/`): it starts the editor with
   the server on, connects through `ayana-mcp`, lists the tools, reads the scene and sends a Proposal.
6. **Cards in the Assist panel**: real Proposals replace the mock's cards for agent requests (the mock stays for
   its examples). Editor check `--debug-mcp`: a Proposal arrives, Accept applies it, one undo removes it.
7. **Run tools**: `play`, `stop`, `playtest`, `screenshot`, `get_console`, `get_hot_reload`.
8. **Docs**: setup for Claude Code, Codex and other MCP clients; what agents can and can't do; ARCHITECTURE.md
   and the roadmap.

## Status (2026-12-15)

Steps 1 to 8 are built on branch `m3b0/mcp`, with D-167 (consent kept per machine in `Library/ai.ayana`) and D-168
(run tools act without a card). Tests: unit tests for Proposals, tools, the protocol, the listener and the host;
`mcp_relay`, a stand-in agent through `ayana-mcp` (before, with and after the editor); `--debug-mcp`, the editor
check (the prompt, a card, Accept as one named undo step, undo, Reject, and the run tools). User guide:
[AI-AGENTS.md](../AI-AGENTS.md).

Not in this version, from the plan above:

* **Script edits in `propose`** (unified diffs, shown on the card): agents edit script files directly for now
  (D-165), which isn't in the editor's undo.
* **The project-local log** of requests and Proposals: every call is logged in the Console only.
* **The status bar's count of waiting cards:** Assist comes forward when a card arrives instead.
* **The done-when run with Claude Code itself** is a manual check; CI covers the same path with the stand-in agent.

## Done when

Claude Code is connected to the Sandbox. You ask it to "create a cube called Crate at (2, 0, 0)". A card from
Claude Code appears, Accept creates the Crate, and one Ctrl+Z removes it. Then the agent runs a 5-second headless
playtest and reads the report. In CI the Python stand-in agent does the same through `ayana-mcp`, with Accept
pressed by the editor check: no network and no AI.

## Later (not in B0)

Auto-accept for a session, if the owner wants it (a new decision); the Streamable HTTP transport for clients
that only connect by URL; resources (scene and script contents as `ayana://` URIs); B1's built-in providers on
the same core.
