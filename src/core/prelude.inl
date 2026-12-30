R"LUA(
local traceback, caught = debug.traceback, __caught
local function trace(m) caught(tostring(m)) return traceback(tostring(m), 2) end  __trace, __caught = trace, nil
local loaded = {}
function require(name)
    local key = string.lower(name)
    if loaded[key] ~= nil then return loaded[key] end
    loaded[key] = true
    -- the same script of another folder steps in for one that does not run
    local first
    for n = 1, 9 do
        local f, why = __load(name, n)
        if f == nil then first = first or why break end
        if f then
            local ok, r = xpcall(f, trace)
            if ok then
                if r ~= nil then loaded[key] = r end
                if first then print(name .. ": another folder's script steps in, " .. string.match(tostring(first), "[^\n]*")) end
                if key == "ui.lui.luielement" then __ready() end
                return loaded[key]
            end
            why = r
        end
        first = first or why
    end
    __error(name .. ": " .. tostring(first))
    return loaded[key]
end
local nothing = function() end
SoundSet = {}
function IsLuaCodeVersionAtLeast() return true end
local engine = { __index = function(t, k)
    __miss("Engine." .. tostring(k)); local f = nothing
    if k == "ChatClient_GetEntries" then f = function() return {} end elseif string.find(k, "^ChatClient_") then f = function() return 0 end end
    if string.find(k, "Name$") or string.find(k, "String$") or string.find(k, "Text$") or string.find(k, "[Tt]ag") or string.find(k, "Date") then f = function() return "" end end
    if string.find(k, "^Is") or string.find(k, "^Has") or string.find(k, "^Can") then f = function() return false end
    elseif string.find(k, "Count$") or string.find(k, "Index$") or string.find(k, "Time$") or string.find(k, "Mode$") or string.find(k, "Version$") or string.find(k, "Screen$") or string.find(k, "State$") then f = function() return 0 end end
    rawset(t, k, f); return f
end }
setmetatable(Engine, engine)
-- CoDBase gives Engine a table of its own, ours stays
local set = setmetatable
function setmetatable(t, m) if t == Engine then return t end return set(t, m) end
Dvar = setmetatable({}, { __index = function(t, k)
    local d = { get = function() return __dvar(k) end, set = function(_, v) __dvar(k, v) end, exists = function() return __dvar(k) ~= nil end }
    rawset(t, k, d); return d
end })
Engine.DvarBool = function(_, k) local v = __dvar(k); return v ~= nil and v ~= false and v ~= 0 and v ~= "0" and v ~= "" end
Engine.DvarInt = function(_, k) return tonumber((__dvar(k))) or 0 end
Engine.DvarFloat = Engine.DvarInt
Engine.DvarString = function(_, k) local v = __dvar(k); return v == nil and "" or tostring(v) end
Engine.SetDvar = function(k, v) __dvar(k, v) end
)LUA"
