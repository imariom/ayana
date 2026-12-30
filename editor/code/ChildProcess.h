#pragma once

#include <ayana/core/Types.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor {

// A program that runs beside the editor and is talked to over its input and output (TODO 8.2: clangd, and Ayana's own for C#). What it
// writes to its error output is thrown away. It ends when its input closes, so also when the editor does.
class ChildProcess {
public:
    ChildProcess() = default;
    ~ChildProcess() { stop(); }
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;

    bool start(const std::vector<std::string>& command, const std::filesystem::path& folder); // the program, then what it's given; UTF-8
    bool write(std::string_view text);   // all of it; false: it's gone
    int read(char* to, int most);        // waits; 0: it's gone. May run while another thread writes
    void closeInput();                   // which asks it to end
    void end(int milliseconds);          // waits that long for it to end by itself; then ends it. read() then gives 0
    void stop();                         // the same at once, and forgets it; nobody may be reading

private:
#if defined(_WIN32)
    void *m_process = nullptr, *m_in = nullptr, *m_out = nullptr;
#else
    int m_pid = -1, m_in = -1, m_out = -1;
#endif
};

} // namespace ayana::editor
