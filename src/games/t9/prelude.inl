R"LUA(
-- LuaJIT's own modules
do
    local word = 4294967296
    local function signed(n) n = n % word return n >= 2147483648 and n - word or n end
    local function each(f) return function(a, ...)
        a = (a or 0) % word
        for _, b in ipairs({ ... }) do local r, one, x, y = 0, 1, a, b % word while x > 0 or y > 0 do local p, q = x % 2, y % 2 if f(p, q) then r = r + one end x, y, one = (x - p) / 2, (y - q) / 2, one * 2 end a = r end
        return signed(a)
    end end
    local bit = { tobit = signed, band = each(function(p, q) return p + q == 2 end), bor = each(function(p, q) return p + q > 0 end), bxor = each(function(p, q) return p ~= q end) }
    function bit.bnot(a) return signed(-1 - a) end
    function bit.lshift(a, n) return signed((a % word) * 2 ^ (n % 32)) end
    function bit.rshift(a, n) return signed(math.floor((a % word) / 2 ^ (n % 32))) end
    function bit.arshift(a, n) return signed(math.floor(signed(a) / 2 ^ (n % 32))) end
    local own, load = { bit = bit, ["table.new"] = function() return {} end }, require
    function require(name) return own[name] or load((name:gsub("%.lua$", ""))) end
end
-- a hash is a text here, and of the type xhash
do
    local known = {}
    function __hashes(names) for n in names:gmatch("%S+") do known[n] = true end end
    function __type(v) local t = type(v) return t == "string" and (known[v] or v:find("^x64_%x+$")) and "xhash" or t end
end
do
    local a = Enum.LUIAlignment
    a.LUI_ALIGNMENT_HORIZONTAL_SHRINK_TO_FIT, a.LUI_ALIGNMENT_HORIZONTAL_NEVER_WRAP, a.LUI_ALIGNMENT_HORIZONTAL_SHRINK_AND_WRAP, a.LUI_ALIGNMENT_HORIZONTAL_WRAP = 64, 128, 256, 512
    a.LUI_ALIGNMENT_VERTICAL_EXTEND, a.LUI_ALIGNMENT_VERTICAL_SHRINK_TO_FIT = 1024, 2048
    a.LUI_ALIGNMENT_HORIZONTAL_MASK, a.LUI_ALIGNMENT_HORIZONTAL_BOUNDS_MASK = 7, 960
end
do
    local p, w = Enum.LUIProperty, Enum.LUITween
    p.LUIPROPERTY_LEFTRIGHT, p.LUIPROPERTY_TOPBOTTOM, p.LUIPROPERTY_RGB, p.LUIPROPERTY_ALPHA, p.LUIPROPERTY_SCALE, p.LUIPROPERTY_XROT, p.LUIPROPERTY_YROT, p.LUIPROPERTY_ZROT, p.LUIPROPERTY_ZOOM = 1, 2, 3, 4, 5, 6, 7, 8, 9
    p.x64_14934155CE4D4621, p.x64_5229A7B2ED9D32CF = 1, 2
    p.x64_0E92022D60322C16, p.x64_21EAD7D54FC2C33E, p.x64_1B117E47F05412E0, p.x64_0B3D603266710D0A = 20, 21, 22, 23   -- the first only waits, the second is the font height
    for n = 0, 4 do p["LUIPROPERTY_SHADERVECTOR" .. n] = 10 + n end
    w.LUITWEEN_NONE, w.LUITWEEN_LINEAR, w.LUITWEEN_BACK, w.LUITWEEN_BOUNCE, w.LUITWEEN_ELASTIC, w.LUITWEEN_EASE_IN, w.LUITWEEN_EASE_OUT, w.LUITWEEN_EASE_BOTH = 64, 1, 4, 8, 2, 16, 32, 48
    local begin = __element.__begin
    function __element.beginAnimation(e, ms, how, property)
        how, property = how or 0, property or 0
        local function has(bit) return math.floor(how / bit) % 2 == 1 end
        begin(e, "keyframe_" .. property, ms, has(16), has(32), has(64) and 4 or has(2) and 1 or has(4) and 2 or has(8) and 3 or 0, property)
    end
end
for _, k in ipairs({ "x64_60C9A2E7B51E9104", "x64_25BAE0ABDC7E9763", "x64_63547C5D0B2C5755", "x64_652D1EC96235A337", "x64_612BE178E63459A2", "x64_5116BB6C058035E8", "x64_466F984E21516AD0", "x64_16968CC04CCEB276", "x64_221D56F92F014E48", "x64_256266FC7779468B", "x64_7F76B3DE63278462", "x64_4375BC176975B419", "x64_591EBA71C5F68727" }) do
    __element[k] = function() __miss("element:" .. k) end
end
-- a data source has all its fields from the start. __models has the game's definitions, __fields says what any other field begins with
do
    local E, open, methods = Engine, {}, getmetatable(Engine.GetGlobalModel()).__index
    local first, own = { b = false, s = "", n = 0 }, { adsZoomPercent = -1, SDBombClient = -1, activeObjectiveID = -1, playerEnergyRatio = 1, x64_421CC80875AB27E5 = 0 }
    __fields, __models = { rank = "n", self_revives = "n" }, {}
    local none, unset = "x64_0000000000000000", { defending = true, color = true }    -- only a mode with a bomb, or an objective, gives them a value
    local zero = { i = 0, f = 0, u = 0, b = false, s = "", h = none, p = "blacktransparent" }
    open[E.GetGlobalModel()], open[E.GetModelForController(0)] = true, true
    __numbers = {}                                      -- the hashes of 0 to 99
    local function begin(v, name)
        if not v or E.GetModelValue(v) ~= nil then return v end
        local field = string.match(tostring(name), "[^.]*$")
        local value = own[field]
        if unset[field] then return v end
        if value == nil then value = first[__fields[field]] end
        if value ~= nil then E.SetModelValue(v, value) end
        return v
    end
    debug.setmetatable(E.GetGlobalModel(), { __index = function(m, k)
        k = __numbers[k] or k
        local v = methods(m, k)
        if __absent[k] or not open[m] or type(v) == "function" then return v end
        if v ~= nil then open[v] = true return begin(v, k) end
        v = E.CreateModel(m, tostring(k))
        open[v] = true
        return v
    end })
    local create = E.CreateModel
    function E.CreateModel(m, name, ...)
        return begin(create(m, __numbers[name] or name, ...), name)
    end
    local function fill(m, def, deep)
        def, open[m] = __models[def], true
        for _, f in ipairs(def or {}) do
            local kind, name, value = f[1], __numbers[f[2]] or f[2], zero[f[1]]
            local v = create(m, name)
            if v then
                if own[name] ~= nil then value = own[name] elseif unset[name] then value = nil
                elseif kind == "x" then value = first[__fields[name]] if value == "" then value = none end    -- said to be a hash, but holds anything
                elseif kind == "e" then value = 0 end
                if kind ~= "t" and value ~= nil and E.GetModelValue(v) == nil then E.SetModelValue(v, value) end
                open[v] = true
                if kind == "t" and deep < 8 then fill(v, f[3], deep + 1) end
            end
        end
    end
    function E.x64_613F6077C07BAAD8(name, of)
        local def = __models[name]
        local path = def and def.path ~= "" and def.path or tostring(name)
        local root = def and def.root == "g" and E.GetGlobalModel() or E.GetModelForController(0)
        local m = create(root, (of == nil or of == 0 or root == E.GetGlobalModel()) and path or path .. "." .. tostring(of))
        if open[m] ~= name then fill(m, name, 0) open[m] = name end
        return m
    end
    function E.x64_6FBCEA1AE9D0CF53(m, def) fill(m, def, 0) end    -- gives a model the fields of a definition
    -- what is known of a player
    function E.GetModelForClient(client) return E.x64_613F6077C07BAAD8("Clients", client or 0) end
end
-- the engine's names for element functions ignore case, and one it alone knows does nothing here
do
    local ready, own = __ready, {}
    for k, f in pairs(__element) do own[string.lower(k)] = f end
    function __ready()
        ready()
        setmetatable(LUI.UIElement, { __index = function(e, k)
            if type(k) == "string" and string.find(k, "__", 2, true) then return end
            local f = __element[k]
            if f ~= nil or type(k) ~= "string" then return f end
            f = own[string.lower(k)]
            if not f and string.find(k, "^[Ss]etup%a*Compass") then __miss("element:" .. k) f = __element.__away end    -- the engine draws the map, and there is none
            if not f and (string.find(k, "^[Ss]et%u") or string.find(k, "^[Ss]etup%u")) then __miss("element:" .. k) f = function() end end
            if f then __element[k] = f end
            return f
        end })
    end
end
-- what the scripts ask the engine
do
    local E = Engine
    E.GetMaxLocalControllers = function() return 1 end
    E.IsControllerBeingUsed = function(c) return c == 0 end
    E.IsInGame = function() return true end
    E.CreateModel(E.GetGlobalModel(), "lobbyRoot.mainMode"):set(E.CurrentSessionMode())
    E.x64_231EA7772F299307 = function() return __dvar("g_gametype") end
    E.x64_67F8853DC3581AA4 = function(align) return align end     -- an alignment as the language has it
    for n = 0, 3 do local reward = E.GetModelForController(0).killstreaks["killstreak" .. n] reward.rewardAmmo:set(0) reward.rewardSlot:set(n) reward.RewardImage:set("") end
    E.GetProfileVarInt = function(_, name) return name == "show_compass" and 1 or 0 end
    E.lobbygetgametype = function() return __dvar("g_gametype") end
    E.x64_4E41F38A14C0A969 = function() return 1 end   -- points a rank needs
    E.x64_2EDFAB4EF47D2E2C = function() return 0 end   -- and has
    E.x64_1787E4B8EABFC69E = function() return {} end  -- the table of game types
    E.GetCurrentGameType = E.lobbygetgametype
    E.x64_1412F5A7061AC076 = function() return string.sub(__dvar("ui_mapname") or "", 1, 3) == "mp_" and 12 or 4 end   -- players at most
    E.getdvarint = function(name) return tonumber(__dvar(name) or 0) or 0 end
    E.getdvarbool = function(name) local v = __dvar(name) return v == true or (tonumber(v or 0) or 0) ~= 0 end
    for n = 0, 11 do E.CreateModel(E.GetModelForClient(n), "x64_120C7A81DC806F29"):set(0) end    -- no one stands beyond the edge of the map
    local bare = Enum.dismembermentType.x64_137EDC55BB63BA33    -- asked first it is 0: a gun without an ammo mod
    E.GetModelForController(0).playerAbilities.playerGadget0.state:set(0)    -- no gadget in hand
    E.x64_26341D58561B3B7E = function(weapon) return weapon end   -- the item of a weapon, and its number
    E.x64_2D97229B24C685D5 = function() return 1 end
    E.IsItemIndexRestricted = function() return false end
    local shown = E.CreateModel(E.GetGlobalModel(), "codcasterShown")
    shown:create("codcaster_scorestreaks"):set(1)
    E.GetRoundsPlayed = function() return E.x64_613F6077C07BAAD8("game_score").roundsPlayed:get() or 0 end
    E.StorageGetBuffer = function(_, kind) return kind == Enum.storageFileType.x64_20B587FF9EBEDBF1 and shown or nil end    -- what a spectator wants to see, asked of players too
    E.x64_008D3BAABB86A1C1 = function(_, key) return key == "scorestreak_zm" end   -- keys that are bound
    E.x64_4826623BDBA136EF = function() return false end   -- lethal and tactical share one place
    local setting = E.GetGametypeSetting
    E.GetGametypeSetting = function(name, ...) if name == "x64_5462586BDCE0346E" then return 1 end local v = setting and setting(name, ...) or 0 return v == 0 and name == "killstreakEarn" and 2 or v end    -- each player of a team has a color, each streak its own score
    -- the same settings as models
    local rules = E.CreateModel(E.GetGlobalModel(), "GametypeSettings")
    E.GetGametypeSettings = function() return setmetatable({}, { __index = function(_, name) local m = E.CreateModel(rules, name) if m:get() == nil then m:set(E.GetGametypeSetting(name)) end return m end }) end
    E.IsShipBuild = function() return true end
    E.IsWeaponType = function() return false end
    E.GetLanguage = function() return "english" end
    E.ProfileFloat = function() return 0.5 end
    local kind = string.sub(__dvar("ui_mapname") or "", 1, 3)
    if kind == "mp_" then __dvar("g_gametype", "tdm") elseif kind == "wz_" then __dvar("g_gametype", "zsurvival") end
    local bundles = {}
    E.x64_2E00B2F29271C60B = function(name)    -- a script bundle by its name
        name = tostring(name or "")
        if bundles[name] == nil then bundles[name] = name ~= "" and __data(name) or false end
        return bundles[name] or nil
    end
    local spelled = {}
    E.x64_1C53F8D38DF9042B = function(text)    -- a text's hash
        if type(text) ~= "string" or text == "" or string.find(text, "^x64_%x+$") then return text end
        if not spelled[text] then spelled[text] = __data("name:" .. text) end
        return spelled[text]
    end
    E.isvalidxhash = function(v) return __type(v) == "xhash" and v ~= "x64_0000000000000000" end
    E.x64_7A7E3CD65E63086F = function(name)    -- a list of script bundles by its name
        local list = {} for _, one in ipairs(name and __data("list:" .. tostring(name)) or {}) do list[#list + 1] = E.x64_2E00B2F29271C60B(one) end
        return list
    end
    E.GetRecentlyUnlockedItems = function() return {} end
    E.x64_31E3879635546DDD = function() return 0 end     -- prestige
    E.GetRank = function() return 1 end
    E.KeyBinding = function(_, command) return command == "+activate" and "F" or "" end
    E.x64_48CEA60E5E63C93B = E.GetRank            -- a player's rank, and the highest of a season
    E.x64_76212F4F1BECA90C = function() return 1000 end
    -- the hash 0 is no text and no picture
    local none, localize, picture = "x64_0000000000000000", E.LocalizeHash, RegisterImage
    E.LocalizeHash = function(name, ...) return name == none and "" or localize(name, ...) end
    function RegisterImage(name) return (name == "" or name == none) and "blacktransparent" or picture(name) end
end
-- flags, bombs and hardpoints: `host.objective0` to `host.objective7` tell the name, the state, whose it is and who stands in it
do
    local E, goals = Engine, {}
    local fields = { name = "", state = 1, team = 0, progress = 0, flags = 0, friendly = false, enemy = false, inside = false, allies = 0, axis = 0, clamped = false, direction = 0, scale = 1 }
    local host = E.CreateModel(E.GetModelForController(0), "host")
    for n = 0, 7 do
        goals[n] = E.CreateModel(host, "objective" .. n)
        for field, value in pairs(fields) do local m = E.CreateModel(goals[n], field) if m:get() == nil then m:set(value) end end
        E.CreateModel(goals[n], "screenX") E.CreateModel(goals[n], "screenY")
    end
    local function get(n, field) local g = goals[tonumber(n)] return g and E.CreateModel(g, field):get() end
    local function ask(field) return function(_, n) return get(n, field) or fields[field] end end
    local function mine() return E.x64_613F6077C07BAAD8("factions").playerFactionTeamEnum:get() or 0 end
    E.GetObjectiveName = function(_, n) local name = get(n, "name") return name ~= "" and name or nil end
    -- a script joins a field's hash and a number
    local joined = { __index = function(t, k) if type(k) == "string" and string.find(k, "^x64_%x%x%x%x%x%x%x%x%x%x%x%x%x%x%x%x.") then return rawget(t, __data("hash:" .. k)) end end }
    E.GetObjectiveInfo = function(name) local o = name and __data("objective:" .. tostring(name)) return o and setmetatable(o, joined) or nil end
    E.GetObjectiveState = function(_, n) return E.GetObjectiveName(0, n) and get(n, "state") or 0 end
    E.GetObjectiveTeam, E.GetObjectiveProgress, E.GetObjectiveGamemodeFlags = ask("team"), ask("progress"), ask("flags")
    E.ObjectiveGetTeamUsingCount = function(_, n) return ((get(n, "friendly") or get(n, "inside")) and 1 or 0) + (get(n, "enemy") and 1 or 0) end
    E.ObjectiveIsPlayerUsing, E.x64_0374C7CE64998851, E.x64_25F96FB97DA543D0 = ask("inside"), ask("friendly"), ask("enemy")
    E.x64_5B5630E413946D81 = function(_, n) return (get(n, "team") or 0) ~= 0 end        -- it is owned
    E.x64_69FA966B8D63B7AF = function(_, n) local team = get(n, "team") or 0 return team ~= 0 and team == mine() end
    E.x64_517BB326A8B42F2E = function() return true end                                  -- a team may see it
    E.getteamplatoon = function() return Enum.x64_78EE86CE494064A7.platoon_none end      -- teams of teams, only in the large modes
    E.GetObjectivePosition = function() return 0, 0, 0 end
    E.x64_4C43D7E71B1CA70B = function() return -1 end                                    -- the player who has it
    local team = E.GetTeamID
    E.GetTeamID = function(c, client, ...) local own = mine() return client == 0 and own ~= 0 and own or team(c, client, ...) end

    -- the engine moves a marker to its place in the world: `screenX` and `screenY` in units from the middle of the screen. Without them only one the player stands in shows
    local shown = {}
    local function place(e)
        if e.__held then return end
        local x, y, w, h = get(e.objId, "screenX"), get(e.objId, "screenY"), e._halfWidth, e._halfHeight
        e:__away(x == nil or y == nil or not w)
        if x and y and w then e:setLeftRight(0.5, 0.5, x - w, x + w) e:setTopBottom(0.5, 0.5, y - h, y + h) e:setScale(e.__far and get(e.objId, "scale") or 1) end
    end
    function __element.setupWaypointContainer(e, _, n) shown[n] = e e.objId = n place(e) end
    function __element.setEntityContainerScale(e, on) e.__far = on place(e) end        -- the engine makes far ones smaller
    function __element.setEntityContainerStopUpdating(e, held) e.__held = held e:__away(not held) end

    local function tell(n, field)
        local list = E.x64_613F6077C07BAAD8("objectives_info")
        local o = list:create(n)
        if field == "screenX" or field == "screenY" or field == "scale" then if shown[n] and shown[n].objId == n then place(shown[n]) end return end
        o:create("state"):set(E.GetObjectiveState(0, n))
        o:create("team"):set(get(n, "team"))
        o:create("gamemodeFlags"):set(get(n, "flags"))
        o:create("alliesContesting"):set(get(n, "allies")) o:create("axisContesting"):set(get(n, "axis"))
        o:create("Progress"):set(get(n, "progress"))
        o:create("clamped"):set(get(n, "clamped"))
        o:create("direction"):set(get(n, "direction"))
        o:create("clientUseMask"):set((get(n, "friendly") and 1 or 0) + (get(n, "enemy") and 2 or 0) + (get(n, "inside") and 4 or 0))
        if field == "flags" then o:create("forceUpdate") E.ForceNotifyModelSubscriptions(o.forceUpdate) end
        if field == "name" and E.GetObjectiveName(0, n) and not list.newObjective:set(n) then E.ForceNotifyModelSubscriptions(list.newObjective) end
    end
    function __objectives(m)
        local list = E.x64_613F6077C07BAAD8("objectives_info")
        for n = 0, 7 do
            local o = list:create(n)
            E.x64_6FBCEA1AE9D0CF53(o, "x64_7059DF2BAFFBFC38")
            o:create("entNum"):set(-1)                                                  -- no one carries it
            for _, field in ipairs({ "name", "state", "team", "progress", "flags", "friendly", "enemy", "inside", "allies", "axis", "clamped", "direction", "screenX", "screenY", "scale" }) do
                m:subscribeToModel(E.CreateModel(goals[n], field), function() tell(n, field) end, false)
            end
            if E.GetObjectiveName(0, n) then tell(n, "name") end
        end
    end
end
-- a kill for the feed: `host.kill` tells who and with what, a new `count` posts it. Client 0 is the player, team 0 is none
do
    local E, color, how = Engine, Enum.x64_197A8DF5F2FA8BD5, Enum.x64_752177B239BFECC1
    local none, friend, enemy, own = color.x64_54A8B270BE295E3E, color.x64_14D3BDE8AD3D7704, color.x64_2F51088437AB5AF5, color.x64_2207FC901B92D0D9
    local names = { [friend] = "FriendlyBlue", [enemy] = "EnemyOrange", [own] = "PlayerYellow" }
    E.x64_1F8C039759157EA2 = function(_, index) local c = ColorSet[names[index] or "White"] return c.r, c.g, c.b end
    local kill = E.CreateModel(E.CreateModel(E.GetModelForController(0), "host"), "kill")
    for field, value in pairs({ attacker = "", victim = "", attackerTeam = 0, victimTeam = 0, attackerClient = -1, victimClient = -1, weapon = "", mod = "mod_rifle_bullet", count = 0 }) do
        E.SetModelValue(E.CreateModel(kill, field), value)
    end
    local function get(field) return E.GetModelValue(E.CreateModel(kill, field)) end
    local function side(who)
        if get(who .. "Client") == 0 then return own end
        local team, mine = get(who .. "Team"), E.x64_613F6077C07BAAD8("factions").playerFactionTeamEnum:get()
        return team == 0 and none or team == mine and friend or enemy
    end
    local function post()
        local feed = E.x64_613F6077C07BAAD8("hud_items").Obituary
        local at = E.GetModelValue(E.GetModel(feed, "currentIndex")) if not at then return end
        local line, gun = E.CreateModel(feed, "Line" .. at), __weapons[get("weapon")]
        for field, value in pairs({ Attacker = get("attacker"), Victim = get("victim"), attackerColor = side("attacker"), victimColor = side("victim"), attackerClientNum = get("attackerClient"), victimClientNum = get("victimClient"),
            weaponKillIcon = gun and gun.kill or "x64_0000000000000000", mod = how[E.x64_1C53F8D38DF9042B(get("mod"))], ignoreModIconOverride = false }) do E.CreateModel(line, field):set(value) end
        E.ForceNotifyModelSubscriptions(feed)
    end
    function __kills(m) m:subscribeToModel(E.CreateModel(kill, "count"), post, false) end
end
-- the round minimap: `host.map` tells where on its picture the player stands, `mapX` and `mapY` of an objective, `host.spot0` to `host.spot15` who else is on it and `host.mark0` to `host.mark15` what. Places are shares of the picture, 16 by 9
do
    local E, part, maps, items = Engine, Enum.CompassType.COMPASS_TYPE_PARTIAL, {}, {}
    local host = E.CreateModel(E.GetModelForController(0), "host")
    local map, spots, marks = E.CreateModel(host, "map"), {}, {}
    E.SetModelValue(E.CreateModel(map, "picture"), "")
    -- units a picture is wide, measured. Without a line 480, a quarter for each of its pixels
    local widths = { zm_silver = 1688, zm_silver_underground = 1688, zm_gold = 1688, zm_gold_firebase = 3376, zm_platinum = 2251, zm_platinum_underground = 2251, zm_tungsten = 5700, sr_golova = 4138, sr_forest = 4275, sr_ski = 3768, sr_sanatorium = 4212, zm_tungsten_underground = 1970 }
    for _, field in ipairs({ "x", "y", "width", "sweep", "jammed" }) do E.CreateModel(map, field) end
    for n = 0, 15 do
        spots[n] = E.CreateModel(host, "spot" .. n)
        for _, field in ipairs({ "x", "y" }) do E.CreateModel(spots[n], field) end
        for field, value in pairs({ team = 0, yaw = 0, picture = "", size = 26, alpha = 1, client = -1 }) do E.SetModelValue(E.CreateModel(spots[n], field), value) end
        marks[n] = E.CreateModel(host, "mark" .. n)
        for _, field in ipairs({ "x", "y", "picture" }) do E.CreateModel(marks[n], field) end
    end
    local function get(m, field) return E.GetModelValue(E.CreateModel(m, field)) end
    local kind = string.sub(__dvar("ui_mapname") or "", 1, 3)
    local zombies = kind == "zm_" or kind == "wz_"
    local function tint(e, team)
        if team == -1 and zombies then e:setRGB(CoD.WZUtility.TeamPlayerColorForClientNum(0, 0)) return end
        local own = E.x64_613F6077C07BAAD8("factions").playerFactionTeamEnum:get()
        local c = team == -1 and { r = 1, g = 0.94, b = 0 } or ColorSet[team == 0 and "White" or team == own and "FriendlyBlue" or "EnemyOrange"]
        e:setRGB(c.r, c.g, c.b)
    end
    local kGoal = 36
    local kEdge, kRadius, kBox = 143, 134, 145
    -- pictures of 4 by 4 frames, 30 a second: helicopters, which stay at the edge, players who fire and radiation
    local helicopters = { x64_19045DDDE1FB7F25 = true, x64_0A6A2A558ED7BEC6 = true, x64_691C5B728DD21964 = true, x64_7299FE976394B75F = true, x64_0224D438F4479E68 = true }
    local books = { ui_hud_squadspawn_player_fire_flipbook = true, x64_0709BD77D82945E9 = true, x64_169308E654D283F4 = true, x64_4CCC3BC4D4501214 = true }
    function __element.setupCompassMap(e, kind) e:__away(true) if kind == part then maps[#maps + 1] = e end end
    function __element.setupCompassItems(e, kind) e:__away(true) if kind == part then items[#items + 1] = { at = e } end end
    function __element.x64_591EBA71C5F68727(e) e:__away(true) end                       -- the zones of a mode
    -- the script gives each objective its picture, its color and whether it may pulse
    local icons, draw = {}
    local kPart = Enum.x64_71137C6C9ACC89A8.x64_350C26EBB1ECF25E
    function E.SetObjectiveIcon(_, n, kind, picture, r, g, b) if kind == kPart then icons[n] = { picture = picture, r = r or 1, g = g or 1, b = b or 1, pulse = icons[n] and icons[n].pulse } draw() end end
    function E.ClearObjectiveIcon(_, n, kind) if kind == kPart and icons[n] then icons[n] = nil draw() end end
    function E.SetObjectiveIconPulse(_, n, kind, on) if kind == kPart and icons[n] then icons[n].pulse = on draw() end end
    -- a flag pulses while one team alone takes it, not for the player who stands on it. With both teams on it, it has two halves
    local function pulses(goal) return get(goal, "progress") > 0 and get(goal, "friendly") ~= get(goal, "enemy") and not get(goal, "inside") end
    local function contested(goal) return get(goal, "enemy") and (get(goal, "friendly") or get(goal, "inside")) end
    function draw()
        local x, y, wide, name = get(map, "x"), get(map, "y"), get(map, "width"), get(map, "picture")
        local yaw = E.GetModelForController(0).hudItems.yaw:get() or 0
        local c, s = math.cos(math.rad(yaw)), math.sin(math.rad(yaw))
        if name == "" then name = "i_compass_map_" .. tostring(E.GetCurrentMap()) end
        -- Outbreak has pictures of its own, sr_ is its short name
        if __dvar("g_gametype") == "zsurvival" then name = string.gsub(string.gsub(name, "^i_compass_map_[wm][zp]_", "i_compass_map_sr_"), "_ski_slopes$", "_ski") end
        local outbreak = string.find(name, "^i_compass_map_sr_")
        local dim = outbreak and 0.9 or 1   -- its map is darker than the picture, measured
        wide = wide or widths[string.match(name, "^i_compass_map_(.*)")] or outbreak and 4098 or 480
        for _, e in ipairs(maps) do
            e:__away(not x or not y)
            if x and y then
                e:setImage(RegisterImage(name)) e:setMaterial(LUI.UIImage.GetCachedMaterial("codlui_map")) e:setRGB(dim, dim, dim)
                e:setShaderVector(0, x, y, 1 / wide, 16 / 9 / wide) e:setShaderVector(1, c, s, 310, kRadius) e:setShaderVector(2, 0, 0, 0, 1) e:setShaderVector(3, get(map, "jammed") or 0, 0, 0, 0)
            end
        end
        local jammed = (get(map, "jammed") or 0) > 0        -- the noise covers all but the player
        for _, list in ipairs(items) do
            -- all are made in this order, the later lies above
            local function icon(key, picture, size, mx, my, turn, team, edge, look)
                local e = list[key]
                if not e then e = LUI.UIImage.new(0.5, 0.5, 0, 0, 0.5, 0.5, 0, 0) e:setMaterial(LUI.UIImage.GetCachedMaterial("codlui_icon")) list.at:getParent():addElement(e) list[key] = e end
                if not (x and y and mx and my and picture) then e:__away(true) return end
                local u, v = (mx - x) * wide, (my - y) * wide * 9 / 16
                local dx, dy = c * u - s * v, s * u + c * v
                local far = math.sqrt(dx * dx + dy * dy)
                local flies = helicopters[picture]
                if edge and far > kEdge then dx, dy, size = dx * kEdge / far, dy * kEdge / far, size * 2 / 3 end
                if flies and far > kBox then dx, dy = dx * kBox / far, dy * kBox / far end
                e:__away(jammed and key ~= "me" or not edge and not flies and far > kBox)
                local cells = (flies or books[picture]) and 4 or 0
                e:setShaderVector(0, cells, cells, 30, look and look.pulse and pulses(look.goal) and 1 or 0)
                e:setImage(RegisterImage(picture)) e:setLeftRight(0.5, 0.5, dx - size / 2, dx + size / 2) e:setTopBottom(0.5, 0.5, dy - size / 2, dy + size / 2) e:setZRot(turn) if look then e:setRGB(look.r, look.g, look.b) else tint(e, team) end
                local half = look and look.pulse and contested(look.goal) and ColorSet.FriendlyBlue
                if half then e:setRGB(ColorSet.EnemyOrange.r, ColorSet.EnemyOrange.g, ColorSet.EnemyOrange.b) end
                e:setShaderVector(1, half and half.r or 0, half and half.g or 0, half and half.b or 0, half and 1 or 0)
                return far, math.deg(math.atan2(-dx, -dy)) % 360   -- counterclockwise, 0 is up
            end
            for n = 0, 15 do icon("mark" .. n, get(marks[n], "picture"), kGoal, get(marks[n], "x"), get(marks[n], "y"), 0, 0) end
            for n = 0, 15 do
                local spot = spots[n]
                local own = get(spot, "picture")
                local far, angle = icon("spot" .. n, own ~= "" and own or "icon_minimap_player_mp", get(spot, "size"), get(spot, "x"), get(spot, "y"), get(spot, "yaw") - yaw, get(spot, "team"))
                list["spot" .. n]:setAlpha(get(spot, "alpha"))
                -- a player beyond the edge leaves a mark on the ring, drawn by the script
                local who = get(spot, "client")
                if who >= 0 then
                    local player = E.GetModelForClient(who)
                    if angle then E.CreateModel(player, "x64_1484C96FA2B8E45E"):set(angle) end
                    E.CreateModel(player, "x64_120C7A81DC806F29"):set(far and far > kBox and get(spot, "alpha") or 0)
                end
            end
            icon("me", "icon_minimap_player_mp", 26, x, y, 0, -1)
            for n = 0, 7 do
                local goal = E.CreateModel(host, "objective" .. n)
                local shown = E.GetObjectiveName(0, n) and E.GetObjectiveState(0, n) == 1
                local look = shown and icons[n]
                if look then look.goal = goal end
                icon("goal" .. n, look and look.picture, kGoal, get(goal, "mapX"), get(goal, "mapY"), 0, 0, true, look)
            end
            -- the line of a spy plane runs over the picture's width and a margin on both sides, its picture trails behind it over all icons
            local at, box, thick = get(map, "sweep"), 310, 0.935
            if not list.sweep then
                list.sweep = LUI.UIImage.new(0.5, 0.5, -box / 2, box / 2, 0.5, 0.5, -box / 2, box / 2)
                list.sweep:setImage(RegisterImage("compass_radarline")) list.sweep:setMaterial(LUI.UIImage.GetCachedMaterial("codlui_sweep")) list.sweep:setRGB(0.65, 0.65, 0.65) list.at:getParent():addElement(list.sweep)
            end
            list.sweep:__away(jammed or not (at and x and y))
            if at and x and y then
                local margin = box * (thick + math.sqrt(2)) / 2
                local line = at * (wide + 2 * margin) - margin - x * wide
                list.sweep:setShaderVector(0, 0.5127 - line / (box * thick), 0.5, 1 / (box * thick), 0) list.sweep:setShaderVector(1, c, s, box, kRadius)
            end
        end
    end
    function __map(m)
        local function on(model, ...) for _, field in ipairs({ ... }) do m:subscribeToModel(E.CreateModel(model, field), draw, false) end end
        on(map, "picture", "width", "x", "y", "sweep", "jammed") on(E.GetModelForController(0).hudItems, "yaw")
        for n = 0, 15 do on(spots[n], "x", "y", "yaw", "team", "picture", "size", "alpha", "client") on(marks[n], "x", "y", "picture") end
        for n = 0, 7 do on(E.CreateModel(host, "objective" .. n), "name", "state", "progress", "friendly", "enemy", "inside", "mapX", "mapY") end
        draw()
    end
end
-- the engine's HUD has the multiplayer menu between two layers: markers and messages below, streaks and scoreboard above
function __opened(m)
    local set = Engine.GetModelForController(0).hudItems
    for field, color in pairs({ colorBlindSensitiveFriendlyColor = "FriendlyBlue", colorBlindSensitiveEnemyColor = "EnemyOrange" }) do
        local c = ColorSet[color]
        if c then set:create(field):set(string.format("%d %d %d", c.r * 255 + 0.5, c.g * 255 + 0.5, c.b * 255 + 0.5)) end
    end
    m:menuOpened(0, m)
    local below = __shown.hud_mp == m and LUI.createMenu.x64_125C8C0B9B5DC1DA
    if below then
        below = below(0)
        below:addElementBefore(m)
        below:menuOpened(0, below)
    end
    __objectives(m)
    __kills(m)
    __map(m)
    local layer = __shown.hud_mp == m and CoD.Hud_NavigableMP
    if not layer then return end
    local over = layer.new(m, 0, 0.5, 0.5, -960, 960, 0.5, 0.5, -540, 540)
    over.id = "Hud_NavigableMP"
    m:addElement(over)
    over:processEvent({ name = "menu_loaded", controller = 0, menu = m })
    if over.__on_menuOpened_self then over.__on_menuOpened_self(m, 0) end
end
)LUA"
