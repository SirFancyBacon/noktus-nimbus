// script_types_check: checks Luau scripts against the scripts' declarations (tools/datapacks/noktus.d.luau) with Luau's own type checker,
// as luau-lsp checks them in a modder's editor, so the declarations, the scripts that use them and the docs' examples can't drift apart.
//
//   script_types_check --solver old|new --definitions noktus.d.luau [file.luau | file.md]...
//
// A .md file's ```lua blocks are each checked as a script of their own. Every script is checked in strict mode: one that turns it off
// (--!nonstrict, --!nocheck) is refused. Exits 1 on any type error, 2 when the declarations don't load, a file can't be read or is refused.
#include "Luau/BuiltinDefinitions.h"
#include "Luau/ConfigResolver.h"
#include "Luau/Frontend.h"
#include "Luau/ToString.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

struct Sources : Luau::FileResolver {
    std::map<std::string, std::string> scripts;

    std::optional<Luau::SourceCode> readSource(const Luau::ModuleName &name) override {
        const auto found = scripts.find(name);
        if (found == scripts.end()) {
            return std::nullopt;
        }
        return Luau::SourceCode{found->second, Luau::SourceCode::Module};
    }
};

std::optional<std::string> Read(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// A markdown file's ```lua and ```luau blocks (indented too, as in a list), each named <file>:<line of its first line>; an unclosed one is
// an error, as the file's whole rest would go unchecked.
std::optional<std::vector<std::pair<std::string, std::string>>> Blocks(const std::string &path, const std::string &text) {
    std::vector<std::pair<std::string, std::string>>   blocks;
    std::istringstream                                 lines(text);
    std::string                                        line;
    std::optional<std::pair<std::string, std::string>> open;
    std::size_t                                        indent = 0;
    for (int number = 1; std::getline(lines, line); number++) {
        if (line.ends_with('\r')) {
            line.pop_back();
        }
        const std::size_t      first = line.find_first_not_of(' ');
        const std::string_view trimmed = first == std::string::npos ? std::string_view() : std::string_view(line).substr(first);
        if (!open && (trimmed == "```lua" || trimmed == "```luau")) {
            open = std::make_pair(path + ":" + std::to_string(number + 1), std::string());
            indent = first;
        } else if (open && trimmed.starts_with("```")) {
            blocks.push_back(std::move(*open));
            open.reset();
        } else if (open) {
            open->second += (line.size() >= indent ? line.substr(indent) : std::string()) + "\n";
        }
    }
    if (open) {
        std::fprintf(stderr, "%s: its block from line %s isn't closed\n", path.c_str(), open->first.substr(path.size() + 1).c_str());
        return std::nullopt;
    }
    return blocks;
}

// A script that turns strict checking off (--!nonstrict, --!nocheck) would pass unchecked.
bool TurnsStrictOff(const std::string &text) {
    return text.find("--!nonstrict") != std::string::npos || text.find("--!nocheck") != std::string::npos;
}

} // namespace

int main(int argc, char **argv) {
    Luau::SolverMode         solver = Luau::SolverMode::Old;
    std::string              definitions;
    std::vector<std::string> files;
    for (int i = 1; i < argc; i++) {
        const std::string argument = argv[i];
        if (argument == "--solver" && i + 1 < argc) {
            const std::string chosen = argv[++i];
            if (chosen != "old" && chosen != "new") {
                std::fprintf(stderr, "--solver is old or new, not %s\n", chosen.c_str());
                return 2;
            }
            solver = chosen == "new" ? Luau::SolverMode::New : Luau::SolverMode::Old;
        } else if (argument == "--definitions" && i + 1 < argc) {
            definitions = argv[++i];
        } else {
            files.push_back(argument);
        }
    }
    if (definitions.empty() || files.empty()) {
        std::fprintf(stderr, "usage: script_types_check --solver old|new --definitions FILE.d.luau FILE...\n");
        return 2;
    }

    Sources                  sources;
    std::vector<std::string> names;
    for (const std::string &file : files) {
        const std::optional<std::string> text = Read(file);
        if (!text) {
            std::fprintf(stderr, "%s: can't be read\n", file.c_str());
            return 2;
        }
        std::vector<std::pair<std::string, std::string>> scripts;
        if (file.ends_with(".md")) {
            std::optional<std::vector<std::pair<std::string, std::string>>> blocks = Blocks(file, *text);
            if (!blocks) {
                return 2;
            }
            if (blocks->empty()) {
                std::fprintf(stderr, "%s: no ```lua block to check\n", file.c_str());
                return 2;
            }
            scripts = std::move(*blocks);
        } else {
            scripts.emplace_back(file, *text);
        }
        for (auto &[name, script] : scripts) {
            if (TurnsStrictOff(script)) {
                std::fprintf(stderr, "%s: turns strict checking off, which would leave it unchecked\n", name.c_str());
                return 2;
            }
            names.push_back(name);
            sources.scripts[name] = std::move(script);
        }
    }

    Luau::NullConfigResolver config;
    config.defaultConfig.mode = Luau::Mode::Strict;
    Luau::Frontend frontend(solver, &sources, &config, Luau::FrontendOptions{});
    Luau::registerBuiltinGlobals(frontend, frontend.globals);
    const std::optional<std::string> declared = Read(definitions);
    if (!declared) {
        std::fprintf(stderr, "%s: can't be read\n", definitions.c_str());
        return 2;
    }
    const Luau::LoadDefinitionFileResult loaded =
        frontend.loadDefinitionFile(frontend.globals, frontend.globals.globalScope, *declared, "@noktus", false, false);
    if (!loaded.success) {
        for (const Luau::ParseError &error : loaded.parseResult.errors) {
            std::fprintf(stderr, "%s:%u: %s\n", definitions.c_str(), error.getLocation().begin.line + 1, error.getMessage().c_str());
        }
        if (loaded.module) {
            for (const Luau::TypeError &error : loaded.module->errors) {
                std::fprintf(stderr, "%s:%u: %s\n", definitions.c_str(), error.location.begin.line + 1, Luau::toString(error).c_str());
            }
        }
        return 2;
    }
    Luau::freeze(frontend.globals.globalTypes);

    int failed = 0;
    for (const std::string &name : names) {
        const Luau::CheckResult result = frontend.check(name);
        for (const Luau::TypeError &error : result.errors) {
            std::fprintf(stderr, "%s(%u,%u): %s\n", name.c_str(), error.location.begin.line + 1, error.location.begin.column + 1,
                         Luau::toString(error).c_str());
            failed++;
        }
    }
    std::printf("%zu scripts checked, %d errors (%s solver)\n", names.size(), failed, solver == Luau::SolverMode::New ? "new" : "old");
    return failed == 0 ? 0 : 1;
}
