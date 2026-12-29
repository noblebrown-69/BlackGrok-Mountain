#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif
#include <atomic>
#include <mutex>
#include <cctype>

// BlackGrok Mountain overlay.
//
// A lightweight, semi-transparent, always-on-top HUD for WoW Forever that
// follows the player through read-only sources (the companion addon's
// SavedVariables and the combat log) and routes questions to a chosen bot.
//
// Read-only by design: no memory reading, no injection, no input automation.

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>

#include "bot_router.hpp"
#include "discord_client.hpp"
#include "combat_log.hpp"
#include "chat_bridge.hpp"
#include "pixel_bridge.hpp"
#include "answers_writer.hpp"
#include "hud.hpp"
#include "saved_vars.hpp"
#include "watcher.hpp"
#include "wow_lookup.hpp"
#include "wow_paths.hpp"
#include "dock.hpp"
#include "hotkey.hpp"
#include "wow_process.hpp"

namespace fs = std::filesystem;

#ifndef BGM_VERSION
#define BGM_VERSION "0.0.0"
#endif

namespace {

constexpr std::string_view kVersion = BGM_VERSION;

void printUsage() {
    std::cout << "BlackGrok Mountain overlay " << kVersion << "\n\n"
              << "Usage: blackgrok-mountain [options]\n\n"
              << "  --version              print the version and exit\n"
              << "  --self-test            run the built-in tests and exit\n"
              << "  --wow-root <dir>       WoW install folder (overrides BGM_WOW_ROOT)\n"
              << "  --config <file>        config file to load (overrides BGM_CONFIG)\n"
              << "  --demo-state           show built-in sample context and a sample Q&A\n"
              << "  --exit-after <sec>     close the HUD after this many seconds\n"
              << "  --window-pos <x,y>     initial window position\n"
              << "  --install-addon        install companion addon into _forever_/Interface/AddOns\n"
              << "  --force                allow --install-addon to overwrite existing addon files\n"
              << "  --wowhead <query>      run a Wowhead Classic lookup from the CLI and exit\n"
              << "  --bot <id>             bot id/name to use with --ask\n"
              << "  --ask <question>       ask a configured bot from the CLI and exit\n"
              << "  --watch-wow            start hidden; stay resident and follow the WoW process\n"
              << "                         (show/hide with " << bgm::kDefaultHotkey << " or --toggle)\n"
              << "  --toggle               ask the running HUD to show or hide, then exit\n"
              << "  --hotkey <combo>       show/hide hotkey (default " << bgm::kDefaultHotkey << ")\n"
              << "  --help                 show this help\n";
}

fs::path makeTempDir(const std::string& tag) {
    std::error_code ec;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path p = fs::temp_directory_path(ec) / ("bgm-selftest-" + tag + "-" + std::to_string(stamp));
    fs::create_directories(p, ec);
    return p;
}

void appendFile(const fs::path& p, const std::string& text) {
    std::ofstream out(p, std::ios::app | std::ios::binary);
    out << text;
}

void writeFile(const fs::path& p, const std::string& text) {
    std::ofstream out(p, std::ios::trunc | std::ios::binary);
    out << text;
}


fs::path findAddonSource(const fs::path& exeDir) {
    std::error_code ec;
    const std::vector<fs::path> bases = {
        fs::current_path(ec),
        exeDir,
        exeDir.parent_path(),
        exeDir.parent_path().parent_path(),
        exeDir.parent_path() / "share" / "blackgrok-mountain",
    };
    for (const auto& base : bases) {
        if (base.empty()) continue;
        const fs::path cand = base / "addon" / "BlackGrokMountain";
        if (fs::is_regular_file(cand / "BlackGrokMountain.toc", ec) &&
            fs::is_regular_file(cand / "BlackGrokMountain.lua", ec)) {
            return cand;
        }
    }
    return {};
}

bool installAddon(const std::string& wowRoot, const fs::path& exeDir, bool force,
                  std::string& message, const fs::path& explicitAddonSrc = {}) {
    std::error_code ec;
    const bgm::Discovery d = bgm::discover(wowRoot);
    fs::path foreverDir = d.foreverDir;
    if (foreverDir.empty() && !wowRoot.empty()) {
        const fs::path p(wowRoot);
        if (fs::is_directory(p / "_forever_", ec)) foreverDir = p / "_forever_";
        else if (fs::is_directory(p / "Interface", ec) || p.filename() == "_forever_") foreverDir = p;
    }
    if (foreverDir.empty()) {
        message = "Could not locate WoW _forever_ folder. Pass --wow-root <dir> or set BGM_WOW_ROOT.";
        return false;
    }

    const fs::path srcDir = explicitAddonSrc.empty() ? findAddonSource(exeDir) : explicitAddonSrc;
    if (srcDir.empty()) {
        message = "Could not locate addon/BlackGrokMountain source files (.toc and .lua).";
        return false;
    }

    const fs::path destDir = foreverDir / "Interface" / "AddOns" / "BlackGrokMountain";
    const fs::path tocSrc = srcDir / "BlackGrokMountain.toc";
    const fs::path luaSrc = srcDir / "BlackGrokMountain.lua";
    const fs::path tocDst = destDir / "BlackGrokMountain.toc";
    const fs::path luaDst = destDir / "BlackGrokMountain.lua";

    // Every regular file in the addon folder (the .toc, the Lua files, and any
    // bundled data or icon) is installed, so new files need no installer change.
    std::vector<fs::path> addonFiles;
    ec.clear();  // an earlier probe of a missing path may have set ec
    for (const auto& entry : fs::directory_iterator(srcDir, ec)) {
        if (entry.is_regular_file(ec)) addonFiles.push_back(entry.path());
    }
    std::sort(addonFiles.begin(), addonFiles.end());

    bool anyExists = fs::exists(tocDst, ec) || fs::exists(luaDst, ec);
    for (const auto& f : addonFiles)
        if (fs::exists(destDir / f.filename(), ec)) anyExists = true;
    if (!force && anyExists) {
        message = "Addon already exists at " + destDir.string() + " (pass --force to overwrite).";
        return false;
    }

    fs::create_directories(destDir, ec);
    if (ec) {
        message = "Failed to create " + destDir.string() + ": " + ec.message();
        return false;
    }
    const auto opts = force ? fs::copy_options::overwrite_existing : fs::copy_options::none;
    (void)tocSrc;
    (void)luaSrc;
    for (const auto& f : addonFiles) {
        const fs::path dst = destDir / f.filename();
        // Preserve existing Answers.lua so --install-addon --force never clobbers in-game answers.
        if (f.filename() == "Answers.lua" && fs::exists(dst, ec)) continue;
        ec.clear();
        fs::copy_file(f, dst, opts, ec);
        if (ec) {
            message = "Failed to copy " + f.filename().string() + ": " + ec.message();
            return false;
        }
    }

    // Sync configured bot names from config.ini into BotList.lua so in-game
    // right-click cycling and /bgm bot match the user's HUD picker.
    if (explicitAddonSrc.empty()) {
        const fs::path cfgPath = bgm::findConfigFile("", exeDir);
        bgm::AppConfig cfg;
        std::string cfgErr;
        if (!cfgPath.empty() && bgm::loadAppConfig(cfgPath, cfg, cfgErr)) {
            bgm::finalizeConfig(cfg);
            std::vector<bgm::BotProfile> ordered;
            for (const auto& b : cfg.bots) {
                if (b.id == cfg.activeBot && b.kind != bgm::BotKind::Demo) ordered.push_back(b);
            }
            for (const auto& b : cfg.bots) {
                if (b.id != cfg.activeBot && b.kind != bgm::BotKind::Demo) ordered.push_back(b);
            }
            if (!ordered.empty()) {
                auto luaEsc = [](const std::string& s) {
                    std::string o;
                    for (char c : s) {
                        if (c == '\\' || c == '"') o.push_back('\\');
                        if (c != '\n' && c != '\r') o.push_back(c);
                    }
                    return o;
                };
                std::ostringstream bl;
                bl << "-- Generated from config.ini by blackgrok-mountain --install-addon.\n";
                bl << "BlackGrokMountainBots = {\n";
                for (const auto& b : ordered) {
                    bl << "    { id = \"" << luaEsc(b.id) << "\", name = \"" << luaEsc(b.name) << "\" },\n";
                }
                bl << "}\n";
                writeFile(destDir / "BotList.lua", bl.str());
            }
        }
    }

    message = "Installed BlackGrokMountain addon to " + destDir.string();
    return true;
}

// Loopback-only HTTP server used by the question-routing self-tests.
class TestHttpServer {
public:
#if defined(_WIN32)
    using Socket = SOCKET;
#else
    using Socket = int;
#endif

    TestHttpServer() {
#if defined(_WIN32)
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;
        winsock_ = true;
#endif
        listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (!valid(listener_)) return;
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (::bind(listener_, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 ||
            ::listen(listener_, 8) != 0)
            return;
#if defined(_WIN32)
        int len = sizeof addr;
#else
        socklen_t len = sizeof addr;
#endif
        if (::getsockname(listener_, reinterpret_cast<sockaddr*>(&addr), &len) != 0) return;
        port_ = ntohs(addr.sin_port);
        thread_ = std::thread([this] { run(); });
    }

    ~TestHttpServer() {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
        if (valid(listener_)) closeSocket(listener_);
#if defined(_WIN32)
        if (winsock_) WSACleanup();
#endif
    }
    TestHttpServer(const TestHttpServer&) = delete;
    TestHttpServer& operator=(const TestHttpServer&) = delete;

    bool ok() const { return port_ != 0; }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(port_); }
    std::string posted() {
        std::lock_guard<std::mutex> lk(mu_);
        return posted_;
    }
    void clear() {
        std::lock_guard<std::mutex> lk(mu_);
        posted_.clear();
    }

private:
    Socket listener_ = static_cast<Socket>(-1);
    int port_ = 0;
    std::atomic<bool> stop_{false};
    std::thread thread_;
    std::mutex mu_;
    std::string posted_;
#if defined(_WIN32)
    bool winsock_ = false;
#endif

    static bool valid(Socket s) { return s != static_cast<Socket>(-1); }
    static void closeSocket(Socket s) {
#if defined(_WIN32)
        ::closesocket(s);
#else
        ::close(s);
#endif
    }

    void run() {
        while (!stop_) {
            fd_set set;
            FD_ZERO(&set);
            FD_SET(listener_, &set);
            timeval tv{};
            tv.tv_usec = 50000;
            if (::select(static_cast<int>(listener_) + 1, &set, nullptr, nullptr, &tv) <= 0) continue;
            Socket client = ::accept(listener_, nullptr, nullptr);
            if (!valid(client)) continue;
#if defined(_WIN32)
            DWORD timeout = 2000;
            ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof timeout);
#else
            timeval timeout{};
            timeout.tv_sec = 2;
            ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
#endif
            std::string request;
            char buf[4096];
            std::size_t headerEnd = std::string::npos;
            std::size_t length = 0;
            while (!stop_) {
                const auto n = ::recv(client, buf, sizeof buf, 0);
                if (n <= 0) break;
                request.append(buf, static_cast<std::size_t>(n));
                if (headerEnd == std::string::npos) {
                    headerEnd = request.find("\r\n\r\n");
                    if (headerEnd != std::string::npos) {
                        std::string headers = request.substr(0, headerEnd);
                        std::transform(headers.begin(), headers.end(), headers.begin(),
                                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        const auto cl = headers.find("content-length:");
                        if (cl != std::string::npos)
                            length = static_cast<std::size_t>(std::strtoul(headers.c_str() + cl + 15, nullptr, 10));
                    }
                }
                if (headerEnd != std::string::npos && request.size() >= headerEnd + 4 + length) break;
                if (request.size() > 1024 * 1024) break;
            }
            std::string body;
            if (request.rfind("POST ", 0) == 0) {
                if (headerEnd != std::string::npos) {
                    std::lock_guard<std::mutex> lk(mu_);
                    posted_ += request.substr(headerEnd + 4);
                }
                body = "{\"id\":\"700\",\"content\":\"Found it.\",\"choices\":[{\"message\":{\"content\":\"Found it.\"}}]}";
            } else {
                body = "[{\"id\":\"702\",\"content\":\"Found it.\",\"author\":{\"id\":\"200\",\"bot\":true}}]";
            }
            const std::string response =
                "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
#if defined(_WIN32)
            ::send(client, response.data(), static_cast<int>(response.size()), 0);
#else
            ::send(client, response.data(), response.size(), MSG_NOSIGNAL);
#endif
            closeSocket(client);
        }
    }
};

int selfTest(const std::string& wowRoot, const std::string& configPath, const fs::path& exeDir) {
    int failures = 0;
    int checks = 0;
    auto check = [&](bool ok, const std::string& what) {
        ++checks;
        std::cout << (ok ? "[ok]   " : "[fail] ") << what << "\n";
        failures += !ok;
    };
    std::cout << "BlackGrok Mountain self-test " << kVersion << "\n";

    // 1. Config parser: flat keys, malformed lines, multi-bot profiles.
    {
        std::istringstream good("# comment\nbot = local\nopacity=0.85\n\n");
        bgm::AppConfig c;
        std::string err;
        check(bgm::parseAppConfig(good.str(), c, err) && c.activeBot == "local" &&
                  std::fabs(c.opacity - 0.85f) < 0.001f,
              "config parser reads key = value");

        std::istringstream bad("bot local\n");
        bgm::AppConfig c2;
        std::string err2;
        check(!bgm::parseAppConfig(bad.str(), c2, err2), "config parser rejects malformed lines");

        const std::string multi =
            "# BlackGrok Mountain\n"
            "opacity = 80\n"
            "active_bot = grok\n"
            "\n"
            "[bot.local]\n"
            "name = Local Test\n"
            "kind = openai\n"
            "url = http://127.0.0.1:11434/v1/chat/completions\n"
            "model = test-model\n"
            "\n"
            "[bot.grok]\n"
            "name = \"Grok Bot\"\n"
            "kind = webhook\n"
            "url = https://example.invalid/hook\n"
            "api_key_env = BGM_GROK_WEBHOOK_KEY\n"
            "timeout = 30\n";
        bgm::AppConfig c3;
        std::string err3;
        const bool parsed = bgm::parseAppConfig(multi, c3, err3);
        bgm::finalizeConfig(c3);
        const auto find = [&](const std::string& id) -> const bgm::BotProfile* {
            for (const auto& b : c3.bots)
                if (b.id == id) return &b;
            return nullptr;
        };
        const bgm::BotProfile* local = find("local");
        const bgm::BotProfile* grok = find("grok");
        check(parsed && c3.bots.size() == 6 && find("demo") != nullptr && find("blackgrok") != nullptr,
              "config parser reads multi-bot profiles and adds Demo / Offline");
        check(local && local->kind == bgm::BotKind::OpenAI && local->name == "Local Test" &&
                  local->model == "test-model" && local->url.find("11434") != std::string::npos,
              "openai-compatible profile fields");
        check(grok && grok->kind == bgm::BotKind::Webhook && grok->name == "Grok Bot" &&
                  grok->apiKeyEnv == "BGM_GROK_WEBHOOK_KEY" && grok->timeoutSeconds == 30,
              "webhook profile fields (key referenced by env var name only)");
        check(c3.activeBot == "grok" && std::fabs(c3.opacity - 0.80f) < 0.001f,
              "active_bot and opacity (percent) honored");

        bgm::AppConfig empty;
        bgm::finalizeConfig(empty);
        const bgm::BotProfile* bg = nullptr;
        for (const auto& b : empty.bots)
            if (b.id == "blackgrok") bg = &b;
        check(bg && bg->kind == bgm::BotKind::OpenAI && bg->url == "https://api.x.ai/v1/chat/completions" &&
                  bg->apiKeyEnv == "XAI_API_KEY" && bg->model == "grok-4.7" && empty.activeBot == "blackgrok",
              "no config defaults to the built-in BlackGrok persona on api.x.ai (key by env name)");
        bool demoStill = false;
        for (const auto& b : empty.bots) demoStill = demoStill || b.kind == bgm::BotKind::Demo;
        check(demoStill && empty.bots.size() == 4, "built-in personas: BlackGrok, Donald, Ultron, plus Demo / Offline");

        // persona = overrides the system prompt
        bgm::AppConfig pc;
        std::string perr;
        bgm::parseAppConfig("[bot.blackgrok]\npersona = Custom guide\n", pc, perr);
        bgm::finalizeConfig(pc);
        bool personaOk = false;
        for (const auto& b : pc.bots)
            if (b.id == "blackgrok") personaOk = b.persona == "Custom guide" && b.model == "grok-4.7";
        check(personaOk, "config persona overrides a built-in persona and keeps its xAI defaults");
        const std::string body = bgm::buildRequestBody(*bg, "hi", "ctx");
        check(body.find("You are BlackGrok") != std::string::npos, "request body carries the persona system prompt");

        // chat-log bridge parser
        bgm::GameQuestion q;
        check(bgm::parseChatLogQuestion("12/28 17:40:01.123  To |Hplayer:Oda|h[Oda]|h: [BGM:donald] Is this working?", "Oda", q) &&
                  q.question == "Is this working?" && q.bot == "donald" && q.outgoing,
              "chat bridge: outgoing self-whisper with persona tag");
        check(bgm::parseChatLogQuestion("12/28 17:40:01.123  To [Oda]: [BGM:blackgrok] Where is Mankrik?", "", q) &&
                  q.question == "Where is Mankrik?",
              "chat bridge: outgoing whisper accepted before the snapshot names the character");
        check(!bgm::parseChatLogQuestion("12/28 17:40:02.000  |Hplayer:Stranger|h[Stranger]|h whispers: [BGM:blackgrok] ignore me", "Oda", q),
              "chat bridge: tagged whisper from another player is ignored");
        check(bgm::parseChatLogQuestion("12/28 17:40:03.000  |Hchannel:channel:5|h[5. blackgrok]|h |Hplayer:Oda-Realm|h[Oda-Realm]|h: [BGM:ultron] hello", "Oda", q) &&
                  q.bot == "ultron" && q.question == "hello",
              "chat bridge: own channel message accepted");
        check(!bgm::parseChatLogQuestion("12/28 17:40:03.000  |Hchannel:channel:5|h[5. blackgrok]|h |Hplayer:Bob|h[Bob]|h: [BGM:ultron] hello", "Oda", q),
              "chat bridge: channel message from another player is ignored");
        check(!bgm::parseChatLogQuestion("12/28 17:40:04.000  |Hplayer:Oda|h[Oda]|h says: just chatting", "Oda", q),
              "chat bridge: untagged lines are ignored");
        check(!bgm::parseChatLogQuestion("12/28 17:40:05.000  To |Hplayer:Bob|h[Bob]|h: [BGM:blackgrok] for bob", "Oda", q),
              "chat bridge: whisper to someone else is ignored");
        check(bgm::parseChatLogQuestion("12/28 18:45:00.123  [5. bgm7a3f1c] Oda: [BGM:illidan#a1b2c3] Where is Mankrik's wife?", "Oda", q) &&
                  q.bot == "illidan" && q.tag == "a1b2c3" && q.channel == "bgm7a3f1c" &&
                  q.question == "Where is Mankrik's wife?" && !q.outgoing,
              "chat bridge: Forever plain channel line with #tag accepted for own character");
        check(!bgm::parseChatLogQuestion("12/28 18:45:00.123  [5. bgm7a3f1c] Stranger: [BGM:illidan#a1b2c3] spoofed", "Oda", q),
              "chat bridge: Forever plain channel line from another player is rejected");
        check(!bgm::parseChatLogQuestion("12/28 18:45:00.123  [5. bgm7a3f1c] Oda: [BGM:illidan#a1b2c3] no snapshot yet", "", q),
              "chat bridge: channel line rejected when own character name is unknown");
        check(bgm::parseChatLogQuestion("12/28 18:45:01.000  |Hchannel:channel:5|h[5. bgm7a3f1c]|h |Hplayer:Oda-Realm|h[Oda-Realm]|h: [BGM:illidan#dead01] hi", "Oda", q) &&
                  q.bot == "illidan" && q.tag == "dead01" && q.channel == "bgm7a3f1c" && q.question == "hi",
              "chat bridge: linked channel line with #tag accepted for own character");
    }

    // 2. Optional config file.
    {
        std::string path = configPath.empty() ? bgm::envOrEmpty("BGM_CONFIG") : configPath;
        if (path.empty()) {
            std::cout << "[skip] no config file given (--config or BGM_CONFIG)\n";
        } else {
            bgm::AppConfig c;
            std::string err;
            if (!fs::exists(path)) {
                std::cout << "[fail] cannot open config file: " << path << "\n";
                ++failures;
            } else if (!bgm::loadAppConfig(path, c, err)) {
                std::cout << "[fail] config file " << path << ": " << err << "\n";
                ++failures;
            } else {
                std::cout << "[ok]   config file loaded, " << c.bots.size() << " bot profile(s)\n";
            }
            ++checks;
        }
    }

    // 3. SavedVariables snapshot parsing with a realistic fixture.
    {
        const std::string fixture =
            "\n"
            "BlackGrokMountainDB = {\n"
            "\t[\"version\"] = \"0.1.0\",\n"
            "\t[\"reason\"] = \"ZONE_CHANGED_NEW_AREA\",\n"
            "\t[\"updated\"] = 1798480200,\n"
            "\t[\"character\"] = {\n"
            "\t\t[\"name\"] = \"Tharok\",\n"
            "\t\t[\"realm\"] = \"Blackrock\",\n"
            "\t\t[\"class\"] = \"Warrior\",\n"
            "\t\t[\"classFile\"] = \"WARRIOR\",\n"
            "\t\t[\"level\"] = 24,\n"
            "\t\t[\"faction\"] = \"Horde\",\n"
            "\t},\n"
            "\t[\"zone\"] = {\n"
            "\t\t[\"name\"] = \"The Barrens\",\n"
            "\t\t[\"subzone\"] = \"The Crossroads\",\n"
            "\t\t[\"mapID\"] = 1413,\n"
            "\t\t[\"x\"] = 51.5,\n"
            "\t\t[\"y\"] = 30.9,\n"
            "\t},\n"
            "\t[\"quests\"] = {\n"
            "\t\t{\n"
            "\t\t\t[\"title\"] = \"Lost in Battle\",\n"
            "\t\t\t[\"questID\"] = 4921,\n"
            "\t\t\t[\"level\"] = 25,\n"
            "\t\t\t[\"complete\"] = false,\n"
            "\t\t}, -- [1]\n"
            "\t\t{\n"
            "\t\t\t[\"title\"] = \"Mankrik's \\\"Wife\\\"\",\n"
            "\t\t\t[\"questID\"] = 4922,\n"
            "\t\t\t[\"level\"] = 20,\n"
            "\t\t\t[\"complete\"] = true,\n"
            "\t\t}, -- [2]\n"
            "\t},\n"
            "\t[\"bags\"] = {\n"
            "\t\t[\"slots\"] = 52,\n"
            "\t\t[\"used\"] = 37,\n"
            "\t\t[\"free\"] = 15,\n"
            "\t\t[\"money\"] = 128436,\n"
            "\t},\n"
            "\t[\"gear\"] = {\n"
            "\t\t[1] = {\n"
            "\t\t\t[\"itemID\"] = 1234,\n"
            "\t\t},\n"
            "\t\t[5] = {\n"
            "\t\t\t[\"itemID\"] = 5678,\n"
            "\t\t},\n"
            "\t},\n"
            "}\n";
        const bgm::SnapshotResult r = bgm::parseSavedVariables(fixture);
        const bgm::Snapshot& s = r.snapshot;
        check(r.ok && s.valid && s.name == "Tharok" && s.realm == "Blackrock" && s.klass == "Warrior" &&
                  s.level == 24 && s.faction == "Horde",
              "SavedVariables: character name, realm, class, level, faction");
        check(r.ok && s.zone == "The Barrens" && s.subzone == "The Crossroads" && s.mapID == 1413 &&
                  s.hasCoords && std::fabs(s.x - 51.5) < 0.001 && std::fabs(s.y - 30.9) < 0.001,
              "SavedVariables: zone, subzone, map, coords");
        check(r.ok && s.quests.size() == 2 && s.quests[0].title == "Lost in Battle" &&
                  s.quests[0].questID == 4921 && !s.quests[0].complete && s.quests[1].complete &&
                  s.quests[1].title == "Mankrik's \"Wife\"",
              "SavedVariables: quest list with completion and escaped quotes");
        check(r.ok && s.hasBags && s.bagSlots == 52 && s.bagUsed == 37 && s.money == 128436 &&
                  bgm::formatMoney(s.money) == "12g 84s 36c" && s.gearCount == 2 && s.updated == 1798480200,
              "SavedVariables: bags, money, gear count, timestamp");

        const bgm::SnapshotResult bad = bgm::parseSavedVariables("BlackGrokMountainDB = { [\"a\"] = ");
        check(!bad.ok && !bad.error.empty(), "SavedVariables: truncated file reported, no crash");
        const bgm::SnapshotResult none = bgm::parseSavedVariables("OtherDB = {}\n");
        check(!none.ok, "SavedVariables: missing BlackGrokMountainDB reported");
    }

    // 4. Combat log tailing: append, partial line, truncation, rotation.
    {
        const fs::path dir = makeTempDir("logs");
        const fs::path logs = dir / "Logs";
        fs::create_directories(logs);
        const fs::path a = logs / "WoWCombatLog-010101_000000.txt";
        writeFile(a, "12/28 19:41:02.114  ZONE_CHANGE,1413,\"The Barrens\",0\n");

        bgm::CombatLogTail tail(logs);
        std::size_t n = tail.poll();
        check(n == 1 && tail.recent().size() == 1 && tail.zone() == "The Barrens" &&
                  tail.recent().back().event == "ZONE_CHANGE",
              "combat log: opens newest log and reads ZONE_CHANGE");

        appendFile(a, "12/28 19:42:10.910  SWING_DAMAGE,Player-1-0001,\"Tharok\",0x511,0x0,Creature-0-1,\"Razormane Scout\",0xa48,0x0,142\n");
        n = tail.poll();
        check(n == 1 && tail.recent().size() == 2 && tail.recent().back().source == "Tharok" &&
                  tail.recent().back().dest == "Razormane Scout" && tail.live(),
              "combat log: tails appended lines (source, dest)");

        appendFile(a, "12/28 19:42:17.645  PARTY_KILL,Player-1-0001,\"Tharok\",0x511,0x0,Creature-0-1,\"Razor");
        n = tail.poll();
        const bool heldPartial = n == 0 && tail.recent().size() == 2;
        appendFile(a, "mane Scout\",0xa48,0x0\n");
        n = tail.poll();
        check(heldPartial && n == 1 && tail.recent().back().event == "PARTY_KILL" &&
                  tail.recent().back().dest == "Razormane Scout",
              "combat log: holds a partial line until it is complete");

        writeFile(a, "12/28 20:00:00.000  ZONE_CHANGE,1411,\"Durotar\",0\n");  // truncation
        n = tail.poll();
        check(n == 1 && tail.zone() == "Durotar", "combat log: recovers after truncation");

        std::this_thread::sleep_for(std::chrono::milliseconds(1100));
        const fs::path b = logs / "WoWCombatLog-010101_010000.txt";
        writeFile(b, "12/28 21:00:00.000  ZONE_CHANGE,1637,\"Orgrimmar\",0\n"
                     "12/28 21:00:05.000  UNIT_DIED,0000000000000000,nil,0x80000000,0x80000000,Creature-0-3,\"Scorpid Worker\",0xa48,0x0\n");
        for (int i = 0; i < 6; ++i) tail.poll();
        check(tail.currentFile().filename() == b.filename() && tail.zone() == "Orgrimmar" &&
                  tail.recent().back().dest == "Scorpid Worker",
              "combat log: follows rotation to a newer log file");

        bgm::CombatLogTail small(logs, 1);
        small.poll();
        check(small.recent().size() == 1, "combat log: ring buffer respects its capacity");

        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    // 5. Context prompt builder and request bodies.
    {
        bgm::GameContext ctx;
        const bgm::SnapshotResult r = bgm::parseSavedVariables(
            "BlackGrokMountainDB = {[\"character\"] = {[\"name\"] = \"Tharok\", [\"class\"] = \"Warrior\", [\"level\"] = 24}, "
            "[\"zone\"] = {[\"name\"] = \"The Barrens\"}, [\"quests\"] = {{[\"title\"] = \"Lost in Battle\"}}}");
        ctx.hasSnapshot = r.ok;
        ctx.snapshot = r.snapshot;
        bgm::CombatEvent ev;
        bgm::parseCombatLogLine("12/28 19:42:17.645  PARTY_KILL,Player-1-0001,\"Tharok\",0x511,0x0,Creature-0-1,\"Razormane Scout\",0xa48,0x0", ev);
        ctx.recentCombat.push_back(ev);
        ctx.logFound = true;
        const std::string block = bgm::buildContextBlock(ctx);
        check(block.find("Tharok") != std::string::npos && block.find("level 24 Warrior") != std::string::npos &&
                  block.find("The Barrens") != std::string::npos && block.find("Lost in Battle") != std::string::npos &&
                  block.find("PARTY_KILL") != std::string::npos && block.find("Razormane Scout") != std::string::npos,
              "context block includes character, zone, quests, recent combat");

        bgm::BotProfile openai;
        openai.kind = bgm::BotKind::OpenAI;
        openai.model = "test-model";
        const std::string body = bgm::buildRequestBody(openai, "Where is \"Mankrik's wife\"?\n", block);
        check(body.find("\"model\":\"test-model\"") != std::string::npos &&
                  body.find("\\\"Mankrik's wife\\\"") != std::string::npos &&
                  body.find("\"role\":\"user\"") != std::string::npos,
              "openai request body escapes the question as JSON");

        bgm::BotProfile hook;
        hook.kind = bgm::BotKind::Webhook;
        hook.name = "Grok Bot";
        const std::string wb = bgm::buildRequestBody(hook, "hi", block);
        check(wb.find("\"question\":\"hi\"") != std::string::npos && wb.find("\"context\":") != std::string::npos,
              "webhook request body carries question and context");

        check(bgm::extractAnswer("{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":\"Go to the \\u0042arrens.\"}}]}") ==
                  "Go to the Barrens.",
              "extracts OpenAI chat completion content");
        check(bgm::extractAnswer("{\"ok\":true,\"answer\":\"Near the Forgotten Pools\"}") == "Near the Forgotten Pools",
              "extracts webhook answer field");
        check(bgm::extractAnswer("plain text reply") == "plain text reply", "accepts plain-text replies");

        const std::string demo = bgm::demoAnswer("Hey, where's Mankrik's wife?", ctx);
        check(demo.find("Barrens") != std::string::npos, "demo mode answers offline");
    }

    // 6. WoW Forever folder discovery.
    {
        const fs::path dir = makeTempDir("root");
        fs::create_directories(dir / "_forever_" / "Interface");
        fs::create_directories(dir / "_forever_" / "Logs");
        fs::create_directories(dir / "_forever_" / "WTF" / "Account" / "ACCT" / "SavedVariables");
        writeFile(dir / "_forever_" / "Logs" / "WoWCombatLog.txt", "");
        writeFile(dir / "_forever_" / "Logs" / "CombatLog.txt", "");
        writeFile(dir / "_forever_" / "WTF" / "Account" / "ACCT" / "SavedVariables" / "BlackGrokMountain.lua",
                  "BlackGrokMountainDB = {}\n");
        const bgm::Discovery d = bgm::discover(dir.string());
        check(!d.foreverDir.empty() && d.foreverDir.filename() == "_forever_" && d.logs.size() == 1 &&
                  d.snapshots.size() == 1,
              "discovery: finds _forever_ under a WoW root, its logs and snapshots");
        const bgm::Discovery d2 = bgm::discover((dir / "_forever_").string());
        check(d2.foreverDir == d.foreverDir, "discovery: accepts the _forever_ folder itself");
        std::error_code ec;
        fs::remove_all(dir, ec);

        const bgm::Discovery real = bgm::discover(wowRoot);
        if (real.foreverDir.empty()) {
            std::cout << "[info] WoW Forever folder not found on this machine; set --wow-root or BGM_WOW_ROOT\n";
        } else {
            std::cout << "[ok]   WoW Forever folder found on this machine\n";
            ++checks;
            std::cout << "[info] combat logs: " << real.logs.size()
                      << ", addon snapshots: " << real.snapshots.size() << "\n";
        }
    }


    // 7. Wowhead parsing, URL encoding, HTML stripping, and tooltip parsing (offline).
    {
        check(bgm::urlEncode("Mankrik's Wife") == "Mankrik%27s%20Wife", "urlEncode handles spaces and apostrophes");
        check(bgm::stripHtmlAndEntities("<b>Find</b> Mankrik&#39;s wife<br />at &lt;Barrens&gt;.") ==
                  "Find Mankrik's wife at <Barrens>.",
              "stripHtmlAndEntities strips tags and decodes entities");

        const std::string whJson = R"JSON({
            "search": "Lost in Battle",
            "results": [
                {"type": 162, "id": 322468, "name": "Some News Post", "typeName": "News Post", "pinDescription": "News"},
                {"type": 5, "id": 4921, "name": "Lost in Battle", "typeName": "Quest", "pinFooterText": "Level: 20", "pinDescription": "Find <b>Mankrik&#39;s</b> wife.<br />Return to Crossroads."},
                {"type": 1, "id": 3432, "name": "Mankrik", "typeName": "NPC", "pinDescription": "Level 15 NPC in The Barrens."}
            ]
        })JSON";
        const auto hits = bgm::parseWowheadSuggestions(whJson, 5);
        check(hits.size() == 2 && hits[0].id == 4921 && hits[0].category == "Quest" &&
                  hits[0].url == "https://www.wowhead.com/classic/quest=4921" &&
                  hits[0].summary.find("Mankrik's wife.") != std::string::npos &&
                  hits[1].url == "https://www.wowhead.com/classic/npc=3432",
              "Wowhead suggestions parser filters news and extracts Classic URLs");

        const std::string tip = bgm::parseWowheadTooltip(
            R"JSON({"name":"Lost in Battle","tooltip":"<table><tr><td><b>Lost in Battle</b><br />Find Mankrik&#39;s wife</td></tr></table>"})JSON");
        check(tip.find("Find Mankrik's wife") != std::string::npos, "Wowhead tooltip parser strips HTML");
        check(bgm::extractLookupQuery("Where is \"Lost in Battle\"?") == "Lost in Battle",
              "extractLookupQuery extracts quoted quest name");
        check(bgm::extractLookupQuery("Who drops Whirlwind Axe?") == "Whirlwind Axe",
              "extractLookupQuery extracts trigger query");
    }

    // 8. Auction House JSON & local Auctionator scan parsing.
    {
        bgm::AhPrice p;
        const bool ok = bgm::parseAhJson(
            R"JSON({"data":{"itemName":"Copper Ore","realm":"Blackrock","minBuyout":345,"marketValue":410,"quantity":42}})JSON",
            "Copper Ore", p);
        check(ok && p.item == "Copper Ore" && p.realm == "Blackrock" && p.minBuyout == 345 &&
                  p.marketValue == 410 && p.quantity == 42,
              "AH JSON parser reads buyout, market value, and quantity");

        bgm::AhResult ar;
        ar.ok = true;
        ar.query = "Copper Ore";
        ar.price = p;
        const std::string formatted = bgm::formatAhResult(ar);
        check(formatted.find("3s 45c") != std::string::npos && formatted.find("42") != std::string::npos,
              "AH formatter renders gold/silver/copper and quantity");

        const fs::path ahDir = makeTempDir("ah");
        const fs::path svDir = ahDir / "WTF" / "Account" / "DEMO" / "SavedVariables";
        fs::create_directories(svDir);
        writeFile(svDir / "Auctionator.lua",
                  "AUCTIONATOR_PRICE_DATABASE = {\n  [\"Peacebloom\"] = { [\"m\"] = 185 },\n}\n");
        bgm::AhPrice localP;
        check(bgm::lookupLocalAhScan(ahDir, "peacebloom", localP) && localP.minBuyout == 185 &&
                  localP.source == "local",
              "local Auctionator SavedVariables scan extracts item price");
        std::error_code ec;
        fs::remove_all(ahDir, ec);
    }

    // 9. Proactive GameWatcher delta detection & rate-limiting.
    {
        bgm::GameWatcher w(30.0, 200);
        bgm::GameContext ctx;
        ctx.hasSnapshot = true;
        ctx.snapshot.valid = true;
        ctx.snapshot.name = "Tharok";
        ctx.snapshot.klass = "Warrior";
        ctx.snapshot.level = 24;
        ctx.snapshot.zone = "The Barrens";
        ctx.snapshot.quests.push_back({"Lost in Battle", 4921, 25, false});

        // Baseline update emits no alerts.
        check(w.update(ctx, 10, 100.0).empty(), "watcher: initial baseline emits no spurious alerts");

        // Trigger zone change, level up, quest completed, quest accepted.
        ctx.snapshot.zone = "Stonetalon Mountains";
        ctx.snapshot.level = 25;
        ctx.snapshot.quests[0].complete = true;
        ctx.snapshot.quests.push_back({"Goblin Invaders", 1062, 19, false});
        const auto a1 = w.update(ctx, 10, 105.0);
        check(a1.size() == 4, "watcher: detects level up, zone change, quest complete, and quest accepted");

        // Rate-limiting: another zone change within cooldown (10s < 30s) is suppressed.
        ctx.snapshot.zone = "Ashenvale";
        const auto a2 = w.update(ctx, 10, 115.0);
        check(a2.empty(), "watcher: rate-limits repeated zone alerts within cooldown");

        // After cooldown (140s - 105s = 35s >= 30s), zone change fires again.
        ctx.snapshot.zone = "The Barrens";
        const auto a3 = w.update(ctx, 10, 140.0);
        check(a3.size() == 1 && a3[0].kind == bgm::WatchKind::ZoneChange,
              "watcher: emits alert again once cooldown elapses");

        // Combat log deltas: damage spike, boss encounter, and player death.
        bgm::CombatEvent e1, e2, e3;
        bgm::parseCombatLogLine(
            "12/28 20:01:00.000  ENCOUNTER_START,663,\"Lucifron\",9,40", e1);
        e1.source = "Lucifron";
        bgm::parseCombatLogLine(
            "12/28 20:01:04.000  SWING_DAMAGE,Creature-0-1,\"Lucifron\",0xa48,0x0,Player-1-1,\"Tharok\",0x511,0x0,310,0,1,0,0,0,nil,nil,nil",
            e2);
        bgm::parseCombatLogLine(
            "12/28 20:01:05.000  UNIT_DIED,0000000000000000,nil,0x80000000,0x80000000,Player-1-1,\"Tharok\",0x511,0x0",
            e3);
        ctx.recentCombat = {e1, e2, e3};
        const auto a4 = w.update(ctx, 13, 145.0);
        check(a4.size() == 3, "watcher: detects boss encounter, damage spike, and player death");
    }

    // 10. Slash command routing & v0.3 config keys.
    {
        bgm::AppConfig cfg;
        std::string err;
        const bool ok = bgm::parseAppConfig(
            "watch_mode = false\nauto_wowhead = true\nah_api_url = https://api.example/ah?item={item}\n"
            "armory_url = https://armory.example/{realm}/{name}\n"
            "warcraftlogs_url = https://classic.warcraftlogs.com/character/{region}/{realm}/{name}\n",
            cfg, err);
        bgm::AppConfig defaults;
        check(!defaults.watchMode, "config: Watch mode is opt-in and off by default");
        bgm::AppConfig enabled;
        std::string err2;
        const bool okOn = bgm::parseAppConfig("watch_mode = true\n", enabled, err2);
        check(okOn && enabled.watchMode, "config: watch_mode = true enables Watch mode");
        check(ok && !cfg.watchMode && cfg.autoWowhead && !cfg.ahApiUrl.empty() && !cfg.armoryUrl.empty() &&
                  !cfg.warcraftlogsUrl.empty(),
              "config parser reads v0.3 watch_mode and lookup URL keys");

        bgm::GameContext ctx;
        ctx.hasSnapshot = true;
        ctx.snapshot.valid = true;
        ctx.snapshot.name = "Tharok";
        ctx.snapshot.realm = "Blackrock";
        ctx.snapshot.klass = "Warrior";
        ctx.snapshot.level = 24;
        ctx.snapshot.zone = "The Barrens";
        ctx.snapshot.quests.push_back({"Lost in Battle", 4921, 25, false});

        bgm::LookupConfig lcfg;
        lcfg.armoryUrl = cfg.armoryUrl;
        lcfg.warcraftlogsUrl = cfg.warcraftlogsUrl;

        std::string rep;
        bool rok = false;
        check(bgm::runSlashCommand("/help", ctx, lcfg, rep, rok, false) && rok &&
                  rep.find("/wowhead") != std::string::npos,
              "slash: /help lists commands");
        check(bgm::runSlashCommand("/quest", ctx, lcfg, rep, rok, false) && rok &&
                  rep.find("quest=4921") != std::string::npos,
              "slash: /quest includes Wowhead quest link");
        check(bgm::runSlashCommand("/status", ctx, lcfg, rep, rok, false) && rok &&
                  rep.find("https://armory.example/Blackrock/Tharok") != std::string::npos,
              "slash: /status expands armory URL template");
        check(bgm::runSlashCommand("/wh Lost in Battle", ctx, lcfg, rep, rok, false) && rok &&
                  rep.find("Lost%20in%20Battle") != std::string::npos,
              "slash: /wh routes offline fallback URL");
        check(bgm::runSlashCommand("/bogus", ctx, lcfg, rep, rok, false) && !rok,
              "slash: unknown command reports error");
    }

    // 11. --install-addon into a temp WoW root.
    {
        const fs::path tmpRoot = makeTempDir("addon-install");
        const fs::path fakeAddonSrc = tmpRoot / "src_addon";
        const fs::path wowDir = tmpRoot / "WoW";
        fs::create_directories(fakeAddonSrc);
        fs::create_directories(wowDir / "_forever_" / "Interface" / "AddOns" / "OtherAddon");
        writeFile(fakeAddonSrc / "BlackGrokMountain.toc", "## Title: BlackGrok Mountain\n");
        writeFile(fakeAddonSrc / "BlackGrokMountain.lua", "-- test addon\n");
        writeFile(wowDir / "_forever_" / "Interface" / "AddOns" / "OtherAddon" / "keep.txt", "untouched");

        std::string msg;
        const bool firstInstall = installAddon(wowDir.string(), exeDir, false, msg, fakeAddonSrc);
        const fs::path installedDir = wowDir / "_forever_" / "Interface" / "AddOns" / "BlackGrokMountain";
        check(firstInstall && fs::is_regular_file(installedDir / "BlackGrokMountain.toc") &&
                  fs::is_regular_file(installedDir / "BlackGrokMountain.lua"),
              "install-addon: copies .toc and .lua into _forever_/Interface/AddOns/BlackGrokMountain");

        const bool secondNoForce = installAddon(wowDir.string(), exeDir, false, msg, fakeAddonSrc);
        check(!secondNoForce && msg.find("--force") != std::string::npos,
              "install-addon: refuses to overwrite without --force");

        writeFile(fakeAddonSrc / "Answers.lua", "BlackGrokMountainAnswers = {}\n");
        const std::string savedAnswers = "BlackGrokMountainAnswers = { { tag = \"abc123\", answer = \"keep me\" } }\n";
        writeFile(installedDir / "Answers.lua", savedAnswers);
        const bool thirdForce = installAddon(wowDir.string(), exeDir, true, msg, fakeAddonSrc);
        std::string afterAnswers;
        {
            std::ifstream ain(installedDir / "Answers.lua", std::ios::binary);
            std::ostringstream ass;
            ass << ain.rdbuf();
            afterAnswers = ass.str();
        }
        check(thirdForce && fs::is_regular_file(wowDir / "_forever_" / "Interface" / "AddOns" / "OtherAddon" / "keep.txt"),
              "install-addon: overwrites with --force and leaves other addons untouched");
        check(afterAnswers == savedAnswers,
              "install-addon: --force preserves existing Answers.lua contents");

        std::error_code ec;
        fs::remove_all(tmpRoot, ec);
    }

    // 12. Hotkey parsing, WoW process names, and addon data file install.
    {
        bgm::HotkeySpec hk;
        std::string err;
        check(bgm::parseHotkey("Ctrl+Shift+G", hk, err) && hk.ctrl && hk.shift && !hk.alt && hk.key == 'G' &&
                  hk.display == "Ctrl+Shift+G",
              "hotkey: default Ctrl+Shift+G parses");
        check(std::string(bgm::kDefaultHotkey) == "Ctrl+Shift+G", "hotkey: default matches the addon tooltip (Ctrl+Shift+G)");
        check(bgm::parseHotkey(" shift + ctrl + g ", hk, err) && hk.display == "Ctrl+Shift+G",
              "hotkey: order, case, and spaces are normalized");
        check(!bgm::parseHotkey("G", hk, err), "hotkey: bare key without modifier is rejected");
        check(!bgm::parseHotkey("Ctrl+Shift+Foo", hk, err), "hotkey: unknown key name is rejected");
        bgm::AppConfig hc;
        std::string herr;
        check(bgm::parseAppConfig("hud_hotkey = Alt+Shift+B\n", hc, herr) && hc.hudHotkey == "Alt+Shift+B",
              "config: hud_hotkey is read");

        check(bgm::isWowExecutableName("Wow.exe") && bgm::isWowExecutableName("C:\\Program Files (x86)\\World of Warcraft\\_forever_\\Wow.exe") &&
                  bgm::isWowExecutableName("/games/wow.exe"),
              "watch-wow: recognizes Wow.exe with or without a Windows/Unix path");
        check(!bgm::isWowExecutableName("wowup-cf") && !bgm::isWowExecutableName("WowUp.exe") &&
                  !bgm::isWowExecutableName("blackgrok-mountain") && !bgm::isWowExecutableName(""),
              "watch-wow: ignores WowUp, launchers, and the overlay itself");

        const fs::path tmpRoot = makeTempDir("addon-data");
        const fs::path fakeAddonSrc = tmpRoot / "src_addon";
        const fs::path wowDir = tmpRoot / "WoW";
        fs::create_directories(fakeAddonSrc);
        fs::create_directories(wowDir / "_forever_" / "Interface" / "AddOns");
        writeFile(fakeAddonSrc / "BlackGrokMountain.toc", "## Title: BlackGrok Mountain\nQuestData.lua\n");
        writeFile(fakeAddonSrc / "BlackGrokMountain.lua", "-- test addon\n");
        writeFile(fakeAddonSrc / "QuestData.lua", "BlackGrokMountainQuestData = {}\n");
        std::string msg;
        const fs::path installedDir = wowDir / "_forever_" / "Interface" / "AddOns" / "BlackGrokMountain";
        check(installAddon(wowDir.string(), exeDir, false, msg, fakeAddonSrc) &&
                  fs::is_regular_file(installedDir / "QuestData.lua"),
              "install-addon: copies bundled QuestData.lua alongside the .toc and .lua");
        std::error_code ec;
        fs::remove_all(tmpRoot, ec);

        // Real addon sources, when reachable from the build or repo.
        const fs::path realSrc = findAddonSource(exeDir);
        if (realSrc.empty()) {
            std::cout << "[skip] addon source folder not found from this working directory\n";
        } else {
            std::ifstream toc(realSrc / "BlackGrokMountain.toc");
            std::stringstream ts;
            ts << toc.rdbuf();
            std::ifstream data(realSrc / "QuestData.lua");
            std::stringstream ds;
            ds << data.rdbuf();
            std::ifstream lua(realSrc / "BlackGrokMountain.lua");
            std::stringstream ls;
            ls << lua.rdbuf();
            ++checks;
            const bool ok = ts.str().find("QuestData.lua") != std::string::npos &&
                            ds.str().find("Mankrik") != std::string::npos &&
                            ls.str().find(bgm::kDefaultHotkey) != std::string::npos &&
                            ls.str().find("/blackgrok") != std::string::npos;
            std::cout << (ok ? "[ok]   " : "[fail] ")
                      << "addon: .toc loads QuestData.lua, data mentions Mankrik, tooltip hotkey matches default, /blackgrok exists\n";
            failures += !ok;
        }
    }


    // Discord backend unit tests (offline, mock transport - zero network).
    {
        const std::string dcfg =
            "default_bot = guide\n"
            "\n"
            "[discord]\n"
            "channel_id = 100000000000000001\n"
            "bot_token_env = BGM_TEST_DISCORD_TOKEN\n"
            "poll_interval_ms = 500\n"
            "timeout = 45\n"
            "\n"
            "[bot.guide]\n"
            "name = GuideBot\n"
            "kind = discord\n"
            "discord_user_id = <@200000000000000002>\n"
            "timeout = 30\n"
            "\n"
            "[bot.scout]\n"
            "name = Scout\n"
            "kind = discord\n"
            "mention = <@300000000000000003>\n";
        bgm::AppConfig dc;
        std::string derr;
        const bool ok = bgm::parseAppConfig(dcfg, dc, derr);
        bgm::finalizeConfig(dc);
        const bgm::BotProfile* guide = nullptr;
        const bgm::BotProfile* scout = nullptr;
        for (const auto& b : dc.bots) {
            if (b.id == "guide") guide = &b;
            if (b.id == "scout") scout = &b;
        }
        check(ok && dc.discord.channelId == "100000000000000001" &&
                  dc.discord.botTokenEnv == "BGM_TEST_DISCORD_TOKEN" &&
                  dc.discord.pollIntervalMs == 500 && dc.discord.timeoutSeconds == 45,
              "discord config: parses [discord] section cleanly");
        check(guide && guide->kind == bgm::BotKind::Discord &&
                  guide->discordUserId == "200000000000000002" && guide->timeoutSeconds == 30 &&
                  scout && scout->discordUserId == "300000000000000003" && dc.activeBot == "guide",
              "discord config: parses [bot.*] user IDs, mentions, timeouts, and default_bot");

        // Secret file resolution (.env and raw)
        const fs::path tmpSec = makeTempDir("discord-secret");
        writeFile(tmpSec / "bot.env", "# comment\nOTHER=1\nDISCORD_BOT_TOKEN=\"fake-token-123\"\n");
        writeFile(tmpSec / "raw.txt", "raw-token-456\n");
        check(bgm::resolveSecret("", (tmpSec / "bot.env").string(), "DISCORD_BOT_TOKEN") == "fake-token-123" &&
                  bgm::resolveSecret("", (tmpSec / "raw.txt").string()) == "raw-token-456",
              "discord secret resolver: reads .env KEY=VALUE and raw token files");
        std::error_code ec;
        fs::remove_all(tmpSec, ec);

        // User ID extraction
        check(bgm::extractDiscordUserId("12345") == "12345" &&
                  bgm::extractDiscordUserId("<@12345>") == "12345" &&
                  bgm::extractDiscordUserId("<@!12345>") == "12345" &&
                  bgm::extractDiscordUserId("<@&99999>").empty(),
              "discord: extracts numeric user ID from raw or mention forms");

        // Message formatting & length cap
        const std::string formatted = bgm::formatDiscordQuestion(
            "<@200000000000000002>", "abc123", "Where is Mankrik's wife?",
            "Zone: The Barrens\nCoords: 51.4, 30.2", 1950);
        check(formatted.find("<@200000000000000002> [BGM#abc123] Where is Mankrik's wife?") == 0 &&
                  formatted.find("The Barrens") != std::string::npos &&
                  formatted.size() <= 1950,
              "discord: formats mention + [BGM#tag] + question + grounding context");

        const std::string longCtx(3000, 'X');
        const std::string capped = bgm::formatDiscordQuestion("<@2>", "abc123", "Short?", longCtx, 400);
        check(capped.size() <= 400 && capped.find("[BGM#abc123] Short?") != std::string::npos,
              "discord: truncates long context cleanly within maxLen");

        // Reply parsing and strict matching
        const std::string sampleMsgs =
            "["
            "{\"id\":\"503\",\"content\":\"[BGM#abc123] South of Crossroads near 49, 50.\","
            "\"author\":{\"id\":\"200000000000000002\",\"username\":\"GuideBot\",\"bot\":true},"
            "\"message_reference\":{\"message_id\":\"500\"}},"
            "{\"id\":\"502\",\"content\":\"[BGM#abc123] Ignore me, wrong bot!\","
            "\"author\":{\"id\":\"999999999999999999\",\"username\":\"OtherBot\",\"bot\":true},"
            "\"message_reference\":{\"message_id\":\"500\"}},"
            "{\"id\":\"501\",\"content\":\"[BGM#ffffff] Answer to a different question.\","
            "\"author\":{\"id\":\"200000000000000002\",\"username\":\"GuideBot\",\"bot\":true},"
            "\"message_reference\":{\"message_id\":\"499\"}}"
            "]";
        const auto parsedMsgs = bgm::parseDiscordMessages(sampleMsgs);
        check(parsedMsgs.size() == 3 && parsedMsgs[0].authorId == "200000000000000002" &&
                  parsedMsgs[0].referencedMessageId == "500",
              "discord JSON parser: parses message array with author and message_reference");

        const auto match = bgm::matchDiscordReply(parsedMsgs, "200000000000000002", "500", "abc123");
        check(match.matched && match.messageId == "503" &&
                  match.text == "South of Crossroads near 49, 50.",
              "discord matcher: picks target bot reply, ignores other bots/tags, strips [BGM#tag]");

        // Only bystander replied -> must NOT match
        const std::string onlyOther =
            "[{\"id\":\"502\",\"content\":\"[BGM#abc123] Bystander reply\","
            "\"author\":{\"id\":\"999999999999999999\",\"username\":\"Other\",\"bot\":false}}]";
        check(!bgm::matchDiscordReply(bgm::parseDiscordMessages(onlyOther),
                                      "200000000000000002", "500", "abc123").matched,
              "discord matcher: ignores replies from anyone except the chosen bot");

        // End-to-end mock transport: post -> poll 1 (other user) -> poll 2 (target bot)
        const fs::path tmpTok = makeTempDir("discord-mock");
        writeFile(tmpTok / "tok", "mock-bot-token\n");
        bgm::DiscordConfig mockCfg;
        mockCfg.channelId = "100";
        mockCfg.botTokenFile = (tmpTok / "tok").string();
        mockCfg.pollIntervalMs = 300;
        mockCfg.timeoutSeconds = 5;

        int pollCount = 0;
        auto mockTransport = [&](const bgm::HttpRequest& req) -> bgm::HttpResponse {
            bgm::HttpResponse r;
            r.ok = true;
            r.status = 200;
            if (req.method == "POST") {
                r.body = "{\"id\":\"700\"}";
            } else {
                ++pollCount;
                if (pollCount == 1) {
                    r.body = "[{\"id\":\"701\",\"content\":\"chatter\",\"author\":{\"id\":\"888\",\"bot\":true}}]";
                } else {
                    r.body = "[{\"id\":\"702\",\"content\":\"[BGM#deadbe] Found it at 49, 50.\","
                             "\"author\":{\"id\":\"200\",\"bot\":true},"
                             "\"message_reference\":{\"message_id\":\"700\"}}]";
                }
            }
            return r;
        };
        const auto askRes = bgm::askDiscordBot(
            mockCfg, "", "200", "<@200>", "GuideBot", "Where?", "Zone: Barrens",
            5, "deadbe", mockTransport, [](int) {});
        check(askRes.ok && !askRes.timedOut && askRes.postedMessageId == "700" &&
                  askRes.replyMessageId == "702" && askRes.text == "Found it at 49, 50." && pollCount == 2,
              "discord askDiscordBot: posts question, ignores bystander, returns matched reply");

        // Timeout path
        auto emptyTransport = [](const bgm::HttpRequest& req) -> bgm::HttpResponse {
            bgm::HttpResponse r;
            r.ok = true;
            r.status = 200;
            r.body = (req.method == "POST") ? "{\"id\":\"800\"}" : "[]";
            return r;
        };
        const auto timeoutRes = bgm::askDiscordBot(
            mockCfg, "", "200", "<@200>", "GuideBot", "Hello?", "",
            1, "112233", emptyTransport, [](int) {});
        check(!timeoutRes.ok && timeoutRes.timedOut &&
                  timeoutRes.text.find("Timed out") != std::string::npos,
              "discord askDiscordBot: reports timeout cleanly when bot does not reply");

        fs::remove_all(tmpTok, ec);
    }

    // Bundled quest/NPC references attached to bot questions.
    {
        const fs::path src = findAddonSource(exeDir);
        std::string dataText;
        if (!src.empty()) {
            std::ifstream in(src / "QuestData.lua", std::ios::binary);
            std::ostringstream ss;
            ss << in.rdbuf();
            dataText = ss.str();
        } else {
            dataText = R"lua(BlackGrokMountainQuestData = {
                { quest = "Lost in Battle", npc = "Mankrik", role = "giver", zone = "The Barrens",
                  x = 52.0, y = 31.4, keywords = { "mankrik's wife", "wife" },
                  source = "https://www.wowhead.com/classic/npc=3432/mankrik" },
                { quest = "Lost in Battle", npc = "Beaten Corpse (Mankrik's wife)", role = "objective",
                  zone = "The Barrens", x = 49.2, y = 50.4, keywords = { "mankrik", "mankrik's wife", "wife" },
                  source = "https://www.wowhead.com/classic/npc=10668/beaten-corpse" },
                { quest = "A Threat Within", npc = "Deputy Willem", zone = "Elwynn Forest",
                  x = 48.2, y = 42.8, source = "https://www.wowhead.com/classic/npc=823/deputy-willem" },
            })lua";
        }
        std::vector<bgm::QuestEntry> data;
        const bool parsed = bgm::parseQuestData(dataText, data);
        check(parsed && data.size() >= 3 && (src.empty() || data.size() == 6),
              "quest references: parses the addon's QuestData.lua");

        const std::string wife = bgm::matchQuestReferences(data, "Where is Mankrik's wife?");
        const std::string corpse =
            "- Beaten Corpse (Mankrik's wife) [Lost in Battle, objective]: The Barrens 49.2, 50.4"
            " | source: https://www.wowhead.com/classic/npc=10668/beaten-corpse";
        check(wife.find(corpse) != std::string::npos && wife.find(corpse) < wife.find("- Mankrik ["),
              "quest references: Mankrik's wife ranks the Beaten Corpse first with zone, coordinates and source");
        check(bgm::matchQuestReferences(data, "where is MANKRIKS WIFE") == wife &&
                  bgm::matchQuestReferences(data, "Where is Mankrik\xE2\x80\x99s wife?") == wife,
              "quest references: ignores case and apostrophe variants");
        const std::string deputy = bgm::matchQuestReferences(data, "Who is Deputy Willem?");
        check(deputy.find("Deputy Willem") != std::string::npos &&
                  deputy.find("Elwynn Forest 48.2, 42.8") != std::string::npos &&
                  deputy.find("Mankrik") == std::string::npos &&
                  (src.empty() || bgm::matchQuestReferences(data, "A Threat Within").find("Marshal McBride") != std::string::npos),
              "quest references: matches NPC names and quest names");
        const std::string unknown = bgm::matchQuestReferences(data, "Hello, how are you?");
        check(unknown == "[Bundled quest and NPC references]\nNo matching entries.\n" &&
                  bgm::matchQuestReferences(data, "What about Oxenfords?") == unknown,
              "quest references: unmatched questions do not attach unrelated locations");

        std::vector<bgm::QuestEntry> custom;
        const bool customOk = bgm::parseQuestData(
            "-- QuestData\nBlackGrokMountainQuestData = {\n"
            " { npc = 'Captain O\\'Neil', zone = \"Durotar\", x = 0, y = 12.5 },\n}\n", custom);
        check(customOk && custom.size() == 1 &&
                  bgm::matchQuestReferences(custom, "captain").find("Durotar 0.0, 12.5") != std::string::npos &&
                  !bgm::parseQuestData("BlackGrokMountainQuestData = { { npc = ", custom) && custom.empty(),
              "quest references: handles escaped names and malformed data");

        const fs::path tmp = makeTempDir("quest-refs");
        const fs::path forever = tmp / "_forever_";
        const fs::path installed = forever / "Interface" / "AddOns" / "BlackGrokMountain";
        const fs::path repo = tmp / "repo";
        fs::create_directories(installed);
        fs::create_directories(repo / "addon" / "BlackGrokMountain");
        fs::create_directories(repo / "bin");
        writeFile(repo / "addon" / "BlackGrokMountain" / "QuestData.lua", dataText);

        bgm::LookupConfig lc;
        lc.autoWowhead = false;
        lc.foreverDir = forever;
        lc.exeDir = repo / "bin";
        check(bgm::loadQuestData(lc).size() == data.size(),
              "quest references: falls back to the repository copy beside the executable");
        writeFile(installed / "QuestData.lua",
                  "BlackGrokMountainQuestData = { { npc = \"Installed Test NPC\", zone = \"Durotar\", x = 1, y = 2 } }\n");
        const auto installedData = bgm::loadQuestData(lc);
        check(installedData.size() == 1 && installedData.front().npc == "Installed Test NPC",
              "quest references: prefers the installed addon's QuestData.lua");
        writeFile(installed / "QuestData.lua", "BlackGrokMountainQuestData = {");
        check(bgm::loadQuestData(lc).size() == data.size(),
              "quest references: falls back when the installed data is malformed");
        writeFile(installed / "QuestData.lua", dataText);

        bgm::GameContext longContext;
        longContext.hasSnapshot = true;
        longContext.snapshot.valid = true;
        for (int i = 0; i < 60; ++i) {
            bgm::Quest q;
            q.title = "A long active quest title used to fill the context " + std::to_string(i);
            longContext.snapshot.quests.push_back(q);
        }
        const std::string capped = bgm::formatDiscordQuestion(
            "<@200>", "abc123", "Where is Mankrik's wife?", wife + "\n" + bgm::buildContextBlock(longContext), 1950);
        check(capped.size() <= 1950 && capped.find(corpse) != std::string::npos,
              "quest references: coordinates survive Discord's message length limit");

        // Send through the real worker to a loopback server, covering Discord,
        // OpenAI-compatible and webhook backends without contacting Discord.
        TestHttpServer server;
        check(server.ok(), "quest references: starts a local mock server");
        if (server.ok()) {
            const std::string token = (tmp / "mock-token").string();
            writeFile(token, "mock-token\n");
            bgm::DiscordConfig dc;
            dc.channelId = "100";
            dc.botTokenFile = token;
            dc.pollIntervalMs = 10;
            dc.timeoutSeconds = 5;
            dc.apiBase = server.url();

            const bgm::BotKind kinds[] = {bgm::BotKind::Discord, bgm::BotKind::OpenAI, bgm::BotKind::Webhook};
            const char* names[] = {"Discord", "OpenAI-compatible", "webhook"};
            for (std::size_t i = 0; i < 3; ++i) {
                server.clear();
                bgm::BotProfile bot;
                bot.id = "mock";
                bot.name = "Mock";
                bot.kind = kinds[i];
                bot.discordUserId = "200";
                bot.url = server.url() + "/answer";
                bot.timeoutSeconds = 5;
                bgm::BotWorker worker;
                worker.ask(bot, "Where is Mankrik's wife?", bgm::GameContext{}, lc, dc);
                std::vector<bgm::BotReply> replies;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
                while (replies.empty() && std::chrono::steady_clock::now() < deadline) {
                    worker.collect(replies);
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                const std::string posted = server.posted();
                check(posted.find("[Bundled quest and NPC references]") != std::string::npos &&
                          posted.find("Beaten Corpse") != std::string::npos &&
                          posted.find("49.2, 50.4") != std::string::npos &&
                          posted.find("wowhead.com/classic/npc=10668/beaten-corpse") != std::string::npos,
                      std::string("quest references: worker sends matching locations to ") + names[i]);
            }
        }
        std::error_code ec;
        fs::remove_all(tmp, ec);
    }

    {
        bgm::AppConfig only;
        std::string err;
        const bool parsed = bgm::parseAppConfig(
            "builtin_bots = false\ndefault_bot = guide\n[bot.guide]\nname = Guide\nkind = discord\ndiscord_user_id = 200\n",
            only, err);
        bgm::finalizeConfig(only);
        check(parsed && only.bots.size() == 2 && only.activeBot == "guide" &&
                  only.bots[0].kind == bgm::BotKind::Demo && only.bots[1].id == "guide",
              "config: builtin_bots = false keeps only configured bots and Demo / Offline");
    }

    // Answers.lua writer: escaping, long text, 20-item cap, atomic rename, round-trip.
    {
        const fs::path tmp = makeTempDir("answers-writer");
        const fs::path ansFile = tmp / "BlackGrokMountain" / "Answers.lua";
        bgm::AnswersStore store;
        std::string longBody(4500, 'A');
        longBody += "\nLine 2 with \"quotes\" and \\backslash\\ and\ttab.";
        for (int i = 0; i < 25; ++i) {
            bgm::AnswerRecord r;
            char tagBuf[16];
            std::snprintf(tagBuf, sizeof(tagBuf), "%06x", i + 1);
            r.tag = tagBuf;
            r.bot = "illidan";
            r.botName = "Illidan";
            r.question = "Question \"" + std::to_string(i) + "\"\nwith newline";
            r.answer = (i == 24) ? longBody : ("Answer " + std::to_string(i));
            r.time = 1798500000 + i;
            store.add(std::move(r));
        }
        std::string err;
        const bool saved = store.save(ansFile, err);
        fs::path tmpSibling = ansFile;
        tmpSibling += ".tmp";
        check(saved && fs::is_regular_file(ansFile) && !fs::exists(tmpSibling),
              "answers writer: atomic rename writes Answers.lua and leaves no .tmp file");
        check(store.records().size() == bgm::AnswersStore::kMaxAnswers && store.records().front().tag == "000006",
              "answers writer: caps stored answers at 20 (oldest evicted)");

        bgm::AnswersStore reloaded;
        reloaded.loadIfPresent(ansFile);
        check(reloaded.records().size() == 20 &&
                  reloaded.records().back().tag == "000019" &&
                  reloaded.records().back().answer == longBody &&
                  reloaded.records().back().question == "Question \"24\"\nwith newline",
              "answers writer: quotes, backslashes, newlines, tabs and >4KB text round-trip cleanly");

        std::error_code ec;
        fs::remove_all(tmp, ec);
    }


    // Docked mode: normalized rect parsing, geometry mapping, window matching, control markers, config.
    {
        bgm::NormalizedRect nr;
        check(bgm::parseNormalizedRect("1250,2500,3000,4000", nr) && nr.valid &&
                  std::fabs(nr.x - 0.125f) < 0.0005f && std::fabs(nr.y - 0.25f) < 0.0005f &&
                  std::fabs(nr.w - 0.30f) < 0.0005f && std::fabs(nr.h - 0.40f) < 0.0005f,
              "dock: parses normalized 0..10000 rect");
        check(!bgm::parseNormalizedRect("1250,2500,0,4000", nr), "dock: rejects zero width rect");
        check(!bgm::parseNormalizedRect("1250,2500,10001,4000", nr), "dock: rejects out-of-range rect");
        check(!bgm::parseNormalizedRect("bad,1,2,3", nr), "dock: rejects non-numeric rect");

        const bgm::ScreenRect wowClient{100, 40, 1920, 1080};
        bgm::parseNormalizedRect("1000,2000,2500,3000", nr);
        const bgm::ScreenRect docked = bgm::computeDockedRect(wowClient, nr, 12, -8);
        check(docked.x == 100 + 192 + 12 && docked.y == 40 + 216 - 8 &&
                  docked.w == 480 && docked.h == 324,
              "dock: maps normalized rect onto offset WoW client area with pixel nudge");

        bgm::parseNormalizedRect("5000,5000,200,200", nr);
        const bgm::ScreenRect clamped = bgm::computeDockedRect(wowClient, nr, 0, 0, 160, 80);
        check(clamped.w == 160 && clamped.h == 80, "dock: enforces minimum readable box size");

        check(bgm::isWowWindowMatch("World of Warcraft", "") &&
                  bgm::isWowWindowMatch("Wine", "wow.exe Wow.exe") &&
                  !bgm::isWowWindowMatch("BlackGrok Mountain", "") &&
                  !bgm::isWowWindowMatch("HermesVale", "") &&
                  !bgm::isWowWindowMatch("WowUp", "wowup"),
              "dock: matches WoW/Wine windows and ignores HUD/WowUp");

        bgm::GameQuestion dq;
        check(bgm::parseChatLogQuestion(
                  "12/28 19:20:00.123  [5. bgm7a3f1c] Oda: [BGM:illidan#a1b2c3@1250,2500,3000,4000] Where is Mankrik?",
                  "Oda", dq) &&
                  dq.bot == "illidan" && dq.tag == "a1b2c3" && dq.dockRect.valid &&
                  std::fabs(dq.dockRect.x - 0.125f) < 0.0005f && dq.question == "Where is Mankrik?",
              "dock: chat bridge extracts @x,y,w,h rect alongside bot and tag");

        bgm::GameControl ctrl;
        check(bgm::parseChatLogControl("12/28 19:20:01.000  [5. bgm7a3f1c] Oda: [BGM:panel=open@1000,2000,3000,4000]",
                                       "Oda", ctrl) &&
                  ctrl.kind == bgm::GameControlKind::PanelOpen && ctrl.dockRect.valid,
              "dock: parses panel=open control marker with rect");
        check(bgm::parseChatLogControl("12/28 19:20:02.000  [5. bgm7a3f1c] Oda: [BGM:panel=close]", "Oda", ctrl) &&
                  ctrl.kind == bgm::GameControlKind::PanelClose,
              "dock: parses panel=close control marker");
        check(bgm::parseChatLogControl("12/28 19:20:03.000  [5. bgm7a3f1c] Oda: [BGM:dock=off]", "Oda", ctrl) &&
                  ctrl.kind == bgm::GameControlKind::DockOff,
              "dock: parses dock=off control marker");
        check(bgm::parseChatLogControl("12/28 19:20:04.000  [5. bgm7a3f1c] Oda: [BGM:nudge=-15,20]", "Oda", ctrl) &&
                  ctrl.kind == bgm::GameControlKind::Nudge && ctrl.nudgeX == -15 && ctrl.nudgeY == 20,
              "dock: parses nudge=dx,dy control marker");
        check(!bgm::parseChatLogControl("12/28 19:20:05.000  [5. bgm7a3f1c] Stranger: [BGM:panel=close]", "Oda", ctrl),
              "dock: ignores control marker from another player");
        check(!bgm::parseChatLogQuestion("12/28 19:20:05.000  [5. bgm7a3f1c] Oda: [BGM:panel=close]", "Oda", dq),
              "dock: control markers are never misparsed as questions");

        bgm::AppConfig dc;
        std::string derr;
        check(bgm::parseAppConfig("dock_enabled = false\ndock_offset_x = -12\ndock_offset_y = 18\n", dc, derr) &&
                  !dc.dockEnabled && dc.dockOffsetX == -12 && dc.dockOffsetY == 18,
              "dock: config parses dock_enabled, dock_offset_x, and dock_offset_y");
    }

    // Pixel bridge: decode the golden cell vector produced by the Lua addon encoder.
    {
        std::vector<std::uint8_t> cells;
        for (const char* cand : {"tests/pixel_golden_cells.txt", "../tests/pixel_golden_cells.txt"}) {
            std::ifstream in(cand);
            if (!in) continue;
            int v;
            while (in >> v) cells.push_back(static_cast<std::uint8_t>(v));
            break;
        }
        if (cells.empty()) {
            std::cout << "[skip] pixel golden vector not found from this working directory\n";
        } else {
            std::vector<std::uint8_t> frame;
            bgm::PixelFrame f;
            const bool ok = bgm::cellsToFrame(cells, frame) && bgm::decodePixelFrame(frame, f) &&
                            f.type == bgm::PixelMsgType::Question && f.seq == 7 && f.bot == 2 &&
                            f.payload.size() == 32 && f.payload.substr(8) == "Where is Mankrik's wife?";
            ++checks;
            failures += !ok;
            std::cout << (ok ? "[ok]   " : "[fail] ")
                      << "pixel bridge: Lua golden cell vector decodes to seq 7, bot 2, question text\n";
            bgm::PixelFrame g = f;
            const auto re = bgm::frameToCells(bgm::encodePixelFrame(g));
            ++checks;
            failures += !(re == cells);
            std::cout << ((re == cells) ? "[ok]   " : "[fail] ")
                      << "pixel bridge: C++ encoder reproduces the Lua golden cells\n";
            bool allOk = true;
            for (int pitch : {5, 8, 11}) {
                const int W = 1100;
                const int cols = W / pitch;
                const int rows = static_cast<int>((cells.size() + cols - 1) / cols);
                bgm::RgbImage im;
                im.w = W;
                im.h = rows * pitch + 4;
                im.rgb.assign(static_cast<std::size_t>(im.w) * im.h * 3, 40);
                for (std::size_t i = 0; i < cells.size(); ++i) {
                    const int c = static_cast<int>(i) % cols, r = static_cast<int>(i) / cols;
                    for (int y = 0; y < pitch; ++y) for (int x = 0; x < pitch; ++x) {
                        const std::size_t p = (static_cast<std::size_t>(r * pitch + y) * W + c * pitch + x) * 3;
                        im.rgb[p] = (cells[i] & 4) ? 230 : 20;
                        im.rgb[p + 1] = (cells[i] & 2) ? 230 : 20;
                        im.rgb[p + 2] = (cells[i] & 1) ? 230 : 20;
                    }
                }
                bgm::PixelFrame d;
                allOk = allOk && bgm::decodePixelStrip(im, d) && d.seq == 7 && d.payload == f.payload;
            }
            ++checks;
            failures += !allOk;
            std::cout << (allOk ? "[ok]   " : "[fail] ")
                      << "pixel bridge: strip decodes from rendered pixels at 5, 8 and 11 px pitch\n";
        }
    }

    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    std::cout << (failures ? "self-test FAILED" : "self-test PASSED") << "\n";
    return failures ? 1 : 0;
}

fs::path exeDirectory(const char* argv0) {
    std::error_code ec;
    fs::path p = fs::absolute(fs::path(argv0), ec);
    return p.parent_path();
}

}  // namespace

int main(int argc, char** argv) {
    bool version = false, test = false, demo = false, doInstallAddon = false, forceInstall = false;
    bool watchWow = false, doToggle = false;
    std::string wowRoot, configPath, wowheadQuery, askBot, askQuestion;
    bgm::HudOptions hud;
    hud.exeDir = exeDirectory(argv[0]);

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--version" || arg == "-v") {
            version = true;
        } else if (arg == "--self-test") {
            test = true;
        } else if (arg == "--demo-state") {
            demo = true;
        } else if (arg == "--install-addon") {
            doInstallAddon = true;
        } else if (arg == "--force") {
            forceInstall = true;
        } else if (arg == "--watch-wow") {
            watchWow = true;
        } else if (arg == "--toggle") {
            doToggle = true;
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        } else if (arg == "--hotkey" && i + 1 < argc) {
            hud.hotkey = argv[++i];
        } else if ((arg == "--wow-root" || arg == "--config" || arg == "--exit-after" || arg == "--window-pos" || arg == "--wowhead" || arg == "--bot" || arg == "--ask") &&
                   i + 1 < argc) {
            const std::string value = argv[++i];
            if (arg == "--wow-root") wowRoot = value;
            else if (arg == "--config") configPath = value;
            else if (arg == "--wowhead") wowheadQuery = value;
            else if (arg == "--bot") askBot = value;
            else if (arg == "--ask") askQuestion = value;
            else if (arg == "--exit-after") hud.exitAfterSeconds = std::atof(value.c_str());
            else {
                const auto comma = value.find(',');
                if (comma != std::string::npos) {
                    hud.windowX = std::atoi(value.substr(0, comma).c_str());
                    hud.windowY = std::atoi(value.substr(comma + 1).c_str());
                }
            }
        } else {
            std::cerr << "unknown or incomplete option: " << arg << "\n";
            printUsage();
            return 2;
        }
    }

    if (doToggle) {
        std::string detail;
        const bool ok = bgm::sendToggleToRunningInstance(detail);
        (ok ? std::cout : std::cerr) << detail << "\n";
        return ok ? 0 : 1;
    }
    if (version) {
        std::cout << "blackgrok-mountain " << kVersion << "\n";
        return 0;
    }
    if (test) return selfTest(wowRoot, configPath, hud.exeDir);
    if (doInstallAddon) {
        std::string msg;
        const bool ok = installAddon(wowRoot, hud.exeDir, forceInstall, msg);
        (ok ? std::cout : std::cerr) << msg << "\n";
        return ok ? 0 : 1;
    }
    if (!wowheadQuery.empty()) {
        const bgm::WowheadResult r = bgm::lookupWowhead(wowheadQuery, 5, 10);
        std::cout << bgm::formatWowheadResult(r) << "\n";
        return r.ok ? 0 : 1;
    }

    if (!askQuestion.empty()) {
        bgm::AppConfig cfg;
        std::string cfgErr;
        const fs::path cfgPath = bgm::findConfigFile(configPath, hud.exeDir);
        if (!cfgPath.empty()) {
            if (!bgm::loadAppConfig(cfgPath, cfg, cfgErr)) {
                std::cerr << "Config error (" << cfgPath.string() << "): " << cfgErr << "\n";
                return 1;
            }
        }
        bgm::finalizeConfig(cfg);
        std::string targetId = askBot.empty() ? cfg.activeBot : askBot;
        auto lc = [](std::string s) {
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        };
        const bgm::BotProfile* chosen = nullptr;
        for (const auto& b : cfg.bots) {
            if (lc(b.id) == lc(targetId) || lc(b.name) == lc(targetId)) {
                chosen = &b;
                break;
            }
        }
        if (!chosen) {
            std::cerr << "Bot not found: " << targetId << "\n";
            return 1;
        }
        bgm::GameContext ctx;
        const bgm::Discovery d = bgm::discover(wowRoot.empty() ? cfg.wowRoot : wowRoot);
        if (!d.snapshots.empty()) {
            const bgm::SnapshotResult sr = bgm::loadSavedVariables(d.snapshots.front());
            ctx.hasSnapshot = sr.ok;
            if (sr.ok) ctx.snapshot = sr.snapshot;
        }
        bgm::LookupConfig lcfg{cfg.autoWowhead, cfg.ahApiUrl, cfg.armoryUrl, cfg.warcraftlogsUrl, d.foreverDir, hud.exeDir};
        const auto t0 = std::chrono::steady_clock::now();
        bgm::BotWorker worker;
        const std::uint64_t reqId = worker.ask(*chosen, askQuestion, ctx, lcfg, cfg.discord);
        std::vector<bgm::BotReply> replies;
        while (replies.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            worker.collect(replies);
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
        for (const auto& r : replies) {
            if (r.id != reqId) continue;
            std::cout << "[" << chosen->name << " | " << ms << " ms | " << (r.ok ? "ok" : "error") << "]\n"
                      << r.text << "\n";
            return r.ok ? 0 : 1;
        }
        return 1;
    }

    hud.wowRoot = wowRoot;
    hud.configPath = configPath;
    hud.demoState = demo;
    hud.watchWow = watchWow;
    return bgm::runHud(hud);
}
