// Chat-log bridge: picks up questions typed in the in-game BlackGrok panel.
//
// The addon cannot reach the network, so on Enter it posts a tagged line to a
// private per-character custom chat channel ("[BGM:<bot>#<6hex>] <question>")
// and toggles LoggingChat(false)/LoggingChat(true) to flush Logs/WoWChatLog.txt.
// This tailer reads new lines, keeps only tagged lines sent by the player's own
// character, and hands the question to the bot router.

#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace bgm {

struct GameQuestion {
    std::string bot;       // persona id from the tag, lowercased ("" = default)
    std::string tag;       // 6-hex question tag from "#<hex>", lowercased ("" if absent)
    std::string question;
    std::string sender;    // sender as written in the log ("" when unknown)
    std::string channel;   // custom channel name when sent on a channel ("" otherwise)
    bool outgoing = false; // "To <name>:" whisper sent by the player
};

// Parses one chat-log line. Returns true if it carries a [BGM:...] tag.
// ownName is the player's character (from the addon snapshot); when empty,
// only outgoing whispers are accepted, since only the player writes those.
bool parseChatLogQuestion(const std::string& line, const std::string& ownName, GameQuestion& out);

// Strips "|H...|h", "|cAARRGGBB", "|r" and similar escapes from chat text.
std::string stripChatEscapes(const std::string& s);

class ChatLogTail {
public:
    explicit ChatLogTail(std::filesystem::path file);

    // Reads complete lines appended since the last poll. Starts at the end of
    // an existing file so old questions are not replayed.
    std::vector<std::string> poll();

    const std::filesystem::path& file() const { return file_; }
    bool exists() const { return exists_; }

private:
    std::filesystem::path file_;
    std::uintmax_t offset_ = 0;
    std::string partial_;
    bool primed_ = false;
    bool exists_ = false;
};

}  // namespace bgm
