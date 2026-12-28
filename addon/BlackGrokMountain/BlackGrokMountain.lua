-- BlackGrok Mountain companion addon
-- Read-only. Records a snapshot of the player into BlackGrokMountainDB
-- (SavedVariables) so the desktop overlay can read it after /reload or logout.
-- No protected calls, no targeting, no network.

local VERSION = "0.1.0"
local PREFIX = "|cffd8a657BlackGrok Mountain|r: "

local MAX_BAGS = 5          -- backpack (0) plus four equipped bags
local EQUIP_SLOTS = 19      -- head through tabard

-- Call fn(...) safely; returns nil if fn is missing or errors.
local function safe(fn, ...)
    if type(fn) ~= "function" then
        return nil
    end
    local ok, a, b, c, d = pcall(fn, ...)
    if not ok then
        return nil
    end
    return a, b, c, d
end

local function snapshotCharacter()
    local className, classFile = safe(UnitClass, "player")
    local faction = safe(UnitFactionGroup, "player")
    return {
        name = safe(UnitName, "player"),
        realm = safe(GetRealmName),
        class = className,
        classFile = classFile,
        level = safe(UnitLevel, "player"),
        faction = faction,
    }
end

local function snapshotZone()
    local mapID
    if C_Map then
        mapID = safe(C_Map.GetBestMapForUnit, "player")
    end
    local mapName
    if mapID and C_Map then
        local info = safe(C_Map.GetMapInfo, mapID)
        if type(info) == "table" then
            mapName = info.name
        end
    end
    local x, y
    if mapID and C_Map then
        local pos = safe(C_Map.GetPlayerMapPosition, mapID, "player")
        if pos and pos.GetXY then
            x, y = safe(pos.GetXY, pos)
        end
    end
    return {
        name = safe(GetZoneText),
        subzone = safe(GetSubZoneText),
        mapID = mapID,
        mapName = mapName,
        x = x and math.floor(x * 1000 + 0.5) / 10 or nil,
        y = y and math.floor(y * 1000 + 0.5) / 10 or nil,
    }
end

local function snapshotQuests()
    local quests = {}
    if not (C_QuestLog and C_QuestLog.GetNumQuestLogEntries and C_QuestLog.GetInfo) then
        return quests
    end
    local count = safe(C_QuestLog.GetNumQuestLogEntries) or 0
    for i = 1, count do
        local info = safe(C_QuestLog.GetInfo, i)
        if type(info) == "table" and not info.isHeader and not info.isHidden then
            local complete
            if info.questID and C_QuestLog.IsComplete then
                complete = safe(C_QuestLog.IsComplete, info.questID) and true or false
            end
            quests[#quests + 1] = {
                title = info.title,
                questID = info.questID,
                level = info.level,
                complete = complete,
            }
        end
    end
    return quests
end

local function bagSlots(bag)
    if C_Container and C_Container.GetContainerNumSlots then
        return safe(C_Container.GetContainerNumSlots, bag) or 0
    end
    return safe(GetContainerNumSlots, bag) or 0
end

local function bagItemID(bag, slot)
    if C_Container and C_Container.GetContainerItemID then
        return safe(C_Container.GetContainerItemID, bag, slot)
    end
    return safe(GetContainerItemID, bag, slot)
end

local function snapshotBags()
    local total, used = 0, 0
    for bag = 0, MAX_BAGS - 1 do
        local slots = bagSlots(bag)
        total = total + slots
        for slot = 1, slots do
            if bagItemID(bag, slot) then
                used = used + 1
            end
        end
    end
    return {
        slots = total,
        used = used,
        free = total - used,
        money = safe(GetMoney),
    }
end

local function snapshotGear()
    local gear = {}
    for slot = 1, EQUIP_SLOTS do
        local itemID = safe(GetInventoryItemID, "player", slot)
        if itemID then
            gear[slot] = {
                itemID = itemID,
                link = safe(GetInventoryItemLink, "player", slot),
            }
        end
    end
    return gear
end

local function snapshot(reason)
    if type(BlackGrokMountainDB) ~= "table" then
        BlackGrokMountainDB = {}
    end
    local db = BlackGrokMountainDB
    db.version = VERSION
    db.reason = reason
    db.updated = safe(time) or 0
    db.character = snapshotCharacter()
    db.zone = snapshotZone()
    db.quests = snapshotQuests()
    db.bags = snapshotBags()
    db.gear = snapshotGear()
    return db
end

local function printStatus()
    local db = BlackGrokMountainDB
    if type(db) ~= "table" or not db.character then
        print(PREFIX .. "no snapshot yet. Try /bgm snapshot")
        return
    end
    local c, z = db.character, db.zone or {}
    print(PREFIX .. string.format("%s-%s, level %s %s, in %s",
        tostring(c.name), tostring(c.realm), tostring(c.level),
        tostring(c.class), tostring(z.name)))
    print(PREFIX .. string.format("%d quests, %d/%d bag slots used, last snapshot: %s",
        #(db.quests or {}), (db.bags and db.bags.used) or 0,
        (db.bags and db.bags.slots) or 0, tostring(db.reason)))
end

local function printHelp()
    print(PREFIX .. "commands:")
    print("  /bgm           show the latest snapshot status")
    print("  /bgm snapshot  record a fresh snapshot now")
    print("  /bgm help      show this help")
end

SLASH_BLACKGROKMOUNTAIN1 = "/bgm"
SlashCmdList.BLACKGROKMOUNTAIN = function(msg)
    local cmd = string.lower(strtrim(msg or ""))
    if cmd == "" or cmd == "status" then
        printStatus()
    elseif cmd == "snapshot" then
        snapshot("command")
        print(PREFIX .. "snapshot recorded.")
        printStatus()
    else
        printHelp()
    end
end

local pending = false
local frame = CreateFrame("Frame")

local function scheduleSnapshot(reason)
    if pending then
        return
    end
    pending = true
    C_Timer.After(1, function()
        pending = false
        snapshot(reason)
    end)
end

frame:RegisterEvent("PLAYER_LOGIN")
frame:RegisterEvent("PLAYER_ENTERING_WORLD")
frame:RegisterEvent("ZONE_CHANGED_NEW_AREA")
frame:RegisterEvent("QUEST_LOG_UPDATE")
frame:RegisterEvent("PLAYER_LOGOUT")

frame:SetScript("OnEvent", function(_, event)
    if event == "PLAYER_LOGOUT" then
        snapshot("logout")
    elseif event == "PLAYER_LOGIN" then
        scheduleSnapshot("login")
        print(PREFIX .. "v" .. VERSION .. " loaded. Type /bgm for status.")
    else
        scheduleSnapshot(event)
    end
end)
