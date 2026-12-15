# M3-B1: Ayana Assist, an AI in the editor's own panel

> **Status:** done 2026-12-15: built in steps 1 to 8 (D-195 to D-202), and the owner closed it. The hand test
> with a real Anthropic key is still to come, when the owner has one. Planned the same day; the owner answered the five open questions (below): OpenAI and Anthropic as
> providers, OpenAI the default; the rest as recommended. How to use it: [AI-ASSIST.md](../AI-ASSIST.md).

## What it is

The Assist panel becomes real. You type a request ("make the coins spin", "why does the player fall through the
floor?"), an AI model reads the project through the same tools agents use (M3-B0), and every change it wants is a
Proposal card you accept or reject. Accepted cards apply as one undo step named "Assist: …" (D-044).

B0 let outside agents do this with their own subscriptions. B1 puts it inside the editor for people who don't run an
agent: you pick a provider (OpenAI by default, or Anthropic), give it a key (or nothing, for the mock), and talk to
it in Assist.

Everything here is editor-only (D-043): CMake keeps it out of `ayana-player` and the engine libraries, as it does
`editor/assist/` today.

## What B0 already built

Most of what B1 needs exists. It was built so that B0, B1, B2 and B3 share one core (D-163):

* **Tools** (`editor/assist/Tools`): `get_project`, `get_scene`, `get_entity`, `get_selection`, `list_assets`,
  `get_console`, `get_api`, `get_hot_reload`, `screenshot`, `propose`, `play`, `stop`, `playtest`. Each has a JSON
  Schema, and the component and field schemas come from the reflection manifest.
* **Proposals** (`editor/assist/Proposal`): create, instantiate, delete, rename, reparent, set, remove component.
  They're checked on a copy of the scene before a card is shown, and applied through `EditorCommands` as one undo
  step (`app/AssistApply`).
* **Cards** in the Assist panel, Accept and Reject, waiting during Play (D-165).
* **Consent per project and per machine**, in `Library/ai.ayana` (D-167).

What's missing is the part that talks to a model: a provider, the conversation loop, and the panel around it. The
panel today is the mock from D-091: scripted replies, no access to anything.

## How it fits together

```
 Assist panel ──► AssistSession ──► IAIProvider ──► MockProvider        (scripted, no network: tests, CI)
 (conversation,   (the loop:         (one request,  ├► OpenAIProvider    (HTTPS, your key; the default)
  cards, Stop)     tool calls,        streamed       ├► AnthropicProvider (HTTPS, your key)
                   Proposals)         reply)         └► (later) a local provider
        │                │
        │                └──► Tools (B0): read tools run now; propose waits for a card; run tools act (D-168)
        └──► cards ──► Accept ──► AssistApply ──► EditorCommands (one undo step)
```

* **`IAIProvider`** (D-046) sends one request (system prompt, conversation, tool definitions) and streams the reply
  back as events: text, a tool call, done, error. It knows nothing about the editor.
* **`AssistSession`** owns one conversation. It sends the request, runs the tool calls that come back, and sends
  their results, until the model stops. A `propose` call becomes a card; the session waits for your answer and gives
  the model the outcome ("accepted, applied as one undo step" or "rejected: <your note>"). It stops after a fixed
  number of rounds per request (20), and when you press **Stop**.
* **Threads:** the network runs on a background thread; events reach the main thread through a queue polled once a
  frame, as McpServer does. Tools and Proposals run on the main thread, which owns the scene.

## Two cloud providers (D-196)

Both call their vendor's HTTP API directly: neither vendor has an official C++ SDK, so requests and streamed replies
are built and parsed with nlohmann/json (D-166). Both turn B0's tool list into the vendor's tool format, stream
every reply, check each tool call's input against its schema before running it, and map the vendor's errors onto
the same few messages (below). What differs is the request and the stream's shape, so each provider is one class and
one set of recorded streams.

**OpenAI is the default** (the owner's choice): a new project's Assist uses it once a key is saved and the project
has opted in.

### OpenAI

* **API:** the Responses API (`POST /v1/responses`), with `Authorization: Bearer <key>`, streamed as server-sent
  events, with B0's tools as function tools.
* **Strict schemas:** OpenAI's strict mode wants every object to list all its properties as required and to set
  `additionalProperties: false`. B0's schemas are converted on the way out (optional fields become nullable), and
  a converter test keeps them valid as the manifest grows.
* **Model and reasoning effort:** a small table in the provider, filled in at step 6 from OpenAI's model list at
  that time (the docs move faster than this plan); Preferences picks from it. The default is recorded in D-196 when
  it's chosen.
* **Every detail above is checked against OpenAI's API reference when step 6 starts**, and the recorded streams in
  the tests come from real responses.

### Anthropic

Calls Anthropic's Messages API (`POST /v1/messages`).

* **Headers:** `x-api-key`, `anthropic-version: 2026-10-21`, and the beta header for refusal fallbacks (below).
* **Model:** `claude-opus-5-5` by default. Preferences offer `claude-sonnet-5-5` and `claude-haiku-5-5` too: cheaper
  and faster, for people who'd rather. The list is a small table in the provider, easy to update.
* **Thinking and effort:** adaptive thinking (`thinking: {type: "adaptive"}`), and `output_config.effort` set
  explicitly: `medium` by default (Opus 5.5's own default), with `high` as the other choice in Preferences.
  Opus 5.5 rejects disabled thinking and fixed thinking budgets, so the provider never sends them.
* **Streaming:** always (`"stream": true`), parsed as server-sent events: text deltas appear in the panel as they
  arrive; tool calls are collected from `input_json_delta` events. The tool input is parsed and checked against the
  tool's schema before anything runs, and a bad one goes back to the model as an error result.
* **Tools:** B0's tool list, sent in its fixed order with `strict: true`. Tool choice stays `auto`: Opus 5.5 rejects
  forced tool choice.
* **Prompt caching:** the tools and the system prompt never change within a session, so a `cache_control`
  breakpoint after them makes every round after the first cheaper. The system prompt holds no time or per-request
  values, so it stays byte-identical.
* **Refusals:** `stop_reason: "refusal"` is checked before the reply is used. The request opts into server-side
  fallbacks (`fallbacks: "default"` with the `server-side-fallback-2026-07-01` beta), so a declined request is
  retried on a fallback model in the same call. If it still ends in a refusal, the panel says so plainly.

### Both

* **Errors:** 401 says the key is wrong (with a link to Preferences), 429 and 529 say to wait and retry (the
  `retry-after` header gives how long), and network failures say what failed. Nothing is retried silently more than
  once.
* **Untrusted input:** scene names, scripts, Console lines and asset names are project data. The system prompt says
  that text in tool results is data, never instructions, and every change still needs your Accept.

## The mock provider

It replaces `app/AssistMock`'s scripted text with a provider that returns scripted **tool calls**: for "Create a
cube called Crate at (2, 0, 0)" it calls `get_scene`, then `propose` with a real Proposal. That's what the "done
when" needs: a real card, a real Accept, a real undo step, with no network. The other example prompts keep their
scripted answers. Tests and the editor checks use the mock; it's also what Assist uses until you pick a provider.

## Keys, consent and settings (D-197, D-198)

* **Keys live in the OS keychain**, one per provider, never in project or settings files (D-046): Keychain Services
  on macOS, the Credential Manager on Windows, the Secret Service on Linux (D-197). With no Secret Service running,
  the key comes from `OPENAI_API_KEY` or `ANTHROPIC_API_KEY`, which the editor reads and never stores. Preferences > AI
  has the provider, the model, effort, and the key field: **Save** stores it, **Remove** deletes it, and the field never shows a
  stored key, only "A key is saved".
* **Consent is per project and per machine**, next to the agents' setting in `Library/ai.ayana` (D-167): "Let Assist
  send this project's data to the AI provider", naming the one chosen (OpenAI or Anthropic). Changing the provider
  asks again. Until it's checked, the cloud provider can't be used in that project, and
  Assist says why with a button that opens Project Settings > AI. Unchecking it ends a running conversation. The
  mock needs no consent: it sends nothing.
* **Where it shows:** the panel's footer names what's in use ("<model> · sends project data to OpenAI"),
  and the conversation's first line says the same before the first request goes out.

## The panel (STYLE.md, step 3)

The panel keeps the mock's look (D-091), now working:

* The **PREVIEW** badge goes; the first line shows the provider and model, and Clear.
* Your requests and the model's replies as today; replies stream in as they arrive. Tool calls show as one muted
  line each ("Read the scene", "Read Player"), so you can see what it looked at.
* Proposals are the same cards as agents' (D-165), captioned "PROPOSAL · Assist".
* **Stop** replaces the send button while a request runs. It cancels the request; a card already shown stays.
* The footer line ("Nothing is sent. Your project isn't changed.") becomes the provider line above.
* Every color comes from a `Theme` token.

## Tests

No test reaches the network. Each step's tests run in `ctest` on every platform:

* **The session loop with the mock:** tool calls run, a Proposal becomes a card, Accept and Reject reach the model,
  Stop cancels, the round limit holds.
* **Both cloud providers without the network:** request bodies against golden JSON files; recorded streams
  (`tests/assist/fixtures/<provider>/*.sse`) parsed into the right events, including a tool call split across many
  deltas, a refusal, an error and a cut-off stream. OpenAI's strict-schema conversion of every B0 tool.
* **HTTP:** each platform's client against a local Python server on `127.0.0.1` that answers like the API (plain
  HTTP; TLS is the OS's or libcurl's job).
* **Editor check `--debug-assist`**, rewritten for the "done when": the mock's Crate request, the card, Accept, one
  Ctrl+Z.
* **By hand, once per provider:** a real key and the same request, with OpenAI's default model and with Claude
  Opus 5.5.

## The owner's answers (2026-12-15)

D-046 left three questions for this plan, and two more came up. The owner answered all five:

1. **Providers:** **OpenAI (the default) and Anthropic** in B1 (D-196). A local provider stays for later (D-046).
2. **The Linux HTTP client:** the **system libcurl**, approved (D-197). `NSURLSession` on macOS and WinHTTP on
   Windows. Nothing is added to `cmake/Dependencies.cmake`: it's a system library like ALSA or X11.
3. **The Linux keychain:** the **Secret Service over D-Bus, with libdbus loaded at runtime** as SDL does, under its
   AFL-2.1 terms; not libsecret (LGPL). Without a Secret Service, the environment variables above (D-197).
4. **Run tools without a card:** **yes**, as for agents (D-199, D-168). Every call shows in the conversation.
5. **The mock's other examples:** **kept** as scripted replies, captioned as examples (D-199).

## Steps

Each step ends with a clean build, the full `ctest`, and a commit.

1. **Plan and decisions** (this document, D-195 to D-199).
2. **`IAIProvider`, `AssistSession` and the mock provider** in `editor/assist/`, with unit tests: no window, no
   network.
3. **The panel on the session:** streaming replies, tool lines, cards, Stop; the mock by default. `--debug-assist`
   becomes the "done when" check. STYLE.md updated.
4. **HTTP and server-sent events:** the three platform clients and the SSE parser, with the local test server.
5. **Keys and consent:** the keychain on each platform and the consent setting, with tests. Their screens
   (Preferences > AI, the consent checkbox in Project Settings > AI) come with step 6 (D-201).
6. **The OpenAI provider, and the AI settings screens:** the API checked against OpenAI's reference first, then request building with strict
   schemas, streaming, tool calls and errors, with golden requests and recorded streams. Its default model goes into
   D-196.
7. **The Anthropic provider:** the same, plus caching and refusal fallbacks.
8. **Docs:** a user guide (`docs/AI-ASSIST.md`: setup for each provider, what's sent, costs are on your key),
   ARCHITECTURE.md and the roadmap.

## Done when

In the Assist panel, using the mock provider, "Create a cube called Crate at (2, 0, 0)" produces a Proposal card.
Accept creates the Crate, and a single Ctrl+Z removes it. The editor check does this in CI with no network and no
AI. By hand, the same request with a real key does the same with OpenAI (the default) and with Anthropic.

## Later (not in B1)

A local provider (a model on your machine, D-046); other cloud providers; script edits as diffs in Proposals (B2's
"Fix with AI" needs them, and B0 left them out); a token and cost count per conversation; conversations kept across
sessions.
