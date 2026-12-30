#pragma once

#include "CodeBuffer.h"

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Help while a script is written (TODO 8.2, D-420): what's wrong, what could come next, what a name is, what a call takes and where
// something was made. The same questions and answers for Lua, C# and C++; each language has a helper that knows it. A helper works on a
// thread of its own, on the text as it is in the panel, saved or not.
namespace ayana::editor {

struct CodeProblem {
    CodeRange range;
    std::string message;
    bool error = true; // else a warning
};

struct CodeOffer { // something that could be written at the cursor
    std::string name;
    std::string insert; // what's written; empty: the name
    std::string detail; // its type, or what it takes and gives
    std::string doc;
    CodeToken kind = CodeToken::Plain; // the color of its name
    bool call = false;                 // a function: a "(" goes behind it
    bool colon = false;                // Lua: a method, written with ":" where "." is now
    const std::string& text() const { return insert.empty() ? name : insert; }
};

struct CodeQuestion {
    enum class Ask : u8 { Offers, Call, Hover, Place, Check };
    Ask ask = Ask::Check;
    CodeLanguage language = CodeLanguage::Plain;
    std::filesystem::path file;
    std::string text; // all of it, with "\n"
    CodePos at;
    u64 state = 0; // the buffer's, to know whether an answer is still about what's there
};

struct CodeAnswer {
    CodeQuestion::Ask ask = CodeQuestion::Ask::Check;
    std::filesystem::path file;
    CodePos at;
    u64 state = 0;
    std::vector<CodeProblem> problems; // Check
    std::vector<CodeOffer> offers;     // Offers
    std::string title, doc;            // Hover: what it is. Call: the function with what it takes
    std::vector<std::pair<int, int>> params; // Call: where each one is in the title
    int param = -1;                          // Call: the one that's being written
    std::filesystem::path place;             // Place: the file, or empty; then `doc` says why, if there's a reason
    CodePos placeAt;
};

// What knows one language. It's made, asked and destroyed on its thread.
class CodeHelper {
public:
    virtual ~CodeHelper() = default;
    // Nothing: `hurry` said that something else is asked meanwhile, and it's asked again later.
    virtual std::optional<CodeAnswer> answer(const CodeQuestion& q, const std::function<bool()>& hurry) = 0;
    virtual std::string notice() const { return {}; } // why there's less help than there could be; empty: there isn't
};

struct CodeHelpSetup {
    std::filesystem::path project;        // its folder
    std::filesystem::path luaDefinitions; // ayana.d.luau
    std::filesystem::path manifest;       // ayana-manifest.json: C++ without clangd
    std::filesystem::path managed;        // the folder with Ayana.Engine.dll and Ayana.CodeHelp.dll; empty: a build without C#
    std::filesystem::path moduleSdk;      // C++: the headers
    std::string dotnet, clangd;           // the programs; empty: there's none
    bool operator==(const CodeHelpSetup&) const = default;
};

std::unique_ptr<CodeHelper> makeLuaHelper(const CodeHelpSetup& setup);
std::unique_ptr<CodeHelper> makeCSharpHelper(const CodeHelpSetup& setup);
std::unique_ptr<CodeHelper> makeCppHelper(const CodeHelpSetup& setup);

class CodeHelp {
public:
    CodeHelp();
    ~CodeHelp();
    CodeHelp(const CodeHelp&) = delete;
    CodeHelp& operator=(const CodeHelp&) = delete;

    void setup(CodeHelpSetup setup); // another project: the helpers start again, once something is asked
    const CodeHelpSetup& current() const { return m_setup; }
    static bool knows(CodeLanguage language);
    void ask(CodeQuestion q);        // takes the place of the same question that waits
    std::vector<CodeAnswer> take();  // what was answered since
    std::string notice(CodeLanguage language) const;
    bool busy() const; // something is asked and not answered

private:
    class Worker;
    Worker* worker(CodeLanguage language, bool make);
    CodeHelpSetup m_setup;
    std::unique_ptr<Worker> m_workers[3];
};

// --- What every language's help shares ---

// "scene.find(name: string): Entity?" -> where "name: string" is. Commas inside brackets don't count.
std::vector<std::pair<int, int>> paramsIn(std::string_view signature);

// Inside a text in quotes that's given to a function: which function ("scene.find", "Scene.Find", "scene::find"), which of its
// parameters, and the part between the quotes. Nothing anywhere else.
struct CodeTextPlace {
    std::string function;
    int param = 0;
    CodeRange inside;
};
std::optional<CodeTextPlace> textPlaceAt(const std::vector<std::string>& lines, CodeColors& colors, CodePos at);

// What the project has under names: a text given to a function that looks for one of them is offered these, in every language.
struct CodeNames {
    std::vector<std::string> objects, tags, components, scenes, prefabs, sounds, materials, assets, actions, layers;
};
const std::vector<std::string>* namesFor(const CodeNames& names, const CodeTextPlace& place);

// How well `typed` finds `name`: 0 not at all; higher is better. Letters in order are enough ("osp" finds "OnStartPressed").
int offerScore(std::string_view name, std::string_view typed);

} // namespace ayana::editor
