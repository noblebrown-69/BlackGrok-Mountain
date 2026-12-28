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
#include "combat_log.hpp"
#include "hud.hpp"
#include "saved_vars.hpp"
#include "wow_paths.hpp"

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

int selfTest(const std::string& wowRoot, const std::string& configPath) {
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
            "name = Local Hermes\n"
            "kind = openai\n"
            "url = http://127.0.0.1:11434/v1/chat/completions\n"
            "model = hermes\n"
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
        check(parsed && c3.bots.size() == 3 && find("demo") != nullptr,
              "config parser reads multi-bot profiles and adds Demo / Offline");
        check(local && local->kind == bgm::BotKind::OpenAI && local->name == "Local Hermes" &&
                  local->model == "hermes" && local->url.find("11434") != std::string::npos,
              "openai-compatible profile fields");
        check(grok && grok->kind == bgm::BotKind::Webhook && grok->name == "Grok Bot" &&
                  grok->apiKeyEnv == "BGM_GROK_WEBHOOK_KEY" && grok->timeoutSeconds == 30,
              "webhook profile fields (key referenced by env var name only)");
        check(c3.activeBot == "grok" && std::fabs(c3.opacity - 0.80f) < 0.001f,
              "active_bot and opacity (percent) honored");

        bgm::AppConfig empty;
        bgm::finalizeConfig(empty);
        check(empty.bots.size() == 1 && empty.bots[0].kind == bgm::BotKind::Demo && empty.activeBot == "demo",
              "no config falls back to Demo / Offline");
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
        openai.model = "hermes";
        const std::string body = bgm::buildRequestBody(openai, "Where is \"Mankrik's wife\"?\n", block);
        check(body.find("\"model\":\"hermes\"") != std::string::npos &&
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
    bool version = false, test = false, demo = false;
    std::string wowRoot, configPath;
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
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        } else if ((arg == "--wow-root" || arg == "--config" || arg == "--exit-after" || arg == "--window-pos") &&
                   i + 1 < argc) {
            const std::string value = argv[++i];
            if (arg == "--wow-root") wowRoot = value;
            else if (arg == "--config") configPath = value;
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

    if (version) {
        std::cout << "blackgrok-mountain " << kVersion << "\n";
        return 0;
    }
    if (test) return selfTest(wowRoot, configPath);

    hud.wowRoot = wowRoot;
    hud.configPath = configPath;
    hud.demoState = demo;
    return bgm::runHud(hud);
}
