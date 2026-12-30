R"LUA(
local nothing, set = function() end, setmetatable
-- the four player colors, as the stock scoreboard has them
local colors = { [0] = { 1, 1, 1 }, { 0.49, 0.81, 0.93 }, { 0.96, 0.79, 0.31 }, { 0.51, 0.92, 0.53 } }
for n = 0, 3 do Dvar["cg_ScoresColor_Gamertag_" .. n] = { get = function() return colors[n][1], colors[n][2], colors[n][3], 1 end } end
-- the map's prefix says which game this is
local kind = string.sub(__dvar("ui_mapname") or "", 1, 3)
Engine.IsMultiplayerGame = function() return kind == "mp_" end
Engine.IsCampaignGame = function() return kind == "cp_" end
Engine.IsZombiesGame = function() return kind ~= "mp_" and kind ~= "cp_" end
Engine.CurrentSessionMode = function() return kind == "mp_" and Enum.eModes.MODE_MULTIPLAYER or kind == "cp_" and Enum.eModes.MODE_CAMPAIGN or Enum.eModes.MODE_ZOMBIES end
Engine.GetCurrentMode = Engine.CurrentSessionMode
Engine.SplitscreenNum = function() return 1 end
Engine.SnapshotDeltaTime = function() return 0 end
Engine.GetCurrentPlatform = function() return "pc" end
__dvar("com_maxclients", 4); __dvar("cg_ScoresPing_Interval", 100); __dvar("ui_gametype", "zclassic"); __dvar("cg_development", false)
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
-- the match for the scoreboard, a score for each team's name
Engine.GetScoreboardData = function()
    local own, scores = Engine.GetModel(Engine.GetModelForController(0), "gameScore"), {}
    for _, team in ipairs({ "FREE", "ALLIES", "AXIS", "THREE", "FOUR", "FIVE", "SIX", "SEVEN", "EIGHT", "NINE", "TEN", "ELEVEN", "TWELVE", "THIRTEEN", "FOURTEEN", "FIFTEEN", "SIXTEEN", "SEVENTEEN", "EIGHTEEN", "NEUTRAL", "SPECTATOR" }) do scores["TEAM_" .. team] = 0 end
    for team, k in pairs({ TEAM_ALLIES = "alliesScore", TEAM_AXIS = "axisScore" }) do local m = Engine.GetModel(own, k); scores[team] = m and tonumber(Engine.GetModelValue(m)) or 0 end
    return { mapName = __dvar("ui_mapname") or "", gametype = Engine.GetCurrentGameType(), teamCount = Engine.GetGametypeSetting("teamCount") or 1, xpScale = "1.000000", scores = scores }
end
Engine.GetCurrentTeamCount = function() return math.max(1, Engine.GetGametypeSetting("teamCount") or 1) end
Engine.GetScoreboardTeamClientCount = function(team) local m = Engine.GetModel(Engine.GetGlobalModel(), "scoreboard.team" .. tostring(team) .. ".count"); return m and Engine.GetModelValue(m) or 0 end
-- the teams by score, a mode without teams is one entry of team 0
Engine.GetTeamPositions = function(_, most)
    local count, scores, all = Engine.GetCurrentTeamCount(), Engine.GetScoreboardData().scores, {}
    if count < 2 then return { { team = 0, score = scores.TEAM_FREE } } end
    for n, name in ipairs({ "ALLIES", "AXIS", "THREE", "FOUR", "FIVE", "SIX", "SEVEN", "EIGHT", "NINE", "TEN", "ELEVEN", "TWELVE", "THIRTEEN", "FOURTEEN", "FIFTEEN", "SIXTEEN", "SEVENTEEN", "EIGHTEEN" }) do if n <= math.max(count, most or 0) then all[n] = { team = n, score = scores["TEAM_" .. name] } end end
    table.sort(all, function(a, b) if a.score ~= b.score then return a.score > b.score end return a.team < b.team end)
    return all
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
-- the objectives are in a json of the game, the scripts stop at an empty list
local listed
local function goals()
    if not listed then listed = (__data("objectives") or {}).data or {} if #listed == 0 then listed[1] = { id = "none" } end end
    return listed
end
Engine.BuildObjectivesTable = function() local all = {} for n, goal in ipairs(goals()) do all[n] = goal end return all end
Engine.StructTableLookupString = function(name, key, value, field)
    if name == "objectives" then for _, goal in ipairs(goals()) do if goal[key] == value then return tostring(goal[field] or "") end end end
    return ""
end
Engine.GetGDTMapsTable = function() return {} end
Engine.GetLuaCodeVersion = function() return 24 end
Engine.GetCurrentGameType = function() return "zclassic" end
-- the scoreboard's models are the engine's
do
    local g = Engine.GetGlobalModel()
    for team = 1, 3 do Engine.SetModelValue(Engine.CreateModel(g, "scoreboard.team" .. team .. ".count"), team == 1 and 1 or 0) end
    for n = 0, 3 do   -- client -1 is an empty row
        local row, client = Engine.CreateModel(g, "scoreboard.team1." .. n), n == 0 and 0 or -1
        for k, v in pairs({ clientNum = client, team = 1, clientNumScoreInfoUpdated = client, objective = 0, extra = 0, ping = n == 0 and 4 or 0 }) do Engine.SetModelValue(Engine.CreateModel(row, k), v) end
    end
end
Engine.SetModelValue(Engine.CreateModel(Engine.GetGlobalModel(), "lobbyRoot.lobbyNetworkMode"), Enum.LobbyNetworkMode.LOBBY_NETWORKMODE_LIVE)   -- the ping column is for online matches
for _, k in ipairs({ "roundLimit", "scoreLimit", "roundsPlayed", "playerScore", "enemyScore", "gameTimeLow", "alliesAlive", "enemiesAlive", "gameTimeEnd" }) do
    local m = Engine.CreateModel(Engine.GetModelForController(0), "gameScore." .. k); if Engine.GetModelValue(m) == nil then Engine.SetModelValue(m, 0) end
end
for _, k in ipairs({ "roundLimit", "scoreLimit" }) do Engine.SetModelValue(Engine.CreateModel(Engine.GetModelForController(0), "gameScore." .. k), Engine.GetGametypeSetting(k) or 0) end
-- the three best of the winning team, on a tie or without teams of the whole board. The first call only makes the models
Engine.UpdateTopPlayerUIModels = function(controller)
    local own, g, first, list = Engine.GetModelForController(controller), Engine.GetGlobalModel(), false, {}
    for n = 1, 3 do if not Engine.GetModel(own, "topPlayerInfo." .. n) then first = true Engine.CreateModel(own, "topPlayerInfo." .. n) end end
    local best = Engine.GetTeamPositions(controller)
    local teams = best[2] and best[1].score ~= best[2].score and { best[1].team } or { 0, 1, 2 }
    for _, team in ipairs(first and {} or teams) do
        for n = 0, Engine.GetScoreboardTeamClientCount(team) - 1 do
            local m = Engine.GetModel(g, "scoreboard.team" .. team .. "." .. n .. ".clientNum")
            local client = m and Engine.GetModelValue(m) or -1
            if client >= 0 then list[#list + 1] = client end
        end
    end
    local count = first and 3 or math.min(3, #list)
    for n = 1, count do
        local client, m = list[n], Engine.GetModel(own, "topPlayerInfo." .. n)
        local v = { name = "", clanTag = "", score = "", xuid = "0", rank = "", rankIcon = "", selectedBg = -1 }
        if client then
            v = { name = Engine.GetPlayerNameForClientNum(controller, client) or "", clanTag = Engine.GetClanTagForClientNum(controller, client) or "", score = Engine.GetScoreboardColumnForClient(client, 0) or "",
                xuid = Engine.GetXUID64(client), rank = Engine.GetRankStringForClient(controller, client) or "", rankIcon = Engine.GetRankIconForClient(controller, client) or "", selectedBg = 0 }
        end
        v.position = n
        for k, x in pairs(v) do Engine.SetModelValue(Engine.CreateModel(m, k), x) end
    end
    return count
end
-- drawn into a texture for a model in the world, -1 brings it back to the screen
Engine.SetupUI3DWindow = function() end
__element.setUI3DWindow = function(e, window) if window == -1 then e:__away(false) else e:__away(true) end end
-- no emblems here, what stands behind them shows
__element.setupPlayerEmblemByXUID = function(e) e:setImage(RegisterImage("blacktransparent")) end
-- the cards of other players: on the left with a heading, at the bottom for a kill
for _, card in ipairs({ "playerCallout", "playerObituary" }) do
    local m = Engine.CreateModel(Engine.GetModelForController(0), card)
    for _, k in ipairs({ "heading", "playerName", "clanTag", "rank", "rankIcon", "prestige", "leagueRank", "leagueIcon", "selectedBg" }) do Engine.CreateModel(m, k) end
    Engine.SetModelValue(Engine.CreateModel(m, "xuid"), "0")
end
Engine.UpdateCalloutPlayerData = function(controller, text, client)
    local m = Engine.GetModel(Engine.GetModelForController(controller), "playerCallout")
    for k, v in pairs({ heading = Engine.Localize(Engine.GetIString(text)), playerName = Engine.GetPlayerNameForClientNum(controller, client) or "", clanTag = Engine.GetClanTagForClientNum(controller, client) or "",
        rank = Engine.GetRankStringForClient(controller, client) or "", rankIcon = Engine.GetRankIconForClient(controller, client) or "", selectedBg = 0, xuid = Engine.GetXUID64(client) }) do Engine.SetModelValue(Engine.CreateModel(m, k), v) end
end
-- the four scorestreaks, cheapest first. An empty place has no picture and no ammo
for n = 0, 3 do
    local m = Engine.CreateModel(Engine.GetModelForController(0), "killstreaks.killstreak" .. n)
    for k, v in pairs({ rewardName = "", rewardImage = "", rewardAmmo = 0 }) do local f = Engine.CreateModel(m, k) if Engine.GetModelValue(f) == nil then Engine.SetModelValue(f, v) end end
    for _, k in ipairs({ "rewardSlot", "momentumCost", "rewardQuantity" }) do Engine.CreateModel(m, k) end
end
do local m = Engine.CreateModel(Engine.GetModelForController(0), "rewardMomentum") if Engine.GetModelValue(m) == nil then Engine.SetModelValue(m, 0) end end
-- text colors of the kill feed by number, the engine sends them once the scripts are loaded
function __consolecolors()
    local list = {}
    for _, c in ipairs({ { 0, 0, 0 }, { 1, 0.2, 0.2 }, { 0, 1, 0 }, { 1, 1, 0.5 }, { 0, 0, 1 }, { 0, 1, 1 }, { 1, 0.36, 1 }, { 1, 1, 1 } }) do list[#list + 1] = { r = c[1], g = c[2], b = c[3], a = 1 } end
    for _, own in ipairs({ "FriendlyBlue", "EnemyOrange" }) do local c = CoD.GetColorBlindColorForPlayer(0, own) list[#list + 1] = { r = c.r, g = c.g, b = c.b, a = 1 } end
    if CoD.UpdateConsoleColors then CoD.UpdateConsoleColors({ controller = 0, colors = list }) end
end
-- not in a vehicle: messages wait as long as vehicleType is not an empty text
for k, v in pairs({ vehicleType = "", isVehicleOwner = true, outOfRange = false, zoomed = false, ammo = 0, ammoReady = 1, speed = 0, remainingTime = 1, damage = 0, engineRPM = 0,
    weaponRev = 0, pitch = 0, yaw = 0, roll = 0, altitude = 0, weaponHeat = 0, weaponOverheating = false, fullscreenFilter = 0,
    ["partDestroyed.0"] = false, ["partDestroyed.1"] = false, ["missileLockedOn.0"] = false, ["missileLockedOn.1"] = false, ["missileLockedOn.2"] = false, ["missileLockedOn.3"] = false, ["missileLockedOn.4"] = false }) do
    local m = Engine.CreateModel(Engine.GetModelForController(0), "vehicle." .. k); if Engine.GetModelValue(m) == nil then Engine.SetModelValue(m, v) end
end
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
-- the multiplayer minimap: `host.map` tells where on its picture the player stands, `host.spot0` to `host.spot15` who else is on it and `host.mark0` to `host.mark15` what. Facts: docs/t7.md "Minimap"
do
    local E, part, maps, items, strips = Engine, Enum.CompassType.COMPASS_TYPE_PARTIAL, {}, {}, {}
    local host = E.CreateModel(E.GetModelForController(0), "host")
    local map, spots, marks = E.CreateModel(host, "map"), {}, {}
    local function has(m, fields) for field, value in pairs(fields) do E.SetModelValue(E.CreateModel(m, field), value) end end
    local function get(m, field) return E.GetModelValue(E.CreateModel(m, field)) end
    has(map, { picture = "", range = 2000, yaw = 0, north = 0 })
    for n = 0, 15 do
        spots[n], marks[n] = E.CreateModel(host, "spot" .. n), E.CreateModel(host, "mark" .. n)
        has(spots[n], { team = 1, yaw = 0, picture = "", size = 18.75, alpha = 1 })
        has(marks[n], { team = 0, picture = "", size = 24, pulse = false })
    end
    local kGrow, kWide, kHigh = 1.33, 282, 163             -- the engine draws all icons a third larger
    local kIn, kFoe = { 0.09, 0.12 }, 0.75                 -- icons stop at this share of the box, enemies farther out
    local kCut = { 43.2 / 688, 29.9 / 400, 5 / 688, 5 / 400 }   -- the frame of the engine's mask
    local function tint(e, team)
        local own = E.GetModelValue(E.CreateModel(E.GetModelForController(0), "factions.playerFactionTeamEnum")) or 1
        local c = ColorSet[team == -1 and "PlayerYellow" or team == own and "FriendlyBlue" or team == 0 and "White" or "EnemyOrange"]
        e:setRGB(c.r, c.g, c.b)
    end
    local function box(e)
        local w, h = e:getWidth() or 0, e:getHeight() or 0
        if w > 0 and h > 0 then return w, h end
        return kWide, kHigh
    end
    local function draw()
        local x, y, wide, yaw, range = get(map, "x"), get(map, "y"), get(map, "width"), get(map, "yaw"), get(map, "range")
        for _, strip in ipairs(strips) do strip.at:setShaderVector(1, strip.start - yaw % 360 / 360, 0, 0, 0) end
        local high, name = get(map, "height") or wide, get(map, "picture")
        local there = x and y and wide
        local turn = yaw - get(map, "north")
        local c, s = math.cos(math.rad(turn)), math.sin(math.rad(turn))
        if name == "" then name = "compass_map_" .. tostring(__dvar("ui_mapname")) end
        for _, e in ipairs(maps) do
            e:__away(not there)
            if there then
                local w, h = box(e)
                local one = range / h                      -- the box is as high as the range
                e:setImage(RegisterImage(name)) e:setMaterial(LUI.UIImage.GetCachedMaterial("codlui_compass_add"))
                e:setShaderVector(0, x, y, one / wide, one / high) e:setShaderVector(1, c, s, w, h) e:setShaderVector(2, kCut[1], kCut[2], kCut[3], kCut[4])
            end
        end
        for _, list in ipairs(items) do
            local w, h = box(list.at)
            local one = h / range
            local function icon(key, picture, size, mx, my, angle, team, edge, pulse)
                local e = list[key]
                if not e then e = LUI.UIImage.new() e:__own() list.at:getParent():addElement(e) list[key] = e end   -- all of them, the later lies above
                if not (there and mx and my and picture and picture ~= "") then e:__away(true) return e end
                local u, v = (mx - x) * wide * one, (my - y) * high * one
                local dx, dy = c * u - s * v, s * u + c * v
                local px, py = w * (0.5 - kIn[1] * edge), h * (0.5 - kIn[2] * edge)
                local out = math.max(math.abs(dx) / px, math.abs(dy) / py, 1)   -- along the line to the middle
                dx, dy, size = dx / out, dy / out, size * kGrow
                e:__away(false) e:setImage(RegisterImage(picture)) e:setMaterial(pulse and LUI.UIImage.GetCachedMaterial("codlui_pulse") or nil)
                e:setLeftRight(false, false, dx - size / 2, dx + size / 2) e:setTopBottom(false, false, dy - size / 2, dy + size / 2) e:setZRot(angle) tint(e, team)
                return e
            end
            for n = 0, 15 do local m = marks[n] icon("mark" .. n, get(m, "picture"), get(m, "size"), get(m, "x"), get(m, "y"), 0, get(m, "team"), 1, get(m, "pulse")) end
            local own = E.GetModelValue(E.CreateModel(E.GetModelForController(0), "factions.playerFactionTeamEnum")) or 1
            for _, friend in ipairs({ true, false }) do    -- enemies lie above
                for n = 0, 15 do
                    local spot = spots[n]
                    local picture, team = get(spot, "picture"), get(spot, "team")
                    if picture == "" then picture = friend and "uie_t7_hud_waypoints_compassping_friendly_mp" or "uie_t7_hud_waypoints_compassping_enemy" end
                    local e = icon((friend and "friend" or "foe") .. n, (team == own) == friend and picture, get(spot, "size"), get(spot, "x"), get(spot, "y"), get(spot, "yaw") - yaw, team, friend and 1 or kFoe)
                    e:setAlpha(get(spot, "alpha"))
                end
            end
            icon("me", "uie_t7_hud_waypoints_compassping_player", 20, x, y, 0, -1, 1)
        end
    end
    local function watch(e)
        local function on(model, ...) for _, field in ipairs({ ... }) do e:subscribeToModel(E.CreateModel(model, field), draw, false) end end
        on(map, "picture", "x", "y", "width", "height", "range", "yaw", "north")
        for n = 0, 15 do on(spots[n], "x", "y", "yaw", "team", "picture", "size", "alpha") on(marks[n], "x", "y", "team", "picture", "size", "pulse") end
    end
    __element.setupCompassMap = function(e, kind) e:__away(true) if kind == part then maps[#maps + 1] = e watch(e) end end
    __element.setupCompassItems = function(e, kind) e:__away(true) if kind == part then items[#items + 1] = { at = e } end end
    __element.setupCompassOverlay = function(e) e:__away(true) end
    __element.setupHorizontalCompass = function(e, start)
        strips[#strips + 1] = { at = e, start = start }
        e:setMaterial(LUI.UIImage.GetCachedMaterial("codlui_strip")) e:setShaderVector(1, start, 0, 0, 0)
        e:subscribeToModel(E.CreateModel(map, "yaw"), draw, false)
    end
end
)LUA"
R"LUA(
-- a point outside of the frame moves along its line to the middle, the frame's corners are round. The insets are pixels of a 1080 line screen. Facts: docs/t7.md "Held at the edge"
local kWide, kHigh = 1280, 720
local function edge(x, y, left, right, top, bottom)
    local round, out = 157.5, false
    local x0, x1, y0, y1 = left / 1.5 - kWide / 2, kWide / 2 - right / 1.5, top / 1.5 - kHigh / 2, kHigh / 2 - bottom / 1.5
    local dx, dy = x - kWide / 2, y - kHigh / 2
    local function shrink(by) dx, dy, out = dx * by, dy * by, true end
    if dx < x0 then shrink(x0 / dx) elseif dx > x1 then shrink(x1 / dx) end
    if dy < y0 then shrink(y0 / dy) elseif dy > y1 then shrink(y1 / dy) end
    local cx, cy = dx < 0 and x0 + round or x1 - round, dy < 0 and y0 + round or y1 - round
    local u, v = dx - cx, dy - cy
    local far = math.sqrt(u * u + v * v)
    if far > round and u * dx > 0 and v * dy > 0 then dx, dy, out = cx + u / far * round, cy + v / far * round, true end
    return kWide / 2 + dx, kHigh / 2 + dy, out
end
-- downed players in zombies: `host.down0` to `host.down3` tell where each one is on the screen. Facts: docs/t7.md "Downed players"
do
    local E = Engine
    local host = E.CreateModel(E.GetModelForController(0), "host")
    local function shrink(distance)                        -- eased twice, as the engine does it
        local t = math.min(math.max((distance - 100) / 900, 0), 1)
        t = t * t * (3 - 2 * t)
        t = t <= 0.5 and 2 * t * t or 1 - 2 * (1 - t) * (1 - t)
        return 0.5 - 0.3 * t
    end
    __element.setupBleedOutWidget = function(e, controller, n)
        local own, down = e:getModel(), E.CreateModel(host, "down" .. n)
        for field, value in pairs({ x = 0, y = 0, distance = 0, state = 0, clock = 1 }) do E.SetModelValue(E.CreateModel(down, field), value) end
        local function get(field) return E.GetModelValue(E.CreateModel(down, field)) or 0 end
        local function put(field, value) if own then E.SetModelValue(E.CreateModel(own, field), value) end end
        local function place()
            local state, x, y, scale, out = get("state"), kWide / 2, kHigh / 2, 0.5, false
            if state ~= 3 then
                x, y, out = edge(get("x"), get("y"), 120, 120, 80, 80)
                out = out and state ~= 0
                if out then put("arrowAngle", math.deg(math.atan2(kHigh / 2 - y, x - kWide / 2))) scale = 0.43 else scale = shrink(get("distance")) end
            end
            e:setLeftRight(true, false, x, x) e:setTopBottom(true, false, y, y) e:setScale(scale)
            put("clockPercent", get("clock"))
            if state < 2 then put("bleedOutPercent", get("clock")) end   -- in the game a script sets this one
            put("stateFlags", state == 0 and 0 or 1 + (state >= 2 and 2 or 0) + (out and 4 or 0))
        end
        for _, field in ipairs({ "x", "y", "distance", "state", "clock" }) do e:subscribeToModel(E.CreateModel(down, field), place, false) end
        return n + 1 < 4                                   -- the script makes one more as long as this is true
    end
end
-- flags, bombs and other goals: `host.objective0` to `host.objective7` tell the name, whose it is, who stands in it and where it is on the screen. Facts: docs/t7.md "Markers in the world"
do
    local E, spots = Engine, {}
    local all = { name = "", state = 1, team = 0, progress = 0, friendly = false, enemy = false, inside = false, seen = true }
    local own = E.GetModelForController(0)
    local host = E.CreateModel(own, "host")
    for n = 0, 7 do
        spots[n] = E.CreateModel(host, "objective" .. n)
        for field, value in pairs(all) do E.SetModelValue(E.CreateModel(spots[n], field), value) end
        for _, field in ipairs({ "x", "y" }) do E.CreateModel(spots[n], field) end
    end
    local function get(n, field) local spot = spots[tonumber(n)] return spot and E.GetModelValue(E.CreateModel(spot, field)) end
    local function told(path) return tonumber(E.GetModelValue(E.CreateModel(own, path))) or 0 end
    local function ask(field) return function(_, n) return get(n, field) or all[field] end end
    local function mine() return told("factions.playerFactionTeamEnum") end
    E.GetTeamID = function(_, client) return client == 0 and mine() or 0 end
    E.GetObjectiveName = function(_, n) local name = get(n, "name") return name ~= "" and name or nil end
    E.GetObjectiveInfo = function(name) for _, goal in ipairs(goals()) do if goal.id == name then return goal end end end
    E.GetObjectiveState = function(_, n) return E.GetObjectiveName(0, n) and get(n, "state") or 0 end
    E.GetObjectiveTeam, E.GetObjectiveProgress, E.ObjectiveIsPlayerUsing = ask("team"), ask("progress"), ask("inside")
    E.ObjectiveIsTeamUsing = function(_, n, team) if team == mine() then return get(n, "friendly") or get(n, "inside") end return get(n, "enemy") end
    E.ObjectiveIsAnyOtherTeamUsing = function(_, n, team) return E.ObjectiveIsTeamUsing(0, n, team == mine() and -1 or mine()) end
    E.ObjectiveGetTeamUsingCount = function(_, n) return ((get(n, "friendly") or get(n, "inside")) and 1 or 0) + (get(n, "enemy") and 1 or 0) end
    E.GetObjectiveEntity = nothing                         -- no one carries it
    E.GetObjectivePosition = function() return 0, 0, 0 end

    local pads = kind == "mp_" and { 103, 52, 50, 0 } or kind == "cp_" and { 103, 52, 4, 30 } or { 10, 10, 4, 30 }
    local side, high, alpha = __element.setLeftRight, __element.setTopBottom, __element.setAlpha
    local pointers = setmetatable({}, { __mode = "k" })
    local function place(e)
        local n, box = e.__goal, e.__box
        local x, y = get(n, "x"), get(n, "y")
        if not e.__held and x and y then
            local out, wide, tall = false, box[2] - box[1], box[4] - box[3]
            if e.__clamp then
                x, y, out = edge(x, y, pads[1] * 1.5 + 54 - wide / 2, pads[2] * 1.5 + 54 - wide / 2, pads[3] * 1.5 + 54 - tall / 2, pads[4] * 1.5 + 54 - tall / 2)
                if out ~= (e.__out or false) then e.__out, e.__seen = out, nil e:processEvent({ name = out and "entity_container_clamped" or "entity_container_unclamped", controller = 0 }) end
            end
            side(e, true, false, x + box[1], x + box[2]) high(e, true, false, y + box[3], y + box[4])
            local seen = get(n, "seen") == true
            if not out and seen ~= e.__seen and e.SetWaypointState then e.__seen = seen e:SetWaypointState(seen and "waypoint_line_of_sight" or "waypoint_out_of_line_of_sight") end
            local arrow = pointers[e]
            if arrow then
                local _, _, l, r = arrow:getLocalLeftRight()
                local _, _, t, b = arrow:getLocalTopBottom()
                local ax, ay = x + (box[1] + box[2] + l + r) / 2, y + (box[3] + box[4] + t + b) / 2
                arrow:setZRot(math.deg(math.atan2(kHigh / 2 - ay, ax - kWide / 2)) + arrow.__turn)
            end
        end
        local shown = (x and y or e.__held) and not (kind == "mp_" and told("isInPrematchPeriod") == 1) and 1 or 0
        if e.__fade and x and y then                       -- while aiming, those near the middle fade
            local u, v = x + box[1] + (box[1] + box[2]) / 2 - kWide / 2, y + box[3] + (box[3] + box[4]) / 2 - kHigh / 2
            local rest = 1 - math.min(math.max(told("host.ads"), 0), 1)
            shown = shown * (rest + (1 - rest) * math.min((u * u + v * v) / 90000, 1))
        end
        alpha(e, (e.__alpha or 1) * shown)
    end
    function __element.setupWaypointContainer(e, n)
        local first = not e.__goal
        e.__goal = n
        if first then
            local _, _, l, r = e:getLocalLeftRight()
            local _, _, t, b = e:getLocalTopBottom()
            e.__box = { l, r, t, b }
            e.setLeftRight = function(_, a, b2, left, right) if e.__held then return side(e, a, b2, left, right) end e.__box[1], e.__box[2] = left, right place(e) end
            e.setTopBottom = function(_, a, b2, top, bottom) if e.__held then return high(e, a, b2, top, bottom) end e.__box[3], e.__box[4] = top, bottom place(e) end
            e.setAlpha = function(_, value) e.__alpha = value place(e) end
            for _, field in ipairs({ "x", "y", "seen" }) do e:subscribeToModel(E.CreateModel(spots[n], field), function() place(e) end, false) end
            for _, path in ipairs({ "host.ads", "isInPrematchPeriod" }) do e:subscribeToModel(E.CreateModel(own, path), function() place(e) end, false) end
        end
        place(e)
    end
    function __element.setEntityContainerClamp(e, on) e.__clamp = on end
    function __element.setEntityContainerFadeWhenTargeted(e, on) e.__fade = on end
    function __element.setEntityContainerStopUpdating(e, held) e.__held = held end
    for _, name in ipairs({ "setEntityContainerScale", "setEntityContainerScaleClamp", "setEntityContainerFadeWhenInCombat", "setEntityContainerHideOutRange", "clearEntityMidpoint" }) do __element[name] = nothing end
    function __element.setupEdgePointer(e, turn) local at = e:getParent() e.__turn = turn if at then pointers[at] = e if at.__goal then place(at) end end end
    function __element.setupUIElement(e) local at = e:getParent() if at and pointers[at] == e then pointers[at] = nil end end
    function __element.setup3dPointer(e) e:setAlpha(0) end   -- points where a carried thing's top points, there is none here
    function __element.setupDistanceIndicator(e) e:setText("") end

    local function tell(n, field)
        local goal = E.CreateModel(own, "objective" .. n)
        local function put(name, value) E.SetModelValue(E.CreateModel(goal, name), value) end
        put("state", E.GetObjectiveState(0, n)) put("progress", get(n, "progress"))
        put("clientUseMask", (get(n, "friendly") and 1 or 0) + (get(n, "enemy") and 2 or 0) + (get(n, "inside") and 4 or 0))
        if field == "team" then E.ForceNotifyModelSubscriptions(E.CreateModel(goal, "updateTime")) end
        if field == "name" and E.GetObjectiveName(0, n) then local new = E.CreateModel(own, "newObjectiveType0") E.SetModelValue(new, n) E.ForceNotifyModelSubscriptions(new) end
    end
    for n = 0, 7 do E.SetModelValue(E.CreateModel(own, "objective" .. n .. ".entNum"), 1023) E.CreateModel(own, "objective" .. n .. ".updateTime") end
    local heard = false
    function __objectives(m)
        if heard then return end
        heard = true
        for n = 0, 7 do
            for field in pairs(all) do if field ~= "seen" then m:subscribeToModel(E.CreateModel(spots[n], field), function() tell(n, field) end, false) end end
            if E.GetObjectiveName(0, n) then tell(n, "name") end
        end
    end
end
)LUA"
R"LUA(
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
