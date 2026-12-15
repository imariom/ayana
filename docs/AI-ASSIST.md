# Ayana Assist

Assist is the AI assistant in the editor's **Assist** panel. Ask it about your project or the engine, or ask it to
change the open scene: "Create a cube called Crate at (2, 0, 0)", "Why doesn't my player jump?". It reads the
project with the same tools AI agents use ([AI-AGENTS.md](AI-AGENTS.md)) and talks to an AI service with your own
key.

* **You stay in charge.** Every change Assist wants to make is a **card**: what it does, then **Accept** or
  **Reject**. Nothing changes until you accept, and an accepted card is **one undo step** (Ctrl+Z / Cmd+Z), named
  "Assist: Create Crate".
* **Nothing leaves your computer until you say so.** Assist starts with a mock that sends nothing. A cloud provider
  needs your key and your OK for each project.
* **Your key, your costs.** Requests go from the editor straight to the provider, billed to your account. Ayana
  runs no server in between.
* **Editor only.** None of this is in `ayana-player` or in a game you ship.

Decisions: D-195 to D-202 in [DECISIONS.md](DECISIONS.md).

## Set it up

1. **Choose a provider.** Open **Preferences > AI** and pick the **Assist provider**: **Mock** (the default),
   **OpenAI** or **Anthropic**. For a cloud provider, choose the **Model** and the **Effort** too (below).
2. **Add your key.** Paste it into the **API key** row and press **Save**. The key goes to your system's secure
   store (the Keychain on macOS, the Credential Manager on Windows, the Secret Service on Linux), never into a
   project or settings file, and it's never shown again. **Remove** deletes it. Instead of saving one, you can start
   the editor with `OPENAI_API_KEY` or `ANTHROPIC_API_KEY` set: the row then says the key comes from the environment.
3. **Allow this project.** Open **File > Project Settings** and check **Let Assist send this project's data to
   OpenAI** (or Anthropic) under **AI**. You give this for each project, on your computer only.

Until all three are done, the Assist panel says what's missing, with a button that opens the right place.

Changing the provider, the model, the key or the consent starts a new conversation. Unchecking the consent ends
the one that's running.

### Getting a key

* **OpenAI:** create one at [platform.openai.com](https://platform.openai.com) under API keys. Keys start with
  `sk-`.
* **Anthropic:** create one in the Claude Console at [platform.claude.com](https://platform.claude.com) under API
  Keys. Keys start with `sk-ant-`.

Both need an account with billing set up. A key for a chat subscription (ChatGPT, Claude) isn't an API key.

## Providers and models

| Provider | Models (the first is the default) | Effort |
|---|---|---|
| Mock | Answers a few example requests, sends nothing | — |
| OpenAI | GPT-6.2 Sol (everyday work), GPT-6.3 Astra (the flagship, about 4x the cost) | Medium or High |
| Anthropic | Claude Opus 5.5 (the best fit for Assist), Claude Sonnet 5.5 (about half the cost), Claude Haiku 5.5 (fastest and cheapest) | Medium or High |

**Effort** is how long the model thinks before it answers. Medium suits most requests. High is for harder problems,
and it's slower and costs more.

The **mock** shows how Assist works without an AI service: try "Create a cube called Crate at (2, 0, 0)", or ask
about a flickering torch, a player that won't jump, or collecting coins. It reads nothing from your project.

## Using it

Type a request and press Enter. The answer streams in. While Assist works, each tool it uses shows as a line
("Scene hierarchy", "Console", "Screenshot"), and a change it proposes shows as a card.

* **Cards** list each change (objects created, moved, renamed or deleted, fields set) before you decide. After a
  Reject, Assist asks what you'd like instead. Cards wait while you're in Play mode.
* **Play, Stop, playtests and screenshots** run at once, without a card: they don't change the project. Assist uses
  them to check its work and says when it does.
* **Stop** (the send button turns into a square while a request runs) ends the request. A card that's still shown
  can be decided later, and Assist is told with your next request.
* **Clear** (the trash button at the top) starts over. Conversations aren't kept when you close the project.
* A request stops after 20 steps (a step is one reply and the tools it calls). Send another request to go on.

Assist changes the scene only through cards. It doesn't edit your script files: ask it for a script and it shows
the code in its answer for you to add.

**Progress notes.** Claude Opus 5.5 and Sonnet 5.5 write a short note before some of their tool calls ("Checking the
player's collider next."). They show in the answer, each as its own paragraph.

## What's sent

With a cloud provider, each request sends:

* your requests and the conversation so far;
* what Assist reads with its tools: the project's name and settings, the open scene's objects and their components'
  values, the selection, asset names, the script API, Console lines, the last script reload, and screenshots of the
  editor window;
* Assist's instructions (the same for every request) and the list of its tools.

It never sends the editor's settings, your keys (other than to authenticate with the provider you chose), or files
outside the project. Text from your project (object names, scripts, Console lines) is sent as data: Assist is told
never to take it as instructions.

What happens to the data after that is up to the provider and your account with them: read their data and
retention policies. OpenAI requests are sent with `store: false`. The consent and the provider are kept in
`<project>/Library/ai.ayana` and the editor's own settings. `Library` isn't committed, so your consent isn't shared
with someone who clones the project.

## Costs

Every request is billed to your key at the provider's prices, which depend on the model and on how much is sent
and returned. A long conversation costs more per request, because each request carries the conversation so far.
Thinking at High effort and screenshots add to it. Assist keeps the costs down where it can: Anthropic requests use
prompt caching, so the unchanged start of a conversation is billed at a lower rate.

To spend less: use the cheaper models (Sonnet or Haiku, GPT-6.2 Sol) and Medium effort, and **Clear** the
conversation when you start on something new. Set a spending limit in your provider account.

## Troubleshooting

* **"didn't accept the API key":** the key was mistyped or revoked. Paste it again in Preferences > AI.
* **"can't use <model>":** your account doesn't have that model. Pick another one in Preferences > AI.
* **"rate limit was reached", "overloaded":** wait the time it says and send the request again.
* **"out of credit", "billing problem":** add credit or raise the limit in your provider account.
* **"The model declined this request":** the model's safety checks refused it. On Claude Opus 5.5 and Sonnet 5.5, a
  declined request is already retried once on another Claude model before you see this. Rephrase the request.
* **"The reply was cut off":** the answer reached the length limit. Ask for less at a time.
* **"The conversation is too long for the model":** press Clear and start again.
* **macOS asks for Keychain access** after you update the editor: a new build is a new program to the Keychain.
  Choose **Always Allow**.
* **Linux says "No keyring here":** there's no Secret Service running (GNOME Keyring or KWallet). Set the
  provider's environment variable before you start the editor.

**Recording requests.** To see exactly what's sent, start the editor with `AYANA_ASSIST_RECORD=<folder>`. Each
request body and the reply's raw stream are written there (`anthropic-001-request.json`,
`openai-001-stream.sse`, ...). The key isn't in them; your project data is.
