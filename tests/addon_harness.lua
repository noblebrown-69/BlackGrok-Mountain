-- Offline harness: loads the BlackGrok Mountain addon with stubbed WoW APIs
local out = print
-- and exercises the minimap button, tooltip, panel, search, and slash commands.
-- Run from the repository root:  lua5.1 tests/addon_harness.lua

local ADDON = arg[1] or "addon/BlackGrokMountain"
local passed, failed = 0, 0
local function check(ok, what)
    if ok then passed = passed + 1; out("[ok]   " .. what)
    else failed = failed + 1; out("[fail] " .. what) end
end

-- ---- stub frames -----------------------------------------------------------
local Frame = {}
Frame.__index = function(t, k)
    local m = Frame[k]
    if m then return m end
    -- Unknown widget methods become no-ops that return the frame.
    return function() return nil end
end

function Frame:SetScript(name, fn) self.scripts[name] = fn end
function Frame:GetScript(name) return self.scripts[name] end
function Frame:Show() self.shown = true end
function Frame:Hide() self.shown = false end
function Frame:IsShown() return self.shown end
function Frame:RegisterEvent(e) self.events[e] = true end
function Frame:CreateTexture()
    local t = setmetatable({ shown = true, scripts = {}, events = {} }, Frame)
    return t
end
function Frame:CreateFontString()
    local fs = setmetatable({ shown = true, scripts = {}, events = {}, text = "" }, Frame)
    frames[#frames + 1] = fs
    function fs:SetText(s) self.text = s end
    function fs:GetText() return self.text end
    return fs
end
function Frame:SetPoint(...) self.points = { ... } end
function Frame:ClearAllPoints() self.points = nil end
function Frame:GetText() return self.text or "" end
function Frame:SetText(s)
    self.text = s
    if self.scripts.OnTextChanged then self.scripts.OnTextChanged(self) end
end
function Frame:SetSize(w, h) self.w, self.h = w, h end
function Frame:SetWidth(w) self.w = w end
function Frame:SetHeight(h) self.h = h end
function Frame:GetWidth() return self.w end
function Frame:GetHeight() return self.h end
function Frame:GetLeft() return self.left or 120 end
function Frame:GetTop() return self.top or 600 end
function Frame:GetCenter() return 100, 100 end
function Frame:GetEffectiveScale() return 1 end

frames = {}
function CreateFrame(kind, name, parent, template)
    local f = setmetatable({ kind = kind, name = name, parent = parent, template = template,
                             shown = true, scripts = {}, events = {}, text = "" }, Frame)
    if name then _G[name] = f end
    frames[#frames + 1] = f
    return f
end

Minimap = setmetatable({ shown = true, scripts = {}, events = {} }, Frame)
function Minimap:GetWidth() return 140 end
function Minimap:GetHeight() return 140 end

local sent = {}
function SendChatMessage(msg, kind, lang, target) sent[#sent + 1] = { msg = msg, kind = kind, target = target } end
local logging = false
local logCalls = {}
function LoggingChat(v)
    if v ~= nil then
        logging = v and true or false
        logCalls[#logCalls + 1] = logging
    end
    return logging
end
local joinedChannels = {}
local removedChannels = {}
NUM_CHAT_WINDOWS = 2
ChatFrame1 = { name = "ChatFrame1" }
ChatFrame2 = { name = "ChatFrame2" }
function JoinChannelByName(name, pass)
    if not joinedChannels[name] then
        local idx = 5
        for _ in pairs(joinedChannels) do idx = idx + 1 end
        joinedChannels[name] = { idx = idx, pass = pass }
    end
end
function GetChannelName(name)
    local c = joinedChannels[name]
    if c then return c.idx, name end
    return 0, nil
end
function ChatFrame_RemoveChannel(cf, name)
    removedChannels[#removedChannels + 1] = { cf = cf.name, chan = name }
end
local reloadCount = 0
function ReloadUI() reloadCount = reloadCount + 1 end
UIParent = setmetatable({ shown = true, scripts = {}, events = {} }, Frame)
UISpecialFrames = {}

local tip = { lines = {} }
GameTooltip = tip
function tip:SetOwner(owner) self.owner = owner; self.lines = {} end
function tip:SetText(s) self.lines = { s } end
function tip:AddLine(s) self.lines[#self.lines + 1] = s end
function tip:Show() self.shown = true end
function tip:Hide() self.shown = false end

function GetCursorPosition() return 100, 180 end
function GetTime() return 0 end
function time() return 1700000000 end
function UnitName() return "Tester" end
function UnitClass() return "Warrior", "WARRIOR" end
function UnitLevel() return 20 end
function UnitFactionGroup() return "Horde" end
function GetRealmName() return "TestRealm" end
function GetZoneText() return "The Barrens" end
function GetSubZoneText() return "The Crossroads" end
function GetMoney() return 1234 end
function GetInventoryItemID() return nil end
C_Map = {
    GetBestMapForUnit = function() return 1413 end,
    GetMapInfo = function() return { name = "The Barrens" } end,
    GetPlayerMapPosition = function()
        return { GetXY = function() return 0.521, 0.308 end }
    end,
}
C_QuestLog = {
    GetNumQuestLogEntries = function() return 1 end,
    GetInfo = function() return { title = "Lost in Battle", questID = 4921, level = 20 } end,
    IsComplete = function() return false end,
    IsOnQuest = function(id) return id == 4921 end,
}
C_Timer = { After = function(_, fn) fn() end }
SlashCmdList = {}

local chat = {}

function print(...)
    local parts = {}
    for i = 1, select("#", ...) do parts[#parts + 1] = tostring(select(i, ...)) end
    chat[#chat + 1] = table.concat(parts, " ")
end

-- ---- load addon ------------------------------------------------------------
BlackGrokMountainDB = nil
assert(loadfile(ADDON .. "/QuestData.lua"))()
assert(loadfile(ADDON .. "/Answers.lua"))()
assert(loadfile(ADDON .. "/BlackGrokMountain.lua"))()
local BGM = BlackGrokMountain
check(type(BGM) == "table", "addon loads and exposes BlackGrokMountain")

local events
for _, f in ipairs(frames) do
    if f.events.PLAYER_LOGIN then events = f end
end
check(events ~= nil, "event frame registers PLAYER_LOGIN")
events.scripts.OnEvent(events, "PLAYER_LOGIN")

-- ---- minimap button --------------------------------------------------------
local btn = BlackGrokMountainMinimapButton
check(btn ~= nil and btn.parent == Minimap, "minimap button is created on the Minimap")
check(btn and btn:IsShown(), "minimap button is shown by default")

btn.scripts.OnEnter(btn)
local tipText = table.concat(tip.lines, "\n")
check(tip.owner == btn, "tooltip is anchored to the minimap button")
check(tipText:find("Ctrl+Shift+G", 1, true) ~= nil, "tooltip names the HUD hotkey Ctrl+Shift+G")
check(tipText:lower():find("show or hide", 1, true) ~= nil, "tooltip says the hotkey shows or hides the HUD")
check(tipText:find("--watch-wow", 1, true) ~= nil, "tooltip says how to start the HUD (--watch-wow)")
check(tipText:find("Left%-click") ~= nil, "tooltip explains left-click opens the panel")
out("---- tooltip ----\n" .. tipText:gsub("|c%x%x%x%x%x%x%x%x", ""):gsub("|r", "") .. "\n-----------------")

local panel = BlackGrokMountainPanel
check(panel ~= nil and not panel:IsShown(), "panel exists and starts hidden")
btn.scripts.OnClick(btn, "LeftButton")
check(panel:IsShown(), "left-click on the minimap button opens the panel")
btn.scripts.OnClick(btn, "LeftButton")
check(not panel:IsShown(), "second left-click closes the panel")

-- drag around the minimap: cursor above the minimap center -> angle 90
btn.scripts.OnDragStart(btn)
check(btn.scripts.OnUpdate ~= nil, "drag starts tracking the cursor")
btn.scripts.OnUpdate(btn)
btn.scripts.OnDragStop(btn)
check(btn.scripts.OnUpdate == nil, "drag stops tracking the cursor")
check(BlackGrokMountainDB.minimapAngle and math.abs(BlackGrokMountainDB.minimapAngle - 90) < 0.01,
      "drag stores the new minimap angle (got " .. tostring(BlackGrokMountainDB.minimapAngle) .. ")")

btn.scripts.OnClick(btn, "RightButton")
check(btn:IsShown() and not BlackGrokMountainDB.minimapHidden, "right-click never hides the minimap button")
check(BGM.CurrentBot().id == "donald", "right-click cycles the bot (BlackGrok -> Donald)")
btn.scripts.OnClick(btn, "RightButton")
btn.scripts.OnClick(btn, "RightButton")
check(btn:IsShown() and BGM.CurrentBot().id == "blackgrok", "right-click cycles back to BlackGrok and keeps the button shown")

-- edge placement: center on the ring, width/2 + 8 = 78 for a 140 px minimap
local pt = btn.points
local px, py = pt and pt[4] or 0, pt and pt[5] or 0
check(math.abs(math.sqrt(px * px + py * py) - 78) < 0.01,
      "minimap button center sits on the minimap edge (radius " .. string.format("%.1f", math.sqrt(px * px + py * py)) .. ")")
check(math.abs(BlackGrokMountainDB.minimapAngle - 90) < 0.01, "drag keeps the saved angle")

-- ---- slash commands --------------------------------------------------------
check(SLASH_BLACKGROKMOUNTAIN1 == "/bgm" and SLASH_BLACKGROKMOUNTAIN2 == "/blackgrok", "/bgm and /blackgrok are registered")
local slash = SlashCmdList.BLACKGROKMOUNTAIN
-- hide only through the settings checkbox, then /bgm minimap always restores
local showBox = BlackGrokMountainShowMinimap
check(showBox ~= nil, "panel has a show-minimap checkbox")
showBox.scripts.OnClick(showBox)
check(not btn:IsShown() and BlackGrokMountainDB.minimapHidden == true, "unchecking the settings checkbox hides the minimap button")
slash("minimap")
check(btn:IsShown() and BlackGrokMountainDB.minimapHidden == false, "/bgm minimap restores the hidden button")
btn:Hide()
slash("minimap")
check(btn:IsShown(), "/bgm minimap restores a button that is hidden even when the saved flag says shown")
pt = btn.points
check(pt and math.abs(math.sqrt(pt[4] ^ 2 + pt[5] ^ 2) - 78) < 0.01, "/bgm minimap puts the button back on the edge")

-- asking from the panel: joins private channel, sends tagged CHANNEL msg, flushes chat log
check(logging == true, "login turns on chat logging")
local chanName, chanPass = BGM.ChannelInfo()
check(chanName:match("^bgm%x%x%x%x%x%x%x%x$") ~= nil and chanPass:match("^%x%x%x%x%x%x%x%x$") ~= nil,
      "channel name is per-character bgm<8hex> with password stored in SavedVariables")
check(joinedChannels[chanName] ~= nil and joinedChannels[chanName].pass == chanPass,
      "login joins private channel with password")
check(#removedChannels >= 2 and removedChannels[1].chan == chanName,
      "private channel is hidden from chat frames via ChatFrame_RemoveChannel")

local getBtn = BlackGrokMountainGetAnswerButton
check(getBtn ~= nil and not getBtn:IsShown(), "Get answer button starts hidden when nothing is pending")

local box = BlackGrokMountainSearch
logCalls = {}
box:SetText("Is this working?")
box.scripts.OnEnterPressed(box)
check(#sent == 1 and sent[1].kind == "CHANNEL" and sent[1].target == joinedChannels[chanName].idx,
      "Enter sends question to private CHANNEL index")
local tag1 = sent[1].msg:match("^%[BGM:blackgrok#(%x%x%x%x%x%x)%] Is this working%?$")
check(tag1 ~= nil, "channel message carries [BGM:<bot>#<6hex>] tag (got " .. tostring(sent[1].msg) .. ")")

-- Verify flush toggle: false followed by true
local sawFalseTrue = false
for i = 1, #logCalls - 1 do
    if logCalls[i] == false and logCalls[i + 1] == true then sawFalseTrue = true end
end
check(sawFalseTrue and logging == true, "send flushes chat log via LoggingChat(false) -> LoggingChat(true)")
check(BGM.HasPending() and #BGM.PendingQuestions() == 1 and BGM.PendingQuestions()[1].tag == tag1,
      "pending question and tag are saved in SavedVariables")
check(getBtn:IsShown(), "Get answer button appears once a question is pending")
check(panel.answerText and panel.answerText:IsShown() and panel.answerText:GetText():find("Pending #" .. tag1, 1, true) ~= nil,
      "panel displays pending question while waiting")

-- Clicking Get answer sets reloadedForAnswer and calls ReloadUI()
getBtn.scripts.OnClick(getBtn)
check(reloadCount == 1 and BlackGrokMountainDB.reloadedForAnswer == true,
      "Get answer button calls ReloadUI() and marks reloadedForAnswer")

-- Simulate answer arriving in Answers.lua on reload
BlackGrokMountainAnswers = {
    {
        tag = tag1,
        bot = "blackgrok",
        botName = "BlackGrok",
        question = "Is this working?",
        answer = "Yes, loud and clear.",
        time = 1798509000,
    },
}
local newCount = BGM.SyncAnswers()
check(newCount == 1 and not BGM.HasPending(), "SyncAnswers matches tag across reload and clears pending state")
BGM.RefreshResults("")
check(not getBtn:IsShown(), "Get answer button hides once pending questions are answered")
check(panel.answerText:IsShown() and panel.answerText:GetText():find("[NEW]", 1, true) ~= nil and
      panel.answerText:GetText():find("Yes, loud and clear.", 1, true) ~= nil,
      "panel renders new answer clearly marked [NEW]")

-- Closing the panel marks answers as seen
panel.scripts.OnHide(panel)
check(not BGM.IsNewAnswer(BlackGrokMountainAnswers[1]), "closing the panel marks shown answers as seen")
BlackGrokMountainAnswers = {}
BlackGrokMountainDB.pending = {}

-- Switching bots routes to the new bot
btn.scripts.OnClick(btn, "RightButton")
box:SetText("And now?")
box.scripts.OnEnterPressed(box)
check(sent[#sent].msg:find("^%[BGM:donald#%x%x%x%x%x%x.*%] And now%?$") ~= nil,
      "after switching bots Enter tags the new bot")
check(panel.hint and panel.hint:GetText():find("Donald", 1, true) ~= nil, "footer hint follows the selected bot")
btn.scripts.OnClick(btn, "RightButton")
btn.scripts.OnClick(btn, "RightButton")
slash("ask hello there")
check(sent[#sent].msg:find("^%[BGM:blackgrok#%x%x%x%x%x%x.*%] hello there$") ~= nil,
      "/bgm ask sends a tagged channel message")
BlackGrokMountainDB.pending = {}

-- opacity
check(BGM.Opacity() == 30, "panel background defaults to 30% opacity")
slash("opacity 45")
check(BlackGrokMountainDB.opacity == 45, "/bgm opacity 45 is saved")
slash("opacity 250")
check(BlackGrokMountainDB.opacity == 100, "/bgm opacity clamps to 100")
slash("opacity 30")
slash("")
check(panel:IsShown(), "/bgm opens the panel")
slash("")
check(not panel:IsShown(), "/bgm closes the panel")

-- ---- search ----------------------------------------------------------------
local results, total = BGM.Search("Mankrik")
check(total >= 2, "search 'Mankrik' finds the giver and the objective (total " .. total .. ")")
local sawGiver, sawWife = false, false
for _, e in ipairs(results) do
    if e.npc == "Mankrik" and e.role == "giver" then sawGiver = true end
    if e.npc:find("wife") and e.role == "objective" then sawWife = true end
end
check(sawGiver, "search 'Mankrik' returns Mankrik as quest giver")
check(sawWife, "search 'Mankrik' returns Mankrik's wife objective")

results = BGM.Search("where's Mankrik's wife?")
check(#results >= 1 and results[1].quest == "Lost in Battle", "natural question \"where's Mankrik's wife?\" matches Lost in Battle")

results, total = BGM.Search("mankrik silithus")
check(total == 0, "all query words must match (mankrik + silithus -> 0)")

results, total = BGM.Search("")
check(total == 0, "empty query returns nothing")

local head, where = BGM.FormatResult(results and BGM.Search("Mankrik")[1])
check(where:find("The Barrens", 1, true) and where:find("%d+%.%d, %d+%.%d"), "result line shows zone and coordinates")
check(where:find("in your quest log", 1, true) ~= nil, "result line shows quest-log status")
out("---- result ----\n" .. (head .. "\n" .. where):gsub("|c%x%x%x%x%x%x%x%x", ""):gsub("|r", "") .. "\n----------------")

-- data hygiene: every entry has the documented fields and a source
local wellFormed = true
for _, e in ipairs(BlackGrokMountainQuestData) do
    if type(e.quest) ~= "string" or type(e.npc) ~= "string" or type(e.zone) ~= "string" or
       type(e.x) ~= "number" or type(e.y) ~= "number" or type(e.source) ~= "string" or
       e.x < 0 or e.x > 100 or e.y < 0 or e.y > 100 then
        wellFormed = false
    end
end
check(wellFormed and #BlackGrokMountainQuestData >= 4, "every data entry has quest, npc, zone, x/y in 0-100, and a source")

-- ---- panel search box and hint ---------------------------------------------
slash("find Mankrik")
check(panel:IsShown(), "/bgm find Mankrik opens the panel")
local shownRows = 0
for _, f in ipairs(frames) do
    if type(f.head) == "table" and f:IsShown() and f.head:GetText() ~= "" then shownRows = shownRows + 1 end
end
check(shownRows >= 2, "panel shows result rows for Mankrik (" .. shownRows .. ")")
local hintFound, statusFound = false, false
for _, f in ipairs(frames) do
    local t = f.text or ""
    if t:find("Ctrl+Shift+G", 1, true) and t:find("/reload", 1, true) then hintFound = true end
    if t:find("match", 1, true) and t:find("You are in The Barrens", 1, true) then statusFound = true end
end
check(hintFound, "panel shows the HUD hotkey hint")
check(statusFound, "panel status line shows match count and player location")

local box = BlackGrokMountainSearch
box:SetText("Gazrog")
local gaz = false
for _, f in ipairs(frames) do
    if type(f.head) == "table" and f:IsShown() and (f.head:GetText()):find("Raptor Thieves", 1, true) then gaz = true end
end
check(gaz, "typing in the search box updates results (Gazrog -> Raptor Thieves)")

slash("help")
local helpHotkey = false
for _, line in ipairs(chat) do
    if line:find("Ctrl+Shift+G", 1, true) then helpHotkey = true end
end
check(helpHotkey, "/bgm help mentions the HUD hotkey")

-- snapshot still recorded
check(BlackGrokMountainDB.character and BlackGrokMountainDB.character.name == "Tester", "snapshot still records the character")
check(BlackGrokMountainDB.minimapAngle ~= nil, "snapshot keeps minimap settings")

-- ---- missing optional APIs (defensive feature detection) -------------------
C_Map, C_QuestLog, C_Timer, GameTooltip = nil, nil, nil, nil
btn.scripts.OnEnter(btn)  -- must not error without GameTooltip
local ok = pcall(function() slash("find Mankrik") end)
check(ok, "search still works when C_Map, C_QuestLog, and GameTooltip are missing")


-- Custom bot list synced from config.ini + arbitrary /bgm bot <name>
BGM.SetBots({
    { id = "guide", name = "GuideBot" },
    { id = "scout", name = "Scout" },
})
check(BGM.CurrentBot().id == "guide" and BGM.CurrentBot().name == "GuideBot",
      "SetBots switches addon bot list to config.ini bots")
BGM.CycleBot()
check(BGM.CurrentBot().id == "scout", "CycleBot cycles through custom bot list")
BGM.SelectBot("CustomBot")
check(BGM.CurrentBot().id == "custombot" and BGM.CurrentBot().name == "CustomBot",
      "SelectBot accepts any custom bot name dynamically")
BGM.SetBots(nil)
check(BGM.CurrentBot().id == "blackgrok", "SetBots(nil) restores default bot list")


-- ---- footer layout: no overlaps at any panel size ---------------------------
local function overlaps(a, b)
    return a.x < b.x + b.w and b.x < a.x + a.w and a.y < b.y + b.h and b.y < a.y + a.h
end
local sizes = { {380, 330}, {320, 250}, {800, 760}, {320, 760}, {800, 250}, {500, 400} }
local clean, inside = true, true
for _, sz in ipairs(sizes) do
    for _, hs in ipairs({ {12, 12}, {36, 24}, {60, 48} }) do
        local L = BGM.FooterLayout(sz[1], sz[2], hs[1], hs[2])
        local parts = { L.status, L.hint, L.check, L.label, L.slider, L.grip }
        for i = 1, #parts do
            for j = i + 1, #parts do
                if overlaps(parts[i], parts[j]) then clean = false end
            end
            local r = parts[i]
            if r.x < 0 or r.y < 0 or r.x + r.w > L.width + 0.01 or r.y + r.h > L.height then inside = false end
        end
        if L.status.w ~= L.width - 28 or L.hint.w ~= L.width - 28 then inside = false end
    end
end
check(clean, "footer: status, hint, checkbox, label, slider, and grip never overlap (6 sizes x 3 wrap heights)")
local Lp = BGM.FooterLayout(380, 330, 24, 24, true)
check(Lp.getBtn ~= nil and Lp.getBtn.y >= Lp.status.y + Lp.status.h and Lp.footerTop >= Lp.getBtn.y + Lp.getBtn.h,
      "footer: Get answer button sits cleanly above status without overlapping")
check(inside, "footer: every part stays inside the panel and text spans the panel width")
local small = BGM.FooterLayout(320, 250, 48, 36)
local tall = BGM.FooterLayout(380, 760, 12, 12)
check(small.rows < tall.rows and tall.rows == 12, "footer: taller panels show more result rows (" .. small.rows .. " vs " .. tall.rows .. ")")
check(small.footerTop > BGM.FooterLayout(320, 250, 12, 12).footerTop, "footer: wrapped status and hint reserve more height")

-- ---- resize clamping and saving ---------------------------------------------
local w, h = BGM.ClampPanelSize(100, 100)
check(w == 320 and h == 250, "resize clamps to the minimum 320x250 (got " .. w .. "x" .. h .. ")")
w, h = BGM.ClampPanelSize(5000, 5000)
check(w == 800 and h == 760, "resize clamps to the maximum 800x760 (got " .. w .. "x" .. h .. ")")
w, h = BGM.ClampPanelSize(nil, nil)
check(w == 380 and h == 330, "missing size falls back to the default 380x330")
w, h = BGM.ClampPanelSize(450.4, 399.6)
check(w == 450 and h == 400, "resize keeps in-range sizes, rounded")

local grip = BlackGrokMountainResizeGrip
check(grip ~= nil and grip.scripts.OnMouseDown and grip.scripts.OnMouseUp, "panel has a bottom-right resize grip")
check(panel:GetWidth() == 380 and panel:GetHeight() == 330, "panel starts at 380x330")
grip.scripts.OnMouseDown(grip, "LeftButton")
panel:SetSize(520, 480)
panel.left, panel.top = 200, 650
grip.scripts.OnMouseUp(grip, "LeftButton")
check(BlackGrokMountainDB.panelW == 520 and BlackGrokMountainDB.panelH == 480,
      "resize saves the panel size in SavedVariables (got " .. tostring(BlackGrokMountainDB.panelW) .. "x" .. tostring(BlackGrokMountainDB.panelH) .. ")")
check(BlackGrokMountainDB.panelLeft == 200 and BlackGrokMountainDB.panelTop == 650, "resize saves the panel position")
check(panel.layout and panel.layout.width == 520 and panel.layout.rowW == 492, "results reflow to the new width")
grip.scripts.OnMouseDown(grip, "LeftButton")
panel:SetSize(2000, 50)
grip.scripts.OnMouseUp(grip, "LeftButton")
check(panel:GetWidth() == 800 and panel:GetHeight() == 250 and BlackGrokMountainDB.panelW == 800 and BlackGrokMountainDB.panelH == 250,
      "resize past the limits is clamped and the clamped size is saved")
panel:SetSize(520, 480)
panel.scripts.OnDragStop(panel)
check(BlackGrokMountainDB.panelW == 520 and BlackGrokMountainDB.panelH == 480, "moving the panel saves size and position too")

BlackGrokMountainDB.panelW, BlackGrokMountainDB.panelH = 600, 500
local restoredW, restoredH = BGM.ClampPanelSize(BlackGrokMountainDB.panelW, BlackGrokMountainDB.panelH)
check(restoredW == 600 and restoredH == 500, "saved size is what the next login restores")
local badW, badH = BGM.ClampPanelSize("wide", -5)
check(badW == 380 and badH == 250, "corrupt saved size is clamped or defaulted (got " .. badW .. "x" .. badH .. ")")


-- ---- docked mode: normalized rect, wire encoding, open/close markers, /bgm dock
GetScreenWidth = function() return 1920 end
GetScreenHeight = function() return 1080 end
UIParent.GetEffectiveScale = function() return 1.0 end
panel.GetEffectiveScale = function() return 1.0 end
panel.left, panel.top = 100, 900
panel:SetSize(400, 360)

local nx, ny, nw, nh = BGM.ResultsRectNormalized(panel)
check(nx ~= nil and math.abs(nx - (114 / 1920)) < 0.001 and
      math.abs(ny - (1.0 - (830 / 1080))) < 0.001 and
      math.abs(nw - (372 / 1920)) < 0.001 and nh > 0.10,
      "dock: normalizes panel results rect into [0,1] top-left screen coords")

local enc = BGM.EncodeResultsRect(panel)
check(enc:match("^@%d+,%d+,%d+,%d+$") ~= nil, "dock: encodes normalized rect as @x,y,w,h (" .. enc .. ")")

-- Scale independence: half UI scale with doubled screen units gives identical normalized rect
GetScreenWidth = function() return 3840 end
GetScreenHeight = function() return 2160 end
UIParent.GetEffectiveScale = function() return 0.5 end
panel.GetEffectiveScale = function() return 0.5 end
panel.left, panel.top = 200, 1800
panel:SetSize(800, 720)
local nx2, ny2, nw2 = BGM.ResultsRectNormalized(panel)
check(math.abs(nx2 - (214 / 3840)) < 0.001 and math.abs(nw2 - (772 / 3840)) < 0.001,
      "dock: accounts for panel and UIParent effective scale")

-- Reset to 1920x1080 scale 1
GetScreenWidth = function() return 1920 end
GetScreenHeight = function() return 1080 end
UIParent.GetEffectiveScale = function() return 1.0 end
panel.GetEffectiveScale = function() return 1.0 end
panel.left, panel.top = 100, 900
panel:SetSize(400, 360)

local sentBefore = #sent
BGM.SendQuestion("Where is Mankrik?")
check(#sent == sentBefore + 1 and sent[#sent].msg:find("@%d+,%d+,%d+,%d+%] Where is Mankrik%?") ~= nil,
      "dock: SendQuestion embeds @x,y,w,h rect in the wire tag")

-- Dragging / resizing does NOT emit chat spam
local beforeDrag = #sent
panel.left, panel.top = 250, 820
panel.scripts.OnDragStop(panel)
check(#sent == beforeDrag, "dock: moving panel does not spam chat")

-- Panel hide/show emits panel=close / panel=open markers
local beforeHide = #sent
if panel.scripts.OnHide then panel.scripts.OnHide(panel) end
check(#sent == beforeHide + 1 and sent[#sent].msg == "[BGM:panel=close]",
      "dock: hiding panel sends [BGM:panel=close]")
local beforeShow = #sent
if panel.scripts.OnShow then panel.scripts.OnShow(panel) end
check(#sent == beforeShow + 1 and sent[#sent].msg:match("^%[BGM:panel=open@%d+,%d+,%d+,%d+%]$") ~= nil,
      "dock: showing panel sends [BGM:panel=open@x,y,w,h]")

-- /bgm dock off, on, nudge
SlashCmdList.BLACKGROKMOUNTAIN("dock off")
check(not BGM.DockEnabled() and sent[#sent].msg == "[BGM:dock=off]",
      "dock: /bgm dock off disables dock and notifies HUD")
SlashCmdList.BLACKGROKMOUNTAIN("dock on")
check(BGM.DockEnabled() and sent[#sent].msg:match("^%[BGM:dock=on") ~= nil,
      "dock: /bgm dock on enables dock and notifies HUD")
SlashCmdList.BLACKGROKMOUNTAIN("dock nudge -10 14")
local ox, oy = BGM.DockOffset()
check(ox == -10 and oy == 14 and sent[#sent].msg == "[BGM:nudge=-10,14]",
      "dock: /bgm dock nudge saves offset and notifies HUD")

out(passed .. "/" .. (passed + failed) .. " harness checks passed")
os.exit(failed == 0 and 0 or 1)
