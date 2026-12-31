# AI agents in the editor (Ayana MCP)

AI coding agents such as Claude Code, Codex, or any other client of the
[Model Context Protocol](https://modelcontextprotocol.io) can work in the open Ayana editor while you build your game.
They can read your project, propose changes for you to accept, run the game, and read what happened.

* **You stay in charge.** An agent's change to the scene is a **card** in the Assist panel. Nothing changes until you
  press **Accept**, and an accepted change is **one undo step** (Ctrl+Z / Cmd+Z), named after the agent: "Claude
  Code: Add a crate".
* **Off until you turn it on**, per project and on your computer only.
* **Local only.** The editor listens on `127.0.0.1` with a new secret token each time. Agents reach it through the
  `ayana-mcp` program they start.

Decisions: D-163 to D-168 in [DECISIONS.md](DECISIONS.md).

## Set it up

1. **Turn it on.** In the editor, open **File > Project Settings** and check **Let AI agents work in this project
   (Ayana MCP)** under **AI**. The section then says "Listening on 127.0.0.1:…".
2. **Add Ayana to your agent.** The agent starts `ayana-mcp`, which is built next to the editor:
   `build/<preset>/bin/ayana-mcp` (`ayana-mcp.exe` on Windows). Give it your project folder with `--project`, or
   start the agent in the project folder: `ayana-mcp` looks there and in the folders above it.
3. **Allow the agent.** The first time it connects, the editor asks "Claude Code wants to work in this project".
   **Allow** is remembered for this project on this computer. **Deny** lasts until you close the project.

While an agent is connected, a strip under the top bar says so. Its **Disconnect** button ends the connection.

### Claude Code

```sh
claude mcp add ayana -- /path/to/ayana/build/macos-debug/bin/ayana-mcp --project /path/to/MyGame
```

Or, to share the setup with your team, put a `.mcp.json` in the game's folder and start Claude Code there:

```json
{
  "mcpServers": {
    "ayana": { "command": "/path/to/ayana/build/macos-debug/bin/ayana-mcp" }
  }
}
```

### Codex

In `~/.codex/config.toml`:

```toml
[mcp_servers.ayana]
command = "/path/to/ayana/build/macos-debug/bin/ayana-mcp"
args = ["--project", "/path/to/MyGame"]
```

### Other agents

Any MCP client that starts a local (stdio) server works: the command is `ayana-mcp`, and its arguments are
`--project <folder>`. Both protocol generations are supported: 2026-07-28 and the `initialize` handshake of
2025-11-25, 2025-06-18 and 2025-03-26.

You can start the agent before the editor. Until the editor is running with AI on, `ayana-mcp` offers one tool,
`editor_status`, that tells the agent what to ask you. Once the editor is up, the agent is told the tools changed.

## What agents can do

| Tool | What it does | Needs your OK |
|---|---|---|
| `get_project` | The project: name, scenes, asset counts, script languages, gravity, layers | no |
| `get_scene` | The open scene's objects as a tree, with their Guids | no |
| `get_entity` | One object and all its components' values | no |
| `get_selection` | What you've selected | no |
| `list_assets` | The files in Assets | no |
| `get_api` | Components and their fields, what can be created, the script API, and the nodes of Flow graphs | no |
| `get_console` | The Console's lines: script output and errors with file and line | no |
| `get_hot_reload` | The last script rebuild and reload, with errors | no |
| `propose` | Creates, instantiates, deletes, renames, moves and edits objects, changes scripts, makes Flow graphs and gives them to objects, as **one card** | **Accept** |
| `play`, `stop` | Play mode in the editor (Play mode's edits are discarded on Stop) | no |
| `playtest` | A headless run of a few seconds, with held keys and clicks, returning a JSON report | no |
| `screenshot` | A picture of the editor window | no |

A Proposal is checked whole before its card shows, so a wrong object, component, field or value comes back to the
agent as an error to fix, and a card never fails halfway. Cards wait while you're in Play mode.

**Scripts.** Agents can also edit your script files with their own file tools, as any code editor does, and the
editor hot-reloads them. Those edits aren't cards and aren't in the editor's undo history: use your version control
for them. `get_hot_reload` and `get_console` tell the agent whether its edit compiled and ran.

**Playtests** run `ayana-player --headless` on the **saved** files. If the open scene has unsaved changes, the
answer says so.

## Privacy

Turning AI on is your opt-in to sending project data (D-046): what the agent reads goes to the AI model it uses,
which the editor can't see or control. Read tools return nothing outside the project, and never the editor's
settings or keys. Every call is logged in the Console ("Ayana MCP: Claude Code called get_scene").

The switch and the allowed agents are kept in `<project>/Library/ai.ayana`. `Library` isn't committed, so your
consent isn't shared with someone who clones the project.

## Troubleshooting

* **The agent says the editor isn't connected:** open the project in the editor and turn on Project Settings > AI.
  Check that `--project` points at the folder that holds `project.ayana`.
* **No prompt appeared:** the agent may have been denied earlier in this session. Close and reopen the project.
  To be asked again about an agent you allowed, use **Forget** next to it in Project Settings > AI.
* **`ayana-mcp`'s own messages** go to stderr, which most agents show in their MCP logs ("connected to the editor",
  "the editor disconnected").
