#include "Sse.h"

namespace ayana::editor::assist {

std::vector<SseEvent> SseParser::feed(std::string_view bytes) {
    std::vector<SseEvent> out;
    if (!m_started && !bytes.empty()) {
        // A UTF-8 byte order mark at the start of the stream is ignored (it may come split across feeds; that rare
        // case is left as text, which the "data:" field check then ignores).
        if (bytes.starts_with("\xEF\xBB\xBF")) bytes.remove_prefix(3);
        m_started = true;
    }
    for (const char ch : bytes) {
        if (ch == '\n' && m_afterCR) { // the LF of a CR LF whose CR ended the line already
            m_afterCR = false;
            continue;
        }
        m_afterCR = ch == '\r';
        if (ch == '\r' || ch == '\n') {
            line(m_line, out);
            m_line.clear();
        } else {
            m_line += ch;
        }
    }
    return out;
}

void SseParser::line(std::string_view text, std::vector<SseEvent>& out) {
    if (text.empty()) { // the blank line: dispatch
        if (m_hasData) {
            if (!m_event.data.empty() && m_event.data.back() == '\n') m_event.data.pop_back();
            out.push_back(std::move(m_event));
        }
        m_event = {};
        m_hasData = false;
        m_hasFields = false;
        return;
    }
    if (text.front() == ':') return; // a comment (keep-alive pings)
    std::string_view field = text, value;
    if (const auto colon = text.find(':'); colon != std::string_view::npos) {
        field = text.substr(0, colon);
        value = text.substr(colon + 1);
        if (value.starts_with(' ')) value.remove_prefix(1);
    }
    m_hasFields = true;
    if (field == "data") {
        m_event.data.append(value);
        m_event.data += '\n';
        m_hasData = true;
    } else if (field == "event") {
        m_event.event = value.empty() ? "message" : std::string(value);
    } else if (field == "id") {
        if (value.find('\0') == std::string_view::npos) m_event.id = value;
    }
    // "retry" and unknown fields are ignored.
}

} // namespace ayana::editor::assist
