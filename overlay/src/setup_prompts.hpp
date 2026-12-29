#pragma once
// Ready-to-paste setup prompts shown in the HUD Help/Setup popup (with Copy
// buttons) and mirrored in docs/setup-prompts.md.

namespace bgm {

struct SetupPrompt {
    const char* title;
    const char* subtitle;
    const char* body;
};

inline constexpr SetupPrompt kSetupPrompts[] = {
    {
        "1. Wire my Grok Bot to answer BlackGrok questions",
        "Paste into your Grok Bot to connect it over Discord.",
        "Connect yourself, as my Grok Bot assistant, to Discord so you answer BlackGrok Mountain HUD questions in channel <CHANNEL_ID>:\n"
        "1. Allow messages from my BlackGrok HUD posting identity (<HUD_BOT_OR_WEBHOOK_ID>) in channel <CHANNEL_ID>.\n"
        "2. Respond whenever this bot is mentioned (<@MY_BOT_USER_ID>). Incoming messages look like:\n"
        "   <@MY_BOT_USER_ID> [BGM#<TAG>] <player question>\n"
        "   ---\n"
        "   <bundled quest and NPC locations + live game context + Wowhead Classic references>\n"
        "3. Reply in the same channel (<CHANNEL_ID>) using Discord's native Reply to the question message, or include the exact [BGM#<TAG>] tag in your reply.\n"
        "4. Keep answers concise (2-5 short lines, plain text, no wide tables) so they fit cleanly on an in-game HUD overlay.\n"
        "5. Use the supplied game context, bundled quest and NPC locations, and Wowhead references; never invent coordinates or quest details you are not sure about."
    },
    {
        "2. Fill in my BlackGrok config.ini",
        "Paste into your Grok Bot to generate ~/.config/blackgrok-mountain/config.ini.",
        "Help me write my BlackGrok Mountain config.ini to reach my Grok Bot assistants over Discord.\n"
        "Here are my details:\n"
        "- Discord channel ID: <CHANNEL_ID>\n"
        "- Posting/reading bot token env var (or local file path): <BGM_DISCORD_BOT_TOKEN or /path/to/token.env>\n"
        "- Optional webhook URL env var (leave blank to post with the bot token): <optional>\n"
        "- Grok Bot assistants I want in the picker (Name + Discord User ID + timeout in seconds):\n"
        "  1. <BotName1> - <BOT_USER_ID_1> (default, timeout 60s)\n"
        "  2. <BotName2> - <BOT_USER_ID_2> (timeout 90s)\n"
        "Output a valid config.ini using a [discord] section (channel_id, bot_token_env or bot_token_file, poll_interval_ms, timeout), active_bot = <default_id>, and one [bot.<id>] section per bot with kind = discord, name, discord_user_id, and timeout. Never put raw tokens in config.ini."
    },
    {
        "3. WoW Classic Guide Bot persona (optional)",
        "Add to your Grok Bot's instructions so it stays grounded on WoW questions.",
        "When answering messages tagged with [BGM#<TAG>] from BlackGrok Mountain:\n"
        "- You are a concise World of Warcraft Classic companion displayed on an in-game HUD.\n"
        "- Always ground your answer in the [WoW Forever context] block (character level, class, zone, coordinates, active quests) and any [Bundled quest and NPC references] and [Wowhead Classic references] attached to the message.\n"
        "- Never invent coordinates, NPC locations, drop rates, or quest steps. If exact coordinates are not in the attached references or your verified knowledge, say so plainly and suggest /wowhead <name>.\n"
        "- Keep replies to 2-5 crisp sentences or short bullets. You may suggest a /target macro or direction, but never suggest automation or ToS-breaking actions."
    },
};

}  // namespace bgm
