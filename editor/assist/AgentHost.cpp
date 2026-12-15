#include "AgentHost.h"

#include <ayana/core/Log.h>

#include <algorithm>
#include <format>
#include <fstream>

namespace ayana::editor::assist {

namespace {

std::string trim(std::string s) {
    const auto first = s.find_first_not_of(" \t\r");
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}

} // namespace

AgentSettings loadAgentSettings(const std::filesystem::path& file) {
    AgentSettings s;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if (key == "agents") s.enabled = value == "on";
        else if (key == "allow" && !value.empty() && std::ranges::find(s.allowed, value) == s.allowed.end())
            s.allowed.push_back(value);
        else if (key == "assist-consent") s.assistConsent = value;
    }
    return s;
}

bool saveAgentSettings(const std::filesystem::path& file, const AgentSettings& settings) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::trunc);
    if (!out) return false;
    out << "# Ayana MCP on this machine (Project Settings > AI, D-167). Not shared: Library isn't committed.\n";
    out << "agents = " << (settings.enabled ? "on" : "off") << '\n';
    for (const std::string& key : settings.allowed) out << "allow = " << key << '\n';
    if (!settings.assistConsent.empty()) {
        out << "# Assist may send this project's data to this AI provider (Project Settings > AI, D-198).\n";
        out << "assist-consent = " << settings.assistConsent << '\n';
    }
    return static_cast<bool>(out);
}

AgentHost::~AgentHost() { cancelAll("The editor closed"); }

std::string AgentHost::clientKey(const McpClient& client) { return !client.name.empty() ? client.name : client.display(); }

bool AgentHost::isAllowed(const std::string& key) const { return std::ranges::find(m_allowed, key) != m_allowed.end(); }

void AgentHost::callTool(const Tool& tool, const Json& arguments, const McpClient& client,
                         std::function<void(ToolResult)> reply) {
    const std::string key = clientKey(client);
    if (std::ranges::find(m_denied, key) != m_denied.end()) {
        reply({{}, "The user didn't allow " + client.display() + " to work in this project."});
        return;
    }
    if (!isAllowed(key)) {
        // Wait for the prompt; one entry per client, however many calls arrive meanwhile.
        auto it = std::ranges::find_if(m_asking, [&](const Asking& a) { return clientKey(a.client) == key; });
        if (it == m_asking.end()) {
            log::info("Ayana MCP: {} asks to work in this project", client.display());
            m_asking.push_back({client, {}});
            it = std::prev(m_asking.end());
        }
        it->calls.push_back({&tool, arguments, std::move(reply)});
        return;
    }
    run(tool, arguments, client, std::move(reply));
}

void AgentHost::run(const Tool& tool, const Json& arguments, const McpClient& client,
                    std::function<void(ToolResult)> reply) {
    log::info("Ayana MCP: {} called {}", client.display(), tool.name); // every call is logged (D-164)
    switch (tool.kind) {
    case Tool::Kind::Read: reply(runReadTool(tool, arguments, m_env.context())); return;
    case Tool::Kind::Run:
        if (!m_env.run) {
            reply({{}, std::format("'{}' isn't available here.", tool.name)});
            return;
        }
        if (std::string error = checkRunArguments(tool, arguments); !error.empty()) {
            reply({{}, error});
            return;
        }
        m_env.run(tool, arguments, std::move(reply));
        return;
    case Tool::Kind::Propose: break;
    }
    PendingProposal p;
    if (std::string error = parseProposal(arguments, p.proposal); !error.empty()) {
        reply({{}, error});
        return;
    }
    // Checked whole before the card shows, so a card never fails halfway (D-165).
    if (std::string error = m_env.check(p.proposal); !error.empty()) {
        reply({{}, error});
        return;
    }
    p.id = m_nextProposal++;
    p.client = client;
    p.summary = m_env.describe(p.proposal);
    p.reply = std::move(reply);
    log::info("Ayana MCP: {} proposes \"{}\" ({} change{}), waiting for Accept or Reject", client.display(),
              p.proposal.title, p.proposal.operations.size(), p.proposal.operations.size() == 1 ? "" : "s");
    m_proposals.push_back(std::move(p));
}

void AgentHost::answer(bool allow) {
    if (m_asking.empty()) return;
    Asking a = std::move(m_asking.front());
    m_asking.pop_front();
    const std::string key = clientKey(a.client);
    log::info("Ayana MCP: {} {}", a.client.display(), allow ? "was allowed" : "was denied");
    if (allow) {
        if (!isAllowed(key)) m_allowed.push_back(key);
        for (Call& c : a.calls) run(*c.tool, c.arguments, a.client, std::move(c.reply));
    } else {
        m_denied.push_back(key);
        for (Call& c : a.calls) c.reply({{}, "The user didn't allow " + a.client.display() + " to work in this project."});
    }
}

bool AgentHost::accept(u64 id, const std::function<ApplyResult(const PendingProposal&)>& apply) {
    const auto it = std::ranges::find(m_proposals, id, &PendingProposal::id);
    if (it == m_proposals.end()) return false;
    PendingProposal p = std::move(*it);
    m_proposals.erase(it);
    const ApplyResult r = apply(p);
    if (!r.error.empty()) {
        log::warn("Ayana MCP: {}'s proposal couldn't be applied: {}", p.client.display(), r.error);
        p.reply({{}, "The user accepted, but it couldn't be applied (nothing changed): " + r.error});
        return false;
    }
    Json created = Json::object();
    for (const auto& [as, guid] : r.created) created[as] = guid.toString();
    p.reply({{{"accepted", true}, {"created", created},
              {"message", "Applied as one undo step. The user can undo it with Edit > Undo."}},
             {}});
    return true;
}

bool AgentHost::reject(u64 id) {
    const auto it = std::ranges::find(m_proposals, id, &PendingProposal::id);
    if (it == m_proposals.end()) return false;
    PendingProposal p = std::move(*it);
    m_proposals.erase(it);
    log::info("Ayana MCP: {}'s proposal \"{}\" was rejected", p.client.display(), p.proposal.title);
    p.reply({{{"accepted", false}, {"message", "The user rejected this change; nothing changed. Ask them what they'd like instead."}},
             {}});
    return true;
}

void AgentHost::cancelAll(const std::string& why) {
    for (Asking& a : m_asking)
        for (Call& c : a.calls) c.reply({{}, why + "."});
    m_asking.clear();
    for (PendingProposal& p : m_proposals) p.reply({{}, why + "; the proposal wasn't applied."});
    m_proposals.clear();
}

} // namespace ayana::editor::assist
