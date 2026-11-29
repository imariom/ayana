// ayana-luau-check: type-checks Luau scripts against Ayana's generated definitions (ayana.d.luau; D-054).
//
//   ayana-luau-check --definitions ayana.d.luau [--mode strict|nonstrict] FILE...
//
// Prints one line per problem, "file:line:col: error: message" (the format the editor's Console parses,
// D-050), and exits with 1 if there was any. Built on Luau.Analysis; the M3-B code editor will use the same
// setup for its Luau diagnostics.

#include <Luau/BuiltinDefinitions.h>
#include <Luau/Config.h>
#include <Luau/ConfigResolver.h>
#include <Luau/FileResolver.h>
#include <Luau/Frontend.h>
#include <Luau/ToString.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace {

std::optional<std::string> readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(f), {});
}

struct Files : Luau::FileResolver {
    std::optional<Luau::SourceCode> readSource(const Luau::ModuleName& name) override {
        std::optional<std::string> source = readFile(name);
        if (!source) return std::nullopt;
        return Luau::SourceCode{*source, Luau::SourceCode::Script};
    }
};

struct Configs : Luau::ConfigResolver {
    Luau::Config config;
    const Luau::Config& getConfig(const Luau::ModuleName&, const Luau::TypeCheckLimits&) const override { return config; }
};

int usage() {
    std::fprintf(stderr, "usage: ayana-luau-check --definitions FILE [--mode strict|nonstrict] SCRIPT...\n");
    return 2;
}

} // namespace

int main(int argc, char** argv) {
    std::string definitions;
    Luau::Mode mode = Luau::Mode::Nonstrict;
    std::vector<std::string> scripts;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--definitions" && i + 1 < argc) definitions = argv[++i];
        else if (a == "--mode" && i + 1 < argc) {
            const std::string m = argv[++i];
            if (m == "strict") mode = Luau::Mode::Strict;
            else if (m == "nonstrict") mode = Luau::Mode::Nonstrict;
            else return usage();
        } else if (!a.empty() && a[0] == '-') return usage();
        else scripts.push_back(a);
    }
    if (definitions.empty() || scripts.empty()) return usage();

    Files files;
    Configs configs;
    configs.config.mode = mode;
    Luau::Frontend frontend(Luau::SolverMode::New, &files, &configs);
    Luau::registerBuiltinGlobals(frontend, frontend.globals);
    const std::optional<std::string> defs = readFile(definitions);
    if (!defs) {
        std::fprintf(stderr, "%s: error: can't read the definitions\n", definitions.c_str());
        return 2;
    }
    const Luau::LoadDefinitionFileResult loaded =
        frontend.loadDefinitionFile(frontend.globals, frontend.globals.globalScope, *defs, "@ayana", false);
    if (!loaded.success) {
        for (const Luau::ParseError& e : loaded.parseResult.errors)
            std::printf("%s:%u:%u: error: %s\n", definitions.c_str(), e.getLocation().begin.line + 1,
                        e.getLocation().begin.column + 1, e.getMessage().c_str());
        if (loaded.module)
            for (const Luau::TypeError& e : loaded.module->errors)
                std::printf("%s:%u:%u: error: %s\n", definitions.c_str(), e.location.begin.line + 1,
                            e.location.begin.column + 1, Luau::toString(e).c_str());
        return 1;
    }
    Luau::freeze(frontend.globals.globalTypes);

    int problems = 0;
    for (const std::string& path : scripts) {
        const Luau::CheckResult result = frontend.check(path);
        for (const Luau::TypeError& e : result.errors) {
            const std::string message = Luau::get_if<Luau::SyntaxError>(&e.data)
                                            ? Luau::get_if<Luau::SyntaxError>(&e.data)->message
                                            : Luau::toString(e, Luau::TypeErrorToStringOptions{frontend.fileResolver});
            std::printf("%s:%u:%u: error: %s\n", path.c_str(), e.location.begin.line + 1, e.location.begin.column + 1,
                        message.c_str());
            ++problems;
        }
    }
    if (problems) std::printf("%d problem(s)\n", problems);
    return problems ? 1 : 0;
}
