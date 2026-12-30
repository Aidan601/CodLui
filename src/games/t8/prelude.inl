R"LUA(
-- only Black Ops III's enums are known. A name they lack gets a number that differs from the others of its enum
do
    local function open(e)
        local n = -1 for _, v in pairs(e) do if v > n then n = v end end
        return setmetatable(e, { __index = function(s, k) if type(k) ~= "string" then return nil end n = n + 1 rawset(s, k, n) return n end })
    end
    for _, e in pairs(Enum) do open(e) end
    setmetatable(Enum, { __index = function(t, k) local e = open({}) rawset(t, k, e) return e end })
    Enum.LUIAlignment.LUI_ALIGNMENT_CENTRE = 2
end
-- a model is an object: methods, and its children by name
local E, call, el = Engine, {}, __element
function call.create(m, name) return E.CreateModel(m, name) end
function call.get(m) return E.GetModelValue(m) end
function call.set(m, v) return E.SetModelValue(m, v) end
function call.forceNotifySubscriptions(m) E.ForceNotifyModelSubscriptions(m) end
-- lists ask for this mark and nothing sets it: were it made on asking, a reused item would keep its old model
__absent = { skipGridLayoutModelUpdate = true }
debug.setmetatable(E.GetGlobalModel(), { __index = function(m, k) if __absent[k] then return end return call[k] or E.GetModel(m, tostring(k)) end })
E.LocalizeHash = function(name, ...) return E.Localize(name, ...) end
E.GetCurrentPlatform = function() return "pc" end
E.NumberToUInt64 = function(n) return n end
E.XUIDToString = function(id) return id end   -- a player's id as text
E.GetModelForClient = function(client) return E.CreateModel(E.GetGlobalModel(), "Clients." .. client) end   -- what is known of a client
do   -- a player's name is the one in that player's model
    local own = E.GetPlayerNameForClientNum
    function E.GetPlayerNameForClientNum(c, n) if type(n) ~= "number" or n < 0 then return "" end local m = E.GetModel(E.GetModelForClient(n), "PlayerName"); local name = m and E.GetModelValue(m); return type(name) == "string" and name ~= "" and name or own(c, n) end
    E.GetGamertagForClient = E.GetPlayerNameForClientNum
end
E.CreateModel(E.GetGlobalModel(), "Clients.0.team"):set(1)
for _, k in ipairs({ "x64_7A7E3CD65E63086F", "getsignatureweapons", "x64_70B678B832BC9DC0", "x64_23841AB6604548A6", "x64_112E30D380C03F77", "getpendinginvites", "GetHeroList", "GetFriends", "GetTeamPositions", "GetUnlockableInfoByIndex", "GetGametypeSettings" }) do E[k] = function() return {} end end
E.LobbyGetSessionClients = function() return { sessionClients = {} } end
E.GetPlaylistInfoByID = function() return { rotationList = {} } end
-- what the engine's own models begin with
do
    local c = E.GetModelForController(0)
    for k, v in pairs({ ["Clients.clientCount"] = 1, ["gameScore.roundWinLimit"] = 0, ["zmhud.aat"] = "", ["zmhud.aatIcon"] = "blacktransparent" }) do E.CreateModel(c, k):set(v) end
    for n = 0, 2 do E.CreateModel(c, "lethalOffhands." .. n .. ".id") E.CreateModel(c, "lethalOffhands." .. n .. ".ammo") E.CreateModel(c, "lethalOffhands." .. n .. ".powerRatio") E.CreateModel(c, "lethalOffhands." .. n .. ".state") end
    for n = 1, 4 do E.CreateModel(c, "hudItems.voipInfo.voip" .. n .. ".status"):set(Enum.eVoipStatus.VOIP_HIDDEN) end
    for n = 0, 3 do E.CreateModel(c, "PlayerList." .. n .. ".playerScoreShown"):set(0) end
end
Enum.LUIAlignment.LUI_ALIGNMENT_SHRINK_TO_FIT, Enum.LUIAlignment.x64_0E821F0ECFF8D1C7 = 64, 64
-- a gadget: not there, charging, ready, in the hand, in use. The order is assumed
Enum.x64_0F0447219F15F7F3 = { x64_029529861EAA8D1C = 0, x64_0958A6962CA8F9B7 = 1, x64_61CF78BFE5F942F1 = 2, x64_3194F4FEC53470DF = 3, x64_51873A43E9D1620E = 4 }
do
    local list = E.GetPlayerListData
    E.GetPlayerListData = function(c, n) local d = list(c, n) d.zombiePlayerIcon = d.zombiePlayerIcon or "blacktransparent" return d end
end
-- the elixirs a player brought, by the names of the items
__items, __elixirs = {}, { "zm_bgb_head_scan", "zm_bgb_burned_out", "zm_bgb_temporal_gift", "zm_bgb_always_done_swiftly" }
E.getunlockableitems = function() return __items end
E.GetBubbleGumBuff = function(_, _, slot) for n, item in pairs(__items) do if item.nameHash == __elixirs[slot + 1] then return n end end return 0 end
E.x64_1E8B1E317B9DD6FE = function(index) return index end   -- an item's place in its group to the one in the list of all
E.x64_7B98952F69D937F9 = function(index) return __items[index] and __items[index].nameHash or "" end   -- an item's name
E.x64_3244BA82C570F260 = function() return {} end   -- the chat: its entries, how many
E.x64_5089CD24046934B2 = function() return 0 end
E.x64_6D4866B78C88BFD1 = function() return false end   -- no chat channel is open
E.GetRankCap = function() return 55 end
E.GetPrestigeCap = function() return 10 end
E.GetCurrentTeamCount = function() return 1 end
E.x64_20B967FCFEEBA55D = function() return 5000 end   -- how long a notice of the PC version stays
E.GetScreenSize = function(c) local l, t, r, b = E.GetUserSafeAreaForController(c or 0) return r - l, b - t, (r - l) / (b - t) end
E.GetScreenDimension = E.GetScreenSize
E.getgametypeinfo = function() return { isTeamBased = __target.mainMode == Enum.lobbyMainMode.LOBBY_MAINMODE_MP } end
E.IsUsingCursor = function() return true end
E.x64_1C53F8D38DF9042B = function(text) return text end   -- a text's hash
E.GetMaxClients = function() return 4 end
E.GetLobbyMaxClients = E.GetMaxClients
E.GetLimitValue = function(kind) return kind == Enum.Limit.LIMIT_UINT_MAX and 4294967295 or 2147483647 end
__dvar("com_maxclients", 4); __dvar("g_gametype", "zclassic"); __dvar("cg_healthperbar", 50)
for n = 0, 3 do E.CreateModel(E.GetGlobalModel(), "Clients." .. n .. ".clientNum"):set(n) end
-- a mouse and a keyboard are in use
E.LastInput_Mouse = function() return true end
E.x64_0267ACA658A43FBD = E.LastInput_Mouse
E.LastInput_Gamepad = function() return false end
-- what the game's own tables say. __items holds the equipment by number, __weapons the pictures by weapon, __pictures more by name
__maps = { zm_towers = 1, zm_escape = 0, zm_zodt8 = 1, zm_office = 0, zm_mansion = 0, zm_red = 1, zm_white = 0, zm_orange = 0 }
__heroes, __weapons, __pictures = { [0] = "bruno", "diego", "scarlett", "stanton" }, {}, {}
local function picture(kind)
    return function(name)
        if name == nil or name == "" then return end
        if __pictures[name] then return __pictures[name] end
        if __weapons[name] then return __weapons[name][kind] end
        for _, item in pairs(__items) do if item.nameHash == name then return item.previewImage end end
    end
end
E.GetGDTMapsTable = function() local t = {} for name, story in pairs(__maps) do t[name] = { storyloadouttype = story, session_mode = Enum.eModes.MODE_ZOMBIES } end return t end
E.lobbygetmap = function() return __target.map end   -- the map that runs
E.GetItemImage = function(index) return __items[index] and __items[index].previewImage end
E.GetItemName = function(index) return __items[index] and __items[index].displayName end
E.GetHudIconForWeapon = picture("hud")
E.GetWeaponGadgetIconAvailable = picture("ready")   -- a gadget that can be used, one that can not
E.GetWeaponGadgetIconUnavailable = picture("gone")
E.x64_46277892F01D31E9 = function(name) return name end   -- a weapon by its name
E.IsUnlimitedAmmoWeapon = function(name) return __weapons[name] ~= nil and __weapons[name].unlimited == true end
E.IsSegmentedReloadWeapon = function(name) return __weapons[name] ~= nil and __weapons[name].segmented == true end   -- loads round by round
E.GetHeroInfo = function(_, index) local name = __heroes[index] return name and { positionDraftPortrait = "ui_icon_hero_portrait_draft_" .. name } or {} end
-- the mode of the map that runs, the lobby's scripts would ask the front end
do
    local kind, modes = string.sub(__dvar("ui_mapname") or "", 1, 3), Enum.lobbyMainMode
    __target = { map = E.GetCurrentMap(), mainMode = kind == "mp_" and modes.LOBBY_MAINMODE_MP or kind == "wz_" and modes.LOBBY_MAINMODE_WZ or modes.LOBBY_MAINMODE_ZM }
end
-- a hash has no upper case letters: the engine's functions are found without them
do
    local low, m = {}, getmetatable(E); local base = m.__index
    for k in pairs(E) do low[string.lower(k)] = k end
    m.__index = function(t, k) local own = low[string.lower(tostring(k))]; return own and own ~= k and rawget(t, own) or base(t, k) end
end
function EnableGlobals() end
function DisableGlobals() end
-- the engine's own functions of an element
function el.addElement(e, child) if child and child:getParent() ~= e then el.addElementToC(e, child) end end
el.addElementBefore, el.addElementAfter, el.setText, el.getText = el.addElementBeforeInC, el.addElementAfterInC, el.setTextInC, el.getTextFromC
el.setLeftPct, el.setRightPct, el.setTopPct, el.setBottomPct = el.setLeftPt, el.setRightPt, el.setTopPt, el.setBottomPt
function el.setTopBottomPct(e, t, b) el.setTopPt(e, t) el.setBottomPt(e, b) end
el.getNextLocalLeftRight, el.getNextLocalTopBottom, el.getScreenRect, el.getGlobalLeftRightTopBottom = el.getLocalLeftRight, el.getLocalTopBottom, el.getRect, function(e) local l, t, r, b = el.getRect(e) return l, r, t, b end
function el.getScreenWidth(e) local l, _, r = el.getRect(e) return r - l end
function el.getScreenHeight(e) local _, t, _, b = el.getRect(e) return b - t end
function el.getTextHeightForWidth(e) local _, h = el.getTextWidthAndHeight(e) return h end
-- the engine puts these over a head or a grenade, and there is none
el.setupOverheadName, el.setupActorOverheadName, el.setupGrenadeWarning = el.__away, el.__away, el.__away
function el.getUseStencil() return false end
function el.getSpacing() return 0 end
for _, k in ipairs({ "disableModelStringReplacement", "disableTwoColorsText", "clearEntityMidpoint", "centerFreeCursorOnElement", "updateDatasource", "processNow", "reset", "latch" }) do el[k] = el[k] or function() end end
-- what a model calls gets the element too
local subscribe = el.subscribeToModel
function el.subscribeToModel(e, model, f, now)
    local own = f and function(m) return f(m, e) end
    if now == nil then return subscribe(e, model, own) end
    return subscribe(e, model, own, now)
end
el.__begin = el.beginAnimation
local begin, ease = el.beginAnimation, Enum.LUITween
ease.linear, ease.LUITWEEN_EASE_IN, ease.LUITWEEN_EASE_OUT, ease.LUITWEEN_EASE_BOTH, ease.LUITWEEN_BOUNCE = 0, 1, 2, 3, 4
function el.beginAnimation(e, ms, how) begin(e, "keyframe", ms, how == 1 or how == 3, how == 2 or how == 3, how == 4 and 3 or 0) end
function __ready()
    setmetatable(LUI.UIElement, { __index = function(_, k)
        local f = el[k]; if f ~= nil then return f end
        if type(k) == "string" and (string.find(k, "^setup%u") or string.find(k, "^set%u")) then __miss("element:" .. k); el[k] = function() end; return el[k] end
    end })
    local class = LUI.UIElement.setClass
    LUI.UIElement.new = function(la, ra, l, r, ta, ba, t, b)
        local e = ConstructLUIElement(); class(e, LUI.UIElement); e.anyChildUsesUpdateState = false
        if type(la) == "table" then
            local s = la; la, ra, l, r, ta, ba, t, b = s.leftPct or s.leftAnchor, s.rightPct or s.rightAnchor, s.left, s.right, s.topPct or s.topAnchor, s.bottomPct or s.bottomAnchor, s.top, s.bottom
        end
        e:setLeftRight(la or 0.5, ra or 0.5, l or 0, r or 0); e:setTopBottom(ta or 0.5, ba or 0.5, t or 0, b or 0)
        return e
    end
end
-- the engine's functions go below UIElement as soon as its file has run
do
    local base = require
    function require(name)
        local r = base(name)
        if name == "x64:77d42cfae6e90891" and __ready then __ready() __ready = nil end
        return r
    end
end
)LUA"
