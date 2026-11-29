#include "ayana/core/Diagnostic.h"

#include <algorithm>
#include <charconv>
#include <regex>

namespace ayana {

const char* toString(DiagnosticSeverity severity) {
    switch (severity) {
    case DiagnosticSeverity::Error: return "error";
    case DiagnosticSeverity::Warning: return "warning";
    case DiagnosticSeverity::Info: return "info";
    }
    return "error";
}

namespace {

u32 toU32(const std::ssub_match& m) {
    if (!m.matched) return 0;
    u32 v = 0;
    const char* first = &*m.first;
    std::from_chars(first, first + m.length(), v);
    return v;
}

DiagnosticSeverity severityFrom(std::string_view word) {
    if (word == "warning") return DiagnosticSeverity::Warning;
    if (word == "note" || word == "info" || word == "message") return DiagnosticSeverity::Info;
    return DiagnosticSeverity::Error; // error, fatal error
}

std::string_view firstLine(std::string_view text) {
    const usize nl = text.find_first_of("\r\n");
    return nl == std::string_view::npos ? text : text.substr(0, nl);
}

} // namespace

std::optional<Diagnostic> parseLuaError(std::string_view text) {
    static const std::regex re(R"(^(.+?\.luau?):(\d+): ?(.*)$)", std::regex::icase);
    const std::string line(firstLine(text));
    std::smatch m;
    if (!std::regex_match(line, m, re)) return std::nullopt;
    Diagnostic d;
    d.file = m[1].str();
    d.line = toU32(m[2]);
    d.message = m[3].str();
    return d;
}

std::optional<Diagnostic> parseCompilerLine(std::string_view text) {
    // path(line[,col[,endLine,endCol]]): severity CODE: message [project]
    static const std::regex msbuild(
        R"(^\s*(.+?)\((\d+)(?:,(\d+))?(?:,\d+,\d+)?\)\s*:\s*(fatal error|error|warning|message|info)\s+([A-Za-z]+\d+)\s*:\s*(.*?)(?:\s+\[[^\]]*\])?\s*$)");
    // path:line:col: severity: message [-Wflag]  (column optional for gcc's older formats)
    static const std::regex gnu(
        R"(^\s*(.+?):(\d+):(?:(\d+):)?\s*(fatal error|error|warning|note)\s*:\s*(.*?)(?:\s+\[(-W[^\]]+)\])?\s*$)");
    const std::string line(firstLine(text));
    std::smatch m;
    if (std::regex_match(line, m, msbuild)) {
        Diagnostic d;
        d.file = m[1].str();
        d.line = toU32(m[2]);
        d.column = toU32(m[3]);
        d.severity = severityFrom(m[4].str());
        d.code = m[5].str();
        d.message = m[6].str();
        return d;
    }
    if (std::regex_match(line, m, gnu)) {
        Diagnostic d;
        d.file = m[1].str();
        d.line = toU32(m[2]);
        d.column = toU32(m[3]);
        d.severity = severityFrom(m[4].str());
        d.message = m[5].str();
        d.code = m[6].matched ? m[6].str() : std::string();
        return d;
    }
    return std::nullopt;
}

std::vector<Diagnostic> parseCompilerOutput(std::string_view output) {
    std::vector<Diagnostic> out;
    usize pos = 0;
    while (pos <= output.size()) {
        const usize nl = output.find('\n', pos);
        const std::string_view line = output.substr(pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
        if (std::optional<Diagnostic> d = parseCompilerLine(line))
            if (std::find(out.begin(), out.end(), *d) == out.end()) out.push_back(std::move(*d));
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    return out;
}

} // namespace ayana
