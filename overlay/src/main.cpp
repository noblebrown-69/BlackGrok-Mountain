// BlackGrok Mountain overlay: starter.
//
// Zero external dependencies for now, so it builds on Linux and Windows before
// SDL3 and Dear ImGui are added. Provides --version and --self-test, which
// exercises config parsing and combat-log path discovery.
//
// Read-only by design: this program only looks for files the game writes.

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

#ifndef BGM_VERSION
#define BGM_VERSION "0.0.0"
#endif

namespace {

constexpr std::string_view kVersion = BGM_VERSION;

struct Config {
    std::map<std::string, std::string> values;
};

std::string trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return std::string(s.substr(first, last - first + 1));
}

// Minimal "key = value" config. Lines starting with '#' are comments.
// Returns false and sets error on a malformed line.
bool parseConfig(std::istream& in, Config& out, std::string& error) {
    std::string line;
    int lineno = 0;
    while (std::getline(in, line)) {
        ++lineno;
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        const auto eq = t.find('=');
        if (eq == std::string::npos || trim(t.substr(0, eq)).empty()) {
            error = "line " + std::to_string(lineno) + ": expected key = value";
            return false;
        }
        out.values[trim(t.substr(0, eq))] = trim(t.substr(eq + 1));
    }
    return true;
}

std::string envOrEmpty(const char* name) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string();
}

// Candidate WoW install roots, most specific first.
std::vector<fs::path> candidateRoots(const std::string& explicitRoot) {
    std::vector<fs::path> roots;
    if (!explicitRoot.empty()) roots.emplace_back(explicitRoot);
    if (auto env = envOrEmpty("BGM_WOW_ROOT"); !env.empty()) roots.emplace_back(env);

    std::error_code ec;
    roots.push_back(fs::current_path(ec));

#ifdef _WIN32
    for (const char* var : {"ProgramFiles(x86)", "ProgramFiles"}) {
        if (auto pf = envOrEmpty(var); !pf.empty())
            roots.push_back(fs::path(pf) / "World of Warcraft");
    }
#else
    if (auto home = envOrEmpty("HOME"); !home.empty()) {
        const fs::path h(home);
        roots.push_back(h / ".wine/drive_c/Program Files (x86)/World of Warcraft");
        roots.push_back(h / "Games/world-of-warcraft/drive_c/Program Files (x86)/World of Warcraft");

        // Steam Play (Proton) prefixes, native and Flatpak installs.
        const fs::path wow = fs::path("pfx/drive_c/Program Files (x86)/World of Warcraft");
        for (const fs::path& steam : {h / ".steam/steam", h / ".local/share/Steam",
                                      h / ".var/app/com.valvesoftware.Steam/.local/share/Steam"}) {
            std::error_code sec;
            const fs::path compat = steam / "steamapps/compatdata";
            if (!fs::is_directory(compat, sec)) continue;
            for (const auto& app : fs::directory_iterator(compat, sec)) {
                if (fs::is_directory(app.path() / wow / "_forever_", sec))
                    roots.push_back(app.path() / wow);
            }
        }
    }
#endif
    return roots;
}

bool isCombatLog(const fs::path& p) {
    const std::string name = p.filename().string();
    return name.rfind("WoWCombatLog", 0) == 0 && p.extension() == ".txt";
}

struct Discovery {
    fs::path foreverDir;             // the _forever_ folder, if found
    std::vector<fs::path> logs;      // combat logs, newest first
    fs::path savedVariables;         // BlackGrokMountain.lua files are searched per account
    std::vector<fs::path> snapshots;
};

// A root may be the WoW folder itself, the _forever_ folder, or a parent.
std::vector<fs::path> foreverCandidates(const fs::path& root) {
    return {root / "_forever_", root, root / "World of Warcraft" / "_forever_"};
}

Discovery discover(const std::string& explicitRoot) {
    Discovery d;
    std::error_code ec;
    for (const auto& root : candidateRoots(explicitRoot)) {
        for (const auto& cand : foreverCandidates(root)) {
            if (fs::is_directory(cand / "Interface", ec) ||
                fs::is_directory(cand / "Logs", ec) ||
                fs::is_directory(cand / "WTF", ec)) {
                d.foreverDir = cand;
                break;
            }
        }
        if (!d.foreverDir.empty()) break;
    }
    if (d.foreverDir.empty()) return d;

    const fs::path logs = d.foreverDir / "Logs";
    if (fs::is_directory(logs, ec)) {
        for (const auto& e : fs::directory_iterator(logs, ec)) {
            if (e.is_regular_file(ec) && isCombatLog(e.path())) d.logs.push_back(e.path());
        }
        std::sort(d.logs.begin(), d.logs.end(), [](const fs::path& a, const fs::path& b) {
            std::error_code e1, e2;
            return fs::last_write_time(a, e1) > fs::last_write_time(b, e2);
        });
    }

    const fs::path accounts = d.foreverDir / "WTF" / "Account";
    if (fs::is_directory(accounts, ec)) {
        for (const auto& acct : fs::directory_iterator(accounts, ec)) {
            const fs::path sv = acct.path() / "SavedVariables" / "BlackGrokMountain.lua";
            if (fs::is_regular_file(sv, ec)) d.snapshots.push_back(sv);
        }
    }
    return d;
}

void printUsage() {
    std::cout << "BlackGrok Mountain overlay " << kVersion << "\n\n"
              << "Usage: blackgrok-mountain [options]\n\n"
              << "  --version          print the version and exit\n"
              << "  --self-test        check config parsing and combat-log discovery\n"
              << "  --wow-root <dir>   WoW install folder (overrides BGM_WOW_ROOT)\n"
              << "  --config <file>    config file to load (overrides BGM_CONFIG)\n"
              << "  --help             show this help\n";
}

int selfTest(const std::string& wowRoot, const std::string& configPath) {
    int failures = 0;
    std::cout << "BlackGrok Mountain self-test " << kVersion << "\n";

    // 1. Config parser stub.
    {
        std::istringstream good("# comment\nbot = local\nopacity=0.85\n\n");
        Config c;
        std::string err;
        const bool ok = parseConfig(good, c, err) && c.values.size() == 2 &&
                        c.values["bot"] == "local" && c.values["opacity"] == "0.85";
        std::cout << (ok ? "[ok]   " : "[fail] ") << "config parser reads key = value\n";
        failures += !ok;

        std::istringstream bad("bot local\n");
        Config c2;
        std::string err2;
        const bool rejected = !parseConfig(bad, c2, err2);
        std::cout << (rejected ? "[ok]   " : "[fail] ") << "config parser rejects malformed lines\n";
        failures += !rejected;
    }

    // 2. Optional config file.
    {
        std::string path = configPath.empty() ? envOrEmpty("BGM_CONFIG") : configPath;
        if (path.empty()) {
            std::cout << "[skip] no config file given (--config or BGM_CONFIG)\n";
        } else {
            std::ifstream in(path);
            Config c;
            std::string err;
            if (!in) {
                std::cout << "[fail] cannot open config file: " << path << "\n";
                ++failures;
            } else if (!parseConfig(in, c, err)) {
                std::cout << "[fail] config file " << path << ": " << err << "\n";
                ++failures;
            } else {
                std::cout << "[ok]   config file loaded, " << c.values.size() << " keys\n";
            }
        }
    }

    // 3. Combat-log path discovery. Not finding the game is not a failure.
    {
        const Discovery d = discover(wowRoot);
        if (d.foreverDir.empty()) {
            std::cout << "[info] WoW Forever folder not found; set --wow-root or BGM_WOW_ROOT\n";
        } else {
            std::cout << "[ok]   WoW Forever folder: " << d.foreverDir.string() << "\n";
            if (d.logs.empty()) {
                std::cout << "[info] no combat logs yet (enable logging in game with /combatlog)\n";
            } else {
                std::cout << "[ok]   " << d.logs.size() << " combat log(s), newest: "
                          << d.logs.front().filename().string() << "\n";
            }
            std::cout << "[info] addon snapshots found: " << d.snapshots.size() << "\n";
        }
    }

    std::cout << (failures ? "self-test FAILED" : "self-test PASSED") << "\n";
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    bool version = false, test = false;
    std::string wowRoot, configPath;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--version" || arg == "-v") {
            version = true;
        } else if (arg == "--self-test") {
            test = true;
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        } else if ((arg == "--wow-root" || arg == "--config") && i + 1 < argc) {
            (arg == "--wow-root" ? wowRoot : configPath) = argv[++i];
        } else {
            std::cerr << "unknown or incomplete option: " << arg << "\n";
            printUsage();
            return 2;
        }
    }

    if (version) {
        std::cout << "blackgrok-mountain " << kVersion << "\n";
        return 0;
    }
    if (test) return selfTest(wowRoot, configPath);

    printUsage();
    return 0;
}
