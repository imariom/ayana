#pragma once

// The scripted answers behind the mock Assist panel (D-091). It calls no AI service, reads nothing from the project
// and returns only text: the panel is a preview of how Assist will feel. The real one is M3-B.

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor::assist::mock {

struct Change {
    enum class Kind { Add, Modify, NewFile };
    Kind kind = Kind::Add;
    std::string text;
};

// What a real Assist would offer to do, shown as a card with Accept and Reject (D-044). Here it changes nothing.
struct Proposal {
    std::string title;
    std::vector<Change> changes;
    std::string codeFile; // empty: no code
    std::string code;
};

struct Reply {
    std::string text;
    std::optional<Proposal> proposal;
    bool scripted = true; // false: the fallback for requests the preview doesn't know
};

inline constexpr std::array<const char*, 4> kExamplePrompts = {
    "Create a cube called Crate at (2, 0, 0)",
    "Add a flickering torch light",
    "Why isn't my player jumping?",
    "Write a script that collects coins",
};

Reply replyTo(std::string_view prompt);

} // namespace ayana::editor::assist::mock
