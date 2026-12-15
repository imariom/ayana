#pragma once

// Server-sent events (the WHATWG "text/event-stream" format), as both cloud providers stream their replies
// (M3-B1, D-196). Fed the bytes as they arrive, in pieces of any size; a line, or a CR LF, may be split anywhere.

#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor::assist {

struct SseEvent {
    std::string event = "message"; // the "event:" field, "message" when there's none
    std::string data;              // the "data:" lines, joined with '\n'
    std::string id;                // the "id:" field of this event, if any
};

class SseParser {
public:
    // The events completed by these bytes (an event ends at a blank line).
    std::vector<SseEvent> feed(std::string_view bytes);
    // True while part of an event has been read but not its blank line (a stream cut off mid-event).
    bool partial() const { return !m_line.empty() || m_hasFields; }

private:
    void line(std::string_view line, std::vector<SseEvent>& out);

    std::string m_line;
    bool m_afterCR = false; // the last byte was a CR: a LF right after it belongs to the same line end
    bool m_started = false; // the BOM is skipped at the very start only
    SseEvent m_event;
    bool m_hasData = false;
    bool m_hasFields = false;
};

} // namespace ayana::editor::assist
