#include "chat_bridge.hpp"

#include <algorithm>
#include <cctype>

namespace bgm {

namespace {

std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// "Name-Realm" -> "name"
std::string baseName(std::string s) {
    s = trim(s);
    if (!s.empty() && s.front() == '[') s.erase(s.begin());
    if (!s.empty() && s.back() == ']') s.pop_back();
    const auto dash = s.find('-');
    if (dash != std::string::npos) s = s.substr(0, dash);
    return lower(trim(s));
}

// Text between the first '[' and the matching ']' after position from.
bool bracketName(const std::string& s, std::size_t from, std::string& name) {
    const auto a = s.find('[', from);
    if (a == std::string::npos) return false;
    const auto b = s.find(']', a);
    if (b == std::string::npos) return false;
    name = s.substr(a + 1, b - a - 1);
    return true;
}

}  // namespace

std::string stripChatEscapes(const std::string& s) {
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '|' || i + 1 >= s.size()) { o += s[i]; continue; }
        const char n = s[i + 1];
        if (n == '|') { o += '|'; ++i; }
        else if (n == 'c' && i + 9 < s.size()) { i += 9; }
        else if (n == 'r') { ++i; }
        else if (n == 'H') {  // |Hlink|hvisible|h -> visible
            const auto h = s.find("|h", i + 2);
            if (h == std::string::npos) { ++i; continue; }
            i = h + 1;
        } else if (n == 'h') { ++i; }
        else if (n == 'T') {  // texture
            const auto e = s.find("|t", i + 2);
            if (e == std::string::npos) { ++i; continue; }
            i = e + 1;
        } else if (n == 'K') {  // |Kp1|k
            ++i;
        } else if (n == 'k') { ++i; }
        else if (n == 'n') { ++i; }
        else o += s[i];
    }
    return o;
}

bool parseChatLogQuestion(const std::string& rawLine, const std::string& ownName, GameQuestion& out) {
    std::string line = rawLine;
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
    const std::string prefix = "[BGM";
    const auto t = line.find(prefix);
    if (t == std::string::npos) return false;
    const auto close = line.find(']', t);
    if (close == std::string::npos) return false;

    std::string bot;
    std::string qtag;
    if (line[t + 4] == ':') {
        const std::string spec = trim(line.substr(t + 5, close - t - 5));
        const auto hash = spec.find('#');
        if (hash != std::string::npos) {
            bot = lower(trim(spec.substr(0, hash)));
            qtag = lower(trim(spec.substr(hash + 1)));
        } else {
            bot = lower(spec);
        }
    } else if (line[t + 4] == '#') {
        qtag = lower(trim(line.substr(t + 5, close - t - 5)));
    } else if (t + 4 != close) {
        return false;
    }

    const std::string question = trim(stripChatEscapes(line.substr(close + 1)));
    if (question.empty()) return false;

    // Header is everything before the tag; strip WoW link escapes so both
    // retail-style "|Hchannel:...|h[5. chan]|h |Hplayer:Oda|h[Oda]|h:" and
    // Forever-style "[5. chan] Oda:" normalize cleanly.
    const std::string head = stripChatEscapes(line.substr(0, t));
    std::string sender;
    std::string channel;
    bool outgoing = false;

    const auto to = head.find(" To ");
    if (to != std::string::npos) {
        outgoing = true;
        if (!bracketName(head, to, sender)) {
            const auto colon = head.find(':', to + 4);
            if (colon != std::string::npos) sender = trim(head.substr(to + 4, colon - (to + 4)));
        }
    } else {
        // Look for "[<num>. <channel>]" prefix first (channel messages).
        std::size_t pos = 0;
        std::size_t chanEnd = std::string::npos;
        while (true) {
            const auto a = head.find('[', pos);
            if (a == std::string::npos) break;
            const auto b = head.find(']', a);
            if (b == std::string::npos) break;
            const std::string cand = head.substr(a + 1, b - a - 1);
            const auto dot = cand.find(". ");
            if (dot != std::string::npos && dot > 0 &&
                std::all_of(cand.begin(), cand.begin() + static_cast<std::ptrdiff_t>(dot),
                            [](unsigned char ch) { return std::isdigit(ch) != 0; })) {
                channel = trim(cand.substr(dot + 2));
                chanEnd = b + 1;
            } else {
                sender = cand;
            }
            pos = b + 1;
        }
        // Forever writes "[5. bgm1234] Oda: ..." without brackets around sender.
        if (sender.empty() && chanEnd != std::string::npos) {
            const auto colon = head.rfind(':');
            if (colon != std::string::npos && colon > chanEnd) {
                sender = trim(head.substr(chanEnd, colon - chanEnd));
            }
        }
    }

    const std::string own = baseName(ownName);
    if (outgoing) {
        // The player wrote it. If the target is known and is someone else,
        // it is not a bridge message.
        if (!own.empty() && !sender.empty() && baseName(sender) != own) return false;
    } else {
        if (own.empty() || sender.empty() || baseName(sender) != own) return false;
    }

    out.bot = bot;
    out.tag = qtag;
    out.question = question;
    out.sender = sender;
    out.channel = channel;
    out.outgoing = outgoing;
    return true;
}

ChatLogTail::ChatLogTail(std::filesystem::path file) : file_(std::move(file)) {}

std::vector<std::string> ChatLogTail::poll() {
    std::vector<std::string> lines;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file_, ec)) { exists_ = false; return lines; }
    exists_ = true;
    const std::uintmax_t size = std::filesystem::file_size(file_, ec);
    if (ec) return lines;
    if (!primed_) {
        primed_ = true;
        offset_ = size;
        return lines;
    }
    if (size < offset_) { offset_ = 0; partial_.clear(); }  // truncated or rotated
    if (size == offset_) return lines;

    std::ifstream in(file_, std::ios::binary);
    if (!in) return lines;
    in.seekg(static_cast<std::streamoff>(offset_));
    std::string buf(static_cast<std::size_t>(std::min<std::uintmax_t>(size - offset_, 1u << 20)), '\0');
    in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    buf.resize(static_cast<std::size_t>(in.gcount()));
    offset_ += buf.size();

    partial_ += buf;
    std::size_t start = 0;
    while (true) {
        const auto nl = partial_.find('\n', start);
        if (nl == std::string::npos) break;
        lines.push_back(partial_.substr(start, nl - start));
        start = nl + 1;
    }
    partial_.erase(0, start);
    if (partial_.size() > 8192) partial_.clear();
    return lines;
}

}  // namespace bgm
