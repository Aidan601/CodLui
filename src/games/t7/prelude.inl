R"LUA(
local nothing, set = function() end, setmetatable
-- the four player colors, as the stock scoreboard has them
local colors = { [0] = { 1, 1, 1 }, { 0.49, 0.81, 0.93 }, { 0.96, 0.79, 0.31 }, { 0.51, 0.92, 0.53 } }
for n = 0, 3 do Dvar["cg_ScoresColor_Gamertag_" .. n] = { get = function() return colors[n][1], colors[n][2], colors[n][3], 1 end } end
-- A value that is not in the list only has to differ from the others of its enum
local known = { LUIAlignment = { LUI_ALIGNMENT_NONE = 0, LUI_ALIGNMENT_LEFT = 1, LUI_ALIGNMENT_CENTER = 2, LUI_ALIGNMENT_CENTRE = 2, LUI_ALIGNMENT_RIGHT = 4, LUI_ALIGNMENT_TOP = 8, LUI_ALIGNMENT_MIDDLE = 16, LUI_ALIGNMENT_BOTTOM = 32 },
CharacterGestureTypes = { GESTURE_TYPE_GOOD_GAME = 0, GESTURE_TYPE_THREATEN = 1, GESTURE_TYPE_BOAST = 2, GESTURE_TYPE_COUNT = 3 }, CharacterTauntTypes = { TAUNT_TYPE_FIRST_PLACE = 0, TAUNT_TYPE_COUNT = 1 },
)LUA"
#include "enums.inl"
R"LUA(}
Enum = setmetatable({}, { __index = function(t, name)
    local own, n = known[name] or {}, -1
    for _, v in pairs(own) do if v > n then n = v end end
    local e = setmetatable(own, { __index = function(s, k) if type(k) ~= "string" then return nil end n = n + 1; rawset(s, k, n); return n end })
    rawset(t, name, e); return e
end })
-- the map's prefix says which game this is
local kind = string.sub(__dvar("ui_mapname") or "", 1, 3)
Engine.IsMultiplayerGame = function() return kind == "mp_" end
Engine.IsCampaignGame = function() return kind == "cp_" end
Engine.IsZombiesGame = function() return kind ~= "mp_" and kind ~= "cp_" end
Engine.CurrentSessionMode = function() return kind == "mp_" and Enum.eModes.MODE_MULTIPLAYER or kind == "cp_" and Enum.eModes.MODE_CAMPAIGN or Enum.eModes.MODE_ZOMBIES end
Engine.GetCurrentMode = Engine.CurrentSessionMode
Engine.SplitscreenNum = function() return 1 end
Engine.GetCurrentPlatform = function() return "pc" end
__dvar("com_maxclients", 4); __dvar("cg_ScoresPing_Interval", 1); __dvar("ui_gametype", "zclassic"); __dvar("cg_development", false)
__player = { playerName = "Tester", score = 500, scoreVisible = 1, rankNum = "1", clanAbbrev = "", clientNum = 0, playerConnected = 1, zombiePlayerIcon = "uie_t7_zm_hud_score_char1", playerScoreShown = 1 }
Engine.GetPlayerListData = function(_, n) return n == 0 and __player or { clientNum = n, playerConnected = 0, score = 0, playerName = "", playerScoreShown = 0, scoreVisible = 0 } end
Engine.GetPlayerNameForClientNum = function(_, n) return n == 0 and __player.playerName or "" end
Engine.GetSelfGamertag = function() return __player.playerName end
Engine.GetGamertagForClient = Engine.GetPlayerNameForClientNum
Engine.IsControllerBeingUsed = function(n) return n == 0 end
Engine.GetMatchScoreboardClientXuid = function(n) return n == 0 and "1" or nil end
Engine.GetXUID64 = function(n) return n == 0 and "1" or "0" end
-- the scoreboard's columns, player fields the scripts name
__columns = { "score", "kills", "downs", "revives", "headshots" }; __values = {}
Engine.GetScoreBoardColumnName = function(_, n) local c = __columns[n + 1]; return c and (c == "gems" and "CPUI_GEMS" or "MPUI_" .. string.upper(c)) or "" end
Engine.GetScoreboardColumnHeader = Engine.GetScoreBoardColumnName
Engine.GetScoreboardColumnForClient = function(client, n) return client == 0 and __columns[n + 1] and tostring(__values[n + 1] or 0) or "" end
function __scores(name, columns, values)
    __player.playerName = name; if #columns > 0 then __columns = columns end __values = values
    local row = Engine.GetModel(Engine.GetGlobalModel(), "scoreboard.team1.0")
    for _, k in ipairs({ "clientNum", "clientNumScoreInfoUpdated" }) do Engine.ForceNotifyModelSubscriptions(Engine.GetModel(row, k)) end
end
Engine.GetEquippedBubbleGumPack = function() return 0 end
Engine.GetBubbleGumBuff = function(_, _, n) return n end
Engine.GetArenaInfo = function() return {} end
Engine.GameModeIsMode = function() return false end
Engine.GetModeName = function() return kind == "mp_" and "mp" or kind == "cp_" and "cp" or "zm" end
-- a new profile: every stat is 0
local stat = {}; set(stat, { __index = function() return stat end }); rawset(stat, "get", function() return 0 end); rawset(stat, "set", nothing)
Engine.GetPlayerStats = function() return stat end
Engine.GetSelectedGestureForHero = function() return 0 end
Engine.GetHeroBundleInfo = function() return {} end
-- the objectives' json is not in the tools, the scripts stop at an empty list
Engine.BuildObjectivesTable = function() return { { id = "none" } } end
Engine.GetGDTMapsTable = function() return {} end
Engine.GetCurrentGameType = function() return "zclassic" end
-- the scoreboard's models are the engine's
do
    local g = Engine.GetGlobalModel()
    for team = 1, 3 do Engine.SetModelValue(Engine.CreateModel(g, "scoreboard.team" .. team .. ".count"), team == 1 and 1 or 0) end
    for n = 0, 3 do   -- client -1 is an empty row
        local row, client = Engine.CreateModel(g, "scoreboard.team1." .. n), n == 0 and 0 or -1
        for k, v in pairs({ clientNum = client, team = 1, clientNumScoreInfoUpdated = client, objective = 0, extra = 0, ping = 0 }) do Engine.SetModelValue(Engine.CreateModel(row, k), v) end
    end
end
Engine.SetModelValue(Engine.CreateModel(Engine.GetGlobalModel(), "lobbyRoot.lobbyNetworkMode"), Enum.LobbyNetworkMode.LOBBY_NETWORKMODE_LIVE)   -- the ping column is for online matches
for _, k in ipairs({ "roundLimit", "scoreLimit", "roundsPlayed", "playerScore", "enemyScore", "gameTimeLow", "alliesAlive", "enemiesAlive", "gameTimeEnd" }) do
    local m = Engine.CreateModel(Engine.GetModelForController(0), "gameScore." .. k); if Engine.GetModelValue(m) == nil then Engine.SetModelValue(m, 0) end
end
for _, k in ipairs({ "roundLimit", "scoreLimit" }) do Engine.SetModelValue(Engine.CreateModel(Engine.GetModelForController(0), "gameScore." .. k), Engine.GetGametypeSetting(k) or 0) end
-- the clip is at or below the weapon's warning share, the host works it out
local function told(k) return Engine.GetModelValue(Engine.CreateModel(Engine.GetModelForController(0), "host." .. k)) end
Engine.IsAmmoClipLow = function() return told("clipLow") == true end
Engine.IsDWAmmoClipLow = function() return told("clipLowLeft") == true end
Engine.IsUnlimitedAmmoWeapon = function() return told("unlimited") == true end
Engine.IsWeaponType = function(_, kind) return told("weaponType") == kind end
Engine.GetRankStringForClient = function(_, client) return client == 0 and "1" or "" end   -- no profile here, the game counts from 1
-- a player who has a microphone and does not talk
__element.setupVoipImage = function(e, client) if client == 0 then e:setImage(RegisterImage("uie_voice_on_dim")) e:setAlpha(1) else e:setAlpha(0) end end
-- a list with focus shows one entry as active: the asked one, the last one or the first that can be picked
__gainListFocus = function(list, event)
    if not list.m_focusable then return false end
    if not list.hasListFocus then
        list.hasListFocus = true
        list:processEventToParent({ name = "gain_list_focus", controller = list.controller })
    end
    local item = event.selectedIndex and list:getItemAt(event.selectedIndex + 1) or not list.ignoreSavedActive and list.activeWidget
    if not item or not list:isWidgetSelectable(item) then item = list:getFirstSelectableItem() end
    if item then list:setActiveItem(item, 0, event.skipGainFocus) end
    list:processEvent({ name = "update_state", menu = list.menu })
    return true
end
__element.setupClientStatusImage = function(e) e:setImage(RegisterImage("blacktransparent")) end   -- dead or downed, not told apart
-- LUI's own classes end at UIElement, below it is the engine
function __ready()
    setmetatable(LUI.UIElement, { __index = function(_, k)
        local f = __element[k]; if f ~= nil then return f end
        if type(k) == "string" and (string.find(k, "^setup%u") or string.find(k, "^set%u")) then __miss("element:" .. k); __element[k] = nothing; return nothing end
    end })
    local class = LUI.UIElement.setClass
    LUI.UIElement.setClass = function(e, c)
        class(e, c)
        local base = c.super
        if base then   -- `self.super:f()` runs the base's f on the element itself
            local p = {}
            set(p, { __index = function(_, k)
                local f = base[k]
                if type(f) ~= "function" then return f end
                return function(first, ...) if first == p then first = e end return f(first, ...) end
            end })
            e.super = p
        end
    end
    local copy = LUI.ShallowCopy
    LUI.ShallowCopy = function(t) return t and copy(t) or {} end
    local plain = { left = 0, top = 0, right = 0, bottom = 0, leftAnchor = false, topAnchor = false, rightAnchor = false, bottomAnchor = false, red = 1, green = 1, blue = 1, alpha = 1 }
    LUI.UIElement.new = function(state)
        local e = ConstructLUIElement()
        LUI.UIElement.setClass(e, LUI.UIElement)
        e.anyChildUsesUpdateState = false
        e:registerAnimationState("default", state or plain)
        e:animateToState("default")
        return e
    end
end
)LUA"
