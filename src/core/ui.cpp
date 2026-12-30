// Facts: docs/runtime.md, docs/t7.md.
// MAP: models (Model, SetModel, Notify) | elements (Begin, Finish, Remove) | Natives (what LUI expects of the engine) |
//      Libraries (tables, prelude) | Open, Show, Move, Tick | drawing (Size, DrawElement)
#include "ui.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

extern "C"
{
#include "../../third_party/lua/lua.h"
#include "../../third_party/lua/lauxlib.h"
#include "../../third_party/lua/lualib.h"
}

namespace codlui
{
    namespace
    {
        constexpr float kPi = 3.14159265f, kCamera = 1353.27f / 720;   // from the screen to the eye in screen heights, 1 / (2 tan)
        constexpr float kZoom = 1.0f / 1080;                // zoom counts pixels, a screen of 1080 lines is meant
        constexpr float kSeen = 0.0001f;                    // less alpha is not there
        constexpr int kMaxErrors = 200;
        // alignment beyond left 1, center 2, right 4, top 8, middle 16, bottom 32. Games give these numbers in their prelude
        constexpr int kShrink = 64, kNoWrap = 128, kShrinkWrap = 256, kWrap = 512, kAcross = kShrink | kNoWrap | kShrinkWrap | kWrap, kExtend = 1024, kDownShrink = 2048, kDown = kExtend | kDownShrink;
        const char kSelf = 0;                               // registry key of the Ui
        const char kLive = 0;                               // registry key of the table id -> element

        std::string Fold(std::string s) { for (char& c : s) c = char(tolower((unsigned char)c)); return s; }
        bool ReadFile(const std::string& path, std::string& out) { std::ifstream f(path, std::ios::binary); if (!f) return false; std::stringstream s; s << f.rdbuf(); out = s.str(); if (out.compare(0, 3, "\xEF\xBB\xBF") == 0) out.erase(0, 3); return true; }

        template <class T> float Eased(const T& e, float t)
        {
            if ((e.easeIn && t < 0.5f) || (e.easeOut && t > 0.5f)) t = (std::sin(kPi * (t - 0.5f)) + 1) / 2;
            if (e.tween == 4) return 0;    // waits, then jumps
            if (e.tween == 1) return std::sin(-6.5f * kPi * (t + 1)) * std::pow(2.0f, -10 * t) + 1;
            if (e.tween == 2) { const float f = 1 - t; return 1 - (f * f * f - f * std::sin(f * kPi)); }
            if (e.tween == 3)
            {
                if (t < 4 / 11.0f) return 121 * t * t / 16;
                if (t < 8 / 11.0f) return 363 / 40.0f * t * t - 99 / 10.0f * t + 17 / 5.0f;
                if (t < 9 / 10.0f) return 4356 / 361.0f * t * t - 35442 / 1805.0f * t + 16061 / 1805.0f;
                return 54 / 5.0f * t * t - 513 / 25.0f * t + 268 / 25.0f;
            }
            return t;
        }

        // Numbers of `b` whose bit is set, on the way from `a`
        void Mix(Look& o, const Look& a, const Look& b, uint64_t set, float t)
        {
            const float* x = reinterpret_cast<const float*>(&a); const float* y = reinterpret_cast<const float*>(&b); float* z = reinterpret_cast<float*>(&o);
            for (size_t i = 0; i < kLooks; ++i) if (set >> i & 1) z[i] = x[i] + (y[i] - x[i]) * t;
            if (set >> (&o.fontHeight - z) & 1) o.fontHeight = std::trunc(o.fontHeight);
            for (float* c : { &o.rgb[0], &o.rgb[1], &o.rgb[2], &o.alpha }) if (set >> (c - z) & 1) *c = (std::min)((std::max)(*c, 0.0f), 1.0f);
        }
        void Copy(Look& o, const Look& b, uint64_t set) { const float* y = reinterpret_cast<const float*>(&b); float* z = reinterpret_cast<float*>(&o); for (size_t i = 0; i < kLooks; ++i) if (set >> i & 1) z[i] = y[i]; }
    }

    // ---- Models ----

    std::string Ui::Filled(const std::string& text) const
    {
        std::string out; size_t from = 0;
        for (size_t at; (at = text.find("$(", from)) != std::string::npos;)
        {
            const size_t end = text.find(')', at); if (end == std::string::npos) break;
            out += text.substr(from, at - from); from = end + 1; std::stringstream path(text.substr(at + 2, end - at - 2)); std::string name; uint32_t m = 2;
            while (m && std::getline(path, name, '.')) { uint32_t next = 0; for (const uint32_t c : m_models[m].children) if (_stricmp(m_models[c].name.c_str(), name.c_str()) == 0) { next = c; break; } m = next; }
            if (!m) continue;
            const Value& v = m_models[m].value; if (v.type == Value::String) out += v.text; else if (v.type == Value::Number) { char n[32]; snprintf(n, sizeof n, "%g", v.number); out += n; }
        }
        return out + text.substr(from);
    }
    uint32_t Ui::Model(uint32_t parent, const std::string& path, bool create)
    {
        uint32_t at = parent; if (!at || at >= m_models.size() || !m_models[at].used) return 0;
        for (size_t i = 0; i <= path.size();)
        {
            size_t dot = path.find('.', i); if (dot == std::string::npos) dot = path.size();
            const std::string name = path.substr(i, dot - i); i = dot + 1; if (name.empty()) continue;
            uint32_t next = 0; for (uint32_t c : m_models[at].children) if (_stricmp(m_models[c].name.c_str(), name.c_str()) == 0) { next = c; break; }
            if (!next)
            {
                bool own = create; const auto listed = [&](uint32_t root, const std::string& top) { for (const char* const* n = root == 2 ? m_game.models : root == 1 ? m_game.globals : nullptr; n && *n; ++n) own = own || _stricmp(top.c_str(), *n) == 0; };
                if (!own) listed(at, name);
                for (uint32_t up = at; !own && up; up = m_models[up].parent) listed(m_models[up].parent, m_models[up].name);
                if (!own) return 0;
                if (m_freeModels.empty()) { next = uint32_t(m_models.size()); m_models.emplace_back(); } else { next = m_freeModels.back(); m_freeModels.pop_back(); }
                m_models[next] = Node(); m_models[next].name = name; m_models[next].parent = at; m_models[next].used = true; m_models[at].children.push_back(next);
                for (uint32_t up = at; up; up = m_models[up].parent) for (const char* const* n = m_game.zeroUnder; n && *n; ++n) if (_stricmp(m_models[up].name.c_str(), *n) == 0) { m_models[next].value.type = Value::Number; m_models[next].value.number = 0; }   // a clientfield begins at 0
            }
            at = next;
        }
        return at;
    }

    void Ui::Notify(uint32_t model)
    {
        const std::vector<uint32_t> subs = m_models[model].subs;
        for (uint32_t s : subs)
        {
            const auto it = m_subs.find(s); if (it == m_subs.end()) continue;
            lua_rawgeti(L, LUA_REGISTRYINDEX, it->second.fn); lua_pushlightuserdata(L, reinterpret_cast<void*>(size_t(model))); Call(1, 0, "a model's callback");
        }
    }

    // [{+smoke}] is the key of a command, the ones the game starts with
    void Keys(std::string& t, const Game& game)
    {
        static const std::map<std::string, std::string> kKeys = { { "activate", "F" }, { "usereload", "F" }, { "reload", "R" }, { "attack", "MOUSE1" }, { "speed_throw", "MOUSE2" }, { "melee", "V" }, { "melee_zoom", "V" }, { "smoke", "Q" }, { "frag", "G" },
            { "gostand", "SPACE" }, { "breath_sprint", "SHIFT" }, { "stance", "C" }, { "weapnext_inventory", "1" }, { "actionslot 1", "3" }, { "actionslot 2", "4" }, { "actionslot 3", "5" }, { "actionslot 4", "6" } };
        for (size_t at; (at = t.find("[{")) != std::string::npos;)
        {
            const size_t end = t.find("}]", at); if (end == std::string::npos) break;
            std::string k = t.substr(at + 2, end - at - 2); if (!k.empty() && k[0] == '+') k.erase(0, 1);
            for (const char* const* own = game.keys; own && *own; own += 2) if (k == own[0]) k = own[1];
            const auto it = kKeys.find(k); if (it != kKeys.end()) k = it->second; if (game.icon && k[0] != '^') k = kKeyBegin + k + kKeyEnd; t = t.substr(0, at) + k + t.substr(end + 2);
        }
    }

    bool Ui::SetModel(uint32_t model, Value v)
    {
        if (!model || model >= m_models.size() || !m_models[model].used) return false;
        Value& old = m_models[model].value;
        if (old.type != Value::None && old.type == v.type && old.number == v.number && old.text == v.text && old.ref == v.ref) return false;
        if (old.type == Value::Ref) luaL_unref(L, LUA_REGISTRYINDEX, old.ref);
        old = std::move(v); Notify(model); return true;
    }

    void Ui::FreeModel(uint32_t model)
    {
        if (model < 3 || model >= m_models.size() || !m_models[model].used) return;
        const std::vector<uint32_t> children = m_models[model].children; for (uint32_t c : children) FreeModel(c);
        for (uint32_t s : m_models[model].subs) { const auto it = m_subs.find(s); if (it != m_subs.end()) { luaL_unref(L, LUA_REGISTRYINDEX, it->second.fn); m_subs.erase(it); } }
        std::vector<uint32_t>& up = m_models[m_models[model].parent].children; up.erase(std::remove(up.begin(), up.end(), model), up.end());
        if (m_models[model].value.type == Value::Ref) luaL_unref(L, LUA_REGISTRYINDEX, m_models[model].value.ref);
        m_models[model] = Node(); m_freeModels.push_back(model);
    }

    // ---- Calls ----

    void Ui::Error(const std::string& text) { if (m_errors.size() < size_t(kMaxErrors)) { m_errors.push_back(text); if (print) print(text); } if (debugger) debugger->Printed(text, true); }

    bool Ui::Call(int args, int results, const char* what)
    {
        const int base = lua_gettop(L) - args; lua_getfield(L, LUA_REGISTRYINDEX, "codlui.trace"); lua_insert(L, base);
        if (!m_depth++) m_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(patience);
        const int e = lua_pcall(L, args, results, base); --m_depth; lua_remove(L, base); if (debugger) debugger->Returned(L, !m_depth);
        if (e) { const char* t = lua_tostring(L, -1); Error(std::string(what) + ": " + (t ? t : "?")); lua_pop(L, 1); return false; }
        return true;
    }

    void Ui::Push(Element* e)
    {
        if (!e) { lua_pushnil(L); return; }
        lua_pushlightuserdata(L, const_cast<char*>(&kLive)); lua_rawget(L, LUA_REGISTRYINDEX); lua_rawgeti(L, -1, e->id); lua_remove(L, -2);
    }

    void Ui::PushValue(const Value& v)
    {
        switch (v.type)
        {
        case Value::Bool: lua_pushboolean(L, v.number != 0); break; case Value::Number: lua_pushnumber(L, v.number); break;
        case Value::String: lua_pushlstring(L, v.text.data(), v.text.size()); break; case Value::Ref: lua_rawgeti(L, LUA_REGISTRYINDEX, v.ref); break;
        default: lua_pushnil(L);
        }
    }

    Value Ui::ToValue(int at)
    {
        Value v;
        switch (lua_type(L, at))
        {
        case LUA_TBOOLEAN: v.type = Value::Bool; v.number = lua_toboolean(L, at); break; case LUA_TNUMBER: v.type = Value::Number; v.number = lua_tonumber(L, at); break;
        case LUA_TSTRING: v.type = Value::String; v.text = lua_tostring(L, at); break; case LUA_TNIL: case LUA_TNONE: break;
        default: lua_pushvalue(L, at); v.type = Value::Ref; v.ref = luaL_ref(L, LUA_REGISTRYINDEX);
        }
        return v;
    }

    // ---- Elements ----

    void Ui::Begin(Element* e, const std::string& name, float ms, bool in, bool out, int tween)
    {
        if (e->moving) Finish(e, true);
        e->from = e->to = e->now; e->aimed = 0; e->motion = name; e->length = e->left = ms; e->easeIn = in; e->easeOut = out; e->tween = tween; e->moving = true;
    }

    // The numbers a property has: all, left right, top bottom, color, alpha, scale, turns, zoom, shader vectors
    static uint64_t Bits(int property)
    {
        static const Look l{}; const auto bits = [](const float* at, int n) { return ((uint64_t(1) << n) - 1) << (at - reinterpret_cast<const float*>(&l)); };
        switch (property)
        {
        case 0: return ~uint64_t(0); case 1: return bits(l.at[0], 2) | bits(l.px[0], 2); case 2: return bits(l.at[1], 2) | bits(l.px[1], 2); case 3: return bits(l.rgb, 3); case 4: return bits(&l.alpha, 1); case 5: return bits(&l.scale, 2);
        case 6: case 7: case 8: return bits(&l.rot[property - 6], 1); case 9: return bits(&l.zoom, 1);
        case 21: return bits(&l.fontHeight, 1); default: return property >= 10 && property < 16 ? bits(l.shader[property - 10], 4) : 0;
        }
    }

    void Ui::BeginOne(Element* e, int property, const std::string& name, float ms, bool in, bool out, int tween)
    {
        for (size_t i = 0; i < e->tracks.size(); ++i) if (e->tracks[i].property == property) { End(e, i, true); break; }
        if (!e->moving) { e->to = e->now; e->aimed = 0; e->moving = true; }
        Track t; t.mask = Bits(property); t.from = e->now; t.easeIn = in; t.easeOut = out; t.property = property; t.tween = tween; t.left = t.length = ms; t.motion = name; e->tracks.push_back(std::move(t));
    }

    void Ui::End(Element* e, size_t track, bool interrupted)
    {
        const Track t = std::move(e->tracks[track]); e->tracks.erase(e->tracks.begin() + track);
        Copy(e->now, e->to, e->aimed & t.mask); e->aimed &= ~t.mask; if (e->tracks.empty()) e->moving = false; ++m_changes;
        Tell(e, interrupted ? std::string(m_game.cut) + "keyframe" : "transition_complete_" + t.motion, t.left, interrupted);
    }

    void Ui::Settle(Element* e) { Copy(e->now, e->to, e->aimed); e->moving = false; }

    void Ui::Finish(Element* e, bool interrupted)
    {
        if (!e->moving) return;
        if (!e->tracks.empty()) { Copy(e->now, e->to, e->aimed); e->aimed = 0; e->tracks.clear(); e->moving = false; ++m_changes; Tell(e, std::string(m_game.cut) + "keyframe", 0, true); return; }
        Settle(e); ++m_changes; const std::string event = (interrupted ? m_game.cut : "transition_complete_") + e->motion; const float left = e->left; e->left = e->length = 0;
        Tell(e, event, left, interrupted);
    }

    void Ui::Tell(Element* e, const std::string& event, float left, bool interrupted)
    {
        const int top = lua_gettop(L); Push(e); if (!lua_isuserdata(L, -1)) { lua_settop(L, top); return; }
        lua_getfield(L, -1, "m_eventHandlers"); lua_getfield(L, -1, event.c_str());
        if (lua_isfunction(L, -1))
        {
            lua_pushvalue(L, -3); lua_createtable(L, 0, 3); lua_pushstring(L, event.c_str()); lua_setfield(L, -2, "name"); lua_pushnumber(L, -left); lua_setfield(L, -2, "lateness");
            if (interrupted) { lua_pushboolean(L, 1); lua_setfield(L, -2, "interrupted"); }
            Call(2, 0, event.c_str());
        }
        lua_settop(L, top);
    }

    // Takes an element out for good, its Lua object goes when nothing holds it
    void Ui::Remove(Element* e)
    {
        const std::vector<Element*> children = e->children;
        for (Element* c : children)
        {
            const int id = c->id; const int top = lua_gettop(L); Push(c); lua_getfield(L, -1, "close"); lua_pushvalue(L, -2); Call(1, 0, "close"); lua_settop(L, top);
            const auto it = m_elements.find(id); if (it != m_elements.end() && it->second->parent == e) it->second->parent = nullptr;
        }
        e->children.clear(); if (e->parent) { auto& s = e->parent->children; s.erase(std::remove(s.begin(), s.end(), e), s.end()); e->parent = nullptr; }
        e->moving = false; ++m_changes; if (e == m_root) m_root = nullptr;
        lua_pushlightuserdata(L, const_cast<char*>(&kLive)); lua_rawget(L, LUA_REGISTRYINDEX); lua_pushnil(L); lua_rawseti(L, -2, e->id); lua_pop(L, 1);
    }

    // ---- What LUI expects of the engine ----

    struct Natives
    {
        static Ui& U(lua_State* L) { lua_pushlightuserdata(L, const_cast<char*>(&kSelf)); lua_rawget(L, LUA_REGISTRYINDEX); Ui* u = static_cast<Ui*>(lua_touserdata(L, -1)); lua_pop(L, 1); u->L = L; return *u; }
        static Element* E(lua_State* L, int at = 1)
        {
            void* p = lua_type(L, at) == LUA_TUSERDATA ? lua_touserdata(L, at) : nullptr; if (!p) luaL_error(L, "an element is expected, got %s", luaL_typename(L, at));
            return *static_cast<Element**>(p);
        }
        static Look& Aim(Element* e) { return e->moving ? e->to : e->now; }
        // Setters write to the running animation's end when there is one
        static void Put(Element* e, float Look::* what, float v) { Put(e, &(Aim(e).*what), &v, 1); }
        static void Put(Element* e, float* at, const float* v, int n)
        {
            Look& l = Aim(e); const uint64_t bits = ((uint64_t(1) << n) - 1) << (at - reinterpret_cast<float*>(&l));
            e->has |= bits; if (e->moving && e->tracks.empty()) e->aimed |= bits;
            else if (e->moving) { uint64_t own = 0; for (const Track& t : e->tracks) own |= t.mask; e->aimed |= bits & own; const size_t first = at - reinterpret_cast<float*>(&l); for (int i = 0; i < n; ++i) if (!(own >> (first + i) & 1)) reinterpret_cast<float*>(&e->now)[first + i] = v[i]; }
            std::copy(v, v + n, at);
        }
        static float N(lua_State* L, int at, float other = 0) { return lua_isnumber(L, at) ? float(lua_tonumber(L, at)) : lua_isboolean(L, at) ? float(lua_toboolean(L, at)) : other; }
        static std::string S(lua_State* L, int at) { return lua_isstring(L, at) ? lua_tostring(L, at) : ""; }

        static int Collect(lua_State* L)
        {
            Element* e = *static_cast<Element**>(lua_touserdata(L, 1)); Ui& u = U(L); if (u.m_closing) return 0; u.m_elements.erase(e->id); ++u.m_changes;
            for (Element* c : e->children) c->parent = nullptr;
            delete e; return 0;
        }

        static int Construct(lua_State* L)
        {
            Ui& u = U(L); Element* e = new Element; e->id = u.m_nextId++; u.m_elements[e->id] = e;
            *static_cast<Element**>(lua_newuserdata(L, sizeof(Element*))) = e;
            lua_createtable(L, 0, 3); lua_newtable(L); lua_newtable(L); lua_setfield(L, -2, "m_eventHandlers");
            lua_pushvalue(L, -1); lua_setfield(L, -3, "__index"); lua_setfield(L, -2, "__newindex"); lua_pushcfunction(L, Collect); lua_setfield(L, -2, "__gc"); lua_setmetatable(L, -2);
            lua_pushlightuserdata(L, const_cast<char*>(&kLive)); lua_rawget(L, LUA_REGISTRYINDEX); lua_pushvalue(L, -2); lua_rawseti(L, -2, e->id); lua_pop(L, 1);
            return 1;
        }

        // ---- Tree ----
        static int Insert(lua_State* L, Element* parent, Element* child, Element* beside, int after)
        {
            if (child->parent) { auto& s = child->parent->children; s.erase(std::remove(s.begin(), s.end(), child), s.end()); }
            for (Element* up = parent; up; up = up->parent) if (up == child) return luaL_error(L, "an element cannot be its own parent");
            child->parent = parent; ++U(L).m_changes; auto at = parent->children.end();
            if (beside) { at = std::find(parent->children.begin(), parent->children.end(), beside); if (at != parent->children.end() && after) ++at; }
            else while (at != parent->children.begin() && (*(at - 1))->priority > child->priority) --at;
            parent->children.insert(at, child); return 0;
        }
        static int Add(lua_State* L) { return Insert(L, E(L), E(L, 2), nullptr, 0); }
        static int AddBefore(lua_State* L) { Element* o = E(L, 2); return o->parent ? Insert(L, o->parent, E(L), o, 0) : 0; }
        static int AddAfter(lua_State* L) { Element* o = E(L, 2); return o->parent ? Insert(L, o->parent, E(L), o, 1) : 0; }
        static int RemoveChild(lua_State* L) { Element* e = E(L); Element* c = E(L, 2); if (c->parent == e) { e->children.erase(std::remove(e->children.begin(), e->children.end(), c), e->children.end()); c->parent = nullptr; ++U(L).m_changes; } return 0; }
        static int RemoveAll(lua_State* L) { Element* e = E(L); for (Element* c : e->children) c->parent = nullptr; e->children.clear(); ++U(L).m_changes; return 0; }
        static int Close(lua_State* L) { U(L).Remove(E(L)); return 0; }
        static int Parent(lua_State* L) { U(L).Push(E(L)->parent); return 1; }
        static int FirstChild(lua_State* L) { Element* e = E(L); U(L).Push(e->children.empty() ? nullptr : e->children[0]); return 1; }
        static int LastChild(lua_State* L) { Element* e = E(L); U(L).Push(e->children.empty() ? nullptr : e->children.back()); return 1; }
        static int Sibling(lua_State* L, int by)
        {
            Element* e = E(L); Element* n = nullptr;
            if (e->parent) { auto& s = e->parent->children; const auto it = std::find(s.begin(), s.end(), e); const ptrdiff_t at = it - s.begin() + by; if (at >= 0 && at < ptrdiff_t(s.size())) n = s[size_t(at)]; }
            U(L).Push(n); return 1;
        }
        static int Next(lua_State* L) { return Sibling(L, 1); }
        static int Previous(lua_State* L) { return Sibling(L, -1); }
        static int Children(lua_State* L) { lua_pushinteger(L, lua_Integer(E(L)->children.size())); return 1; }
        static int Priority(lua_State* L)
        {
            Element* e = E(L); e->priority = N(L, 2);
            if (e->parent) { auto& s = e->parent->children; std::stable_sort(s.begin(), s.end(), [](Element* a, Element* b) { return a->priority < b->priority; }); }
            return 0;
        }

        // ---- Look ----
        static int Edges(lua_State* L, int axis)
        {
            Element* e = E(L); Look& l = Aim(e); const bool low = lua_toboolean(L, 2) != 0, high = lua_toboolean(L, 3) != 0; float at[2] = { N(L, 2), N(L, 3) }; const float px[2] = { N(L, 4), N(L, 5) };
            if (!lua_isnumber(L, 2)) Anchors(low, high, at);
            Put(e, l.at[axis], at, 2); Put(e, l.px[axis], px, 2); return 0;
        }
        static void Anchors(bool low, bool high, float* at) { at[0] = low ? 0.0f : high ? 1.0f : 0.5f; at[1] = high ? 1.0f : low ? 0.0f : 0.5f; }
        static int LeftRight(lua_State* L) { return Edges(L, 0); }
        static int TopBottom(lua_State* L) { return Edges(L, 1); }
        static int GetEdges(lua_State* L, int axis) { const Look& l = Aim(E(L)); lua_pushnumber(L, l.at[axis][0]); lua_pushnumber(L, l.at[axis][1]); lua_pushnumber(L, l.px[axis][0]); lua_pushnumber(L, l.px[axis][1]); return 4; }
        static int GetLeftRight(lua_State* L) { return GetEdges(L, 0); }
        static int GetTopBottom(lua_State* L) { return GetEdges(L, 1); }
        static int LocalRect(lua_State* L) { const Look& l = Aim(E(L)); for (int side = 0; side < 2; ++side) for (int axis = 0; axis < 2; ++axis) lua_pushnumber(L, l.px[axis][side]); return 4; }
        static int SetSize(lua_State* L, int axis)
        {
            // low edge first, then the high one, else about the middle
            Element* e = E(L); Look& l = Aim(e); const float v = N(L, 2), mid = (l.px[axis][0] + l.px[axis][1]) / 2; float px[2] = { mid - v / 2, mid + v / 2 };
            if (l.at[axis][0] == 0) { px[0] = l.px[axis][0]; px[1] = px[0] + v; } else if (l.at[axis][1] == 1) { px[1] = l.px[axis][1]; px[0] = px[1] - v; }
            Put(e, l.px[axis], px, 2); return 0;
        }
        static int Width(lua_State* L) { return SetSize(L, 0); }
        static int Height(lua_State* L) { return SetSize(L, 1); }
        static int GetWidth(lua_State* L) { const Look& l = Aim(E(L)); lua_pushnumber(L, l.px[0][1] - l.px[0][0]); return 1; }
        static int GetHeight(lua_State* L) { const Look& l = Aim(E(L)); lua_pushnumber(L, l.px[1][1] - l.px[1][0]); return 1; }
        static int Rgb(lua_State* L)
        {
            // three shares, or one text of three bytes
            Element* e = E(L); float c[3] = { N(L, 2), N(L, 3), N(L, 4) }; if (lua_gettop(L) == 2 && sscanf_s(S(L, 2).c_str(), "%f %f %f", c, c + 1, c + 2) == 3) for (float& v : c) v /= 255;
            Put(e, Aim(e).rgb, c, 3); return 0;
        }
        static int Alpha(lua_State* L) { Put(E(L), &Look::alpha, N(L, 2, 1)); return 0; }
        static int GetAlpha(lua_State* L) { lua_pushnumber(L, Aim(E(L)).alpha); return 1; }
        static int Scale(lua_State* L) { Element* e = E(L); const float v[2] = { N(L, 2, 1), N(L, 3, N(L, 2, 1)) }; Put(e, &Aim(e).scale, v, 2); return 0; }
        static int GetScale(lua_State* L) { lua_pushnumber(L, Aim(E(L)).scale); lua_pushnumber(L, Aim(E(L)).tall); return 2; }
        template <int axis> static int Rot(lua_State* L) { Element* e = E(L); const float v = N(L, 2); Put(e, &Aim(e).rot[axis], &v, 1); return 0; }
        template <int axis, int side, bool share> static int Edge(lua_State* L) { Element* e = E(L); Look& l = Aim(e); const float v = N(L, 2); Put(e, &(share ? l.at : l.px)[axis][side], &v, 1); return 0; }
        static int ScreenRect(lua_State* L)
        {
            // the box on screen, turns and scales left out
            Element* e = E(L); std::vector<Element*> up; for (Element* p = e; p; p = p->parent) up.push_back(p);
            float x = 0, y = 0, w = U(L).m_width, h = U(L).m_game.height; for (size_t i = up.size(); i-- > 0;) { const Look& l = up[i]->now; float nw, nh; U(L).Size(up[i], nw, nh, w, h); x += l.at[0][0] * w + l.px[0][0]; y += l.at[1][0] * h + l.px[1][0]; w = nw; h = nh; }
            lua_pushnumber(L, x); lua_pushnumber(L, y); lua_pushnumber(L, x + w); lua_pushnumber(L, y + h); return 4;
        }
        static int Visible(lua_State* L) { bool on = true; for (const Element* e = E(L); e; e = e->parent) on = on && e->now.alpha > kSeen; lua_pushboolean(L, on); return 1; }
        static int GetImage(lua_State* L) { lua_pushstring(L, E(L)->image.c_str()); return 1; }
        static int ImageSize(lua_State* L) { float w = 0, h = 0; if (!U(L).size || !U(L).size(E(L)->image, w, h)) w = h = 0; lua_pushnumber(L, w); lua_pushnumber(L, h); return 2; }
        static int GetPriority(lua_State* L) { lua_pushnumber(L, E(L)->priority); return 1; }
        static int Fraction(lua_State* L) { const Element* e = E(L); if (!e->tracks.empty()) { const Track& t = e->tracks[0]; lua_pushnumber(L, t.length > 0 ? 1 - t.left / t.length : 1); return 1; } lua_pushnumber(L, e->moving && e->length > 0 ? 1 - e->left / e->length : 1); return 1; }
        static int Zoom(lua_State* L) { Put(E(L), &Look::zoom, N(L, 2)); return 0; }
        static int Shader(lua_State* L) { Element* e = E(L); const int n = int(N(L, 2)); const float v[4] = { N(L, 3), N(L, 4), N(L, 5), N(L, 6) }; if (n >= 0 && n < 6) Put(e, Aim(e).shader[n], v, 4); return 0; }
        static int Letters(lua_State* L) { Put(E(L), &Look::letters, N(L, 2)); return 0; }
        static int Focus(lua_State* L) { E(L)->focus = lua_isnone(L, 2) || lua_toboolean(L, 2) != 0; return 0; }
        static int InFocus(lua_State* L) { lua_pushboolean(L, E(L)->focus); return 1; }
        static int NineSlice(lua_State* L) { Element* e = E(L); e->nine[0] = float(int(N(L, 2))); e->nine[1] = float(int(N(L, 3))); return 0; }
        static int Lines(lua_State* L) { Put(E(L), &Look::lines, N(L, 2)); return 0; }
        static int Stencil(lua_State* L) { E(L)->stencil = lua_toboolean(L, 2) != 0; return 0; }
        static int Kind(lua_State* L, Element::Kind k) { E(L)->kind = k; return 0; }
        static int AsImage(lua_State* L) { return Kind(L, Element::Image); }
        static int AsStreamed(lua_State* L) { E(L)->stream = Element::Loads; return AsImage(L); }
        static int Counts(lua_State* L, Element::Clock clock, double time) { Element* e = E(L); e->clock = clock; e->time = time; e->over = false; return 0; }
        static int AsGameTimer(lua_State* L) { return Counts(L, Element::Game, 0); }
        static int AsGameMinutes(lua_State* L) { return Counts(L, Element::GameMinutes, 0); }
        static int AsGameSeconds(lua_State* L) { return Counts(L, Element::GameSeconds, 0); }
        static int AsEndTimer(lua_State* L) { Kind(L, Element::Text); return Counts(L, Element::End, lua_tonumber(L, 2)); }
        static int AsServerTime(lua_State* L) { return Counts(L, Element::Server, lua_tonumber(L, 2)); }
        static int AsPrematchTimer(lua_State* L) { E(L)->sweeps = lua_toboolean(L, 3) != 0; return Counts(L, Element::Prematch, lua_tonumber(L, 2)); }
        static int AsBombTimer(lua_State* L) { return Counts(L, lua_toboolean(L, 3) ? Element::BombMinutes : Element::Bomb, lua_tonumber(L, 2)); }
        static int AsText(lua_State* L) { return Kind(L, Element::Text); }
        static int AsTight(lua_State* L) { E(L)->tight = true; return Kind(L, Element::Text); }
        static int AsColumn(lua_State* L) { return Kind(L, Element::Column); }
        static int AsRow(lua_State* L) { return Kind(L, Element::Row); }
        static int AsTidyColumn(lua_State* L) { E(L)->tidy = true; E(L)->backed = lua_toboolean(L, 2) != 0; return AsColumn(L); }
        static int AsTidyRow(lua_State* L) { E(L)->tidy = true; E(L)->backed = lua_toboolean(L, 2) != 0; return AsRow(L); }
        static int AsRoot(lua_State* L) { Element* e = E(L); e->root = true; U(L).m_root = e; return 0; }
        static int Spacing(lua_State* L) { Put(E(L), &Look::spacing, N(L, 2)); return 0; }
        static int SetImage(lua_State* L) { Element* e = E(L); e->image = S(L, 2); if (e->stream) e->stream = Element::Loads; return 0; }
        static int SetMaterial(lua_State* L) { E(L)->material = S(L, 2); return 0; }
        static int SetTarget(lua_State* L) { E(L)->target = S(L, 2); return 0; }
        static int SetText(lua_State* L) { E(L)->text = S(L, 2); return 0; }
        static int GetText(lua_State* L) { lua_pushstring(L, E(L)->text.c_str()); return 1; }
        static int Font(lua_State* L) { E(L)->font = S(L, 2); return 0; }
        static int Align(lua_State* L) { int& a = E(L)->align; const int n = int(N(L, 2)); if (n & 7 || lua_isnil(L, 2)) a &= ~7; if (n & 56) a &= ~56; if (n & kAcross) a &= ~kAcross; if (n & kDown) a &= ~kDown; a |= n; return 0; }
        static int FontHeight(lua_State* L) { Put(E(L), &Look::fontHeight, N(L, 2)); return 0; }
        static int Away(lua_State* L) { E(L)->visible = lua_isboolean(L, 2) && !lua_toboolean(L, 2); return 0; }   // the engine shows it in the world, and nothing is there. False brings it back
        static int Own(lua_State* L) { E(L)->own = true; return 0; }
        static int GetAlign(lua_State* L) { lua_pushinteger(L, E(L)->align); return 1; }
        static float TextWide(const Ui& u, const Element* e, std::string t, float h) { Keys(t, u.m_game); return u.measure ? u.measure(e->font, t, h, e->now.letters) : float(t.size()) * h * 0.5f; }
        static float High(Element* e) { const Look& l = Aim(e); if (l.fontHeight > 0) return l.fontHeight; return l.px[1][1] - l.px[1][0]; }
        static int TextWidth(lua_State* L) { Element* e = E(L); lua_pushnumber(L, TextWide(U(L), e, lua_isstring(L, 2) ? S(L, 2) : e->text, High(e))); return 1; }
        static int TextSize(lua_State* L) { Element* e = E(L); lua_pushnumber(L, TextWide(U(L), e, e->text, High(e))); lua_pushnumber(L, High(e)); return 2; }

        // ---- Animation ----
        static int BeginAnimation(lua_State* L) { Element* e = E(L); if (lua_isnumber(L, 7)) U(L).BeginOne(e, int(N(L, 7)), S(L, 2), N(L, 3), lua_toboolean(L, 4) != 0, lua_toboolean(L, 5) != 0, int(N(L, 6))); else U(L).Begin(e, S(L, 2), N(L, 3), lua_toboolean(L, 4) != 0, lua_toboolean(L, 5) != 0, int(N(L, 6))); return 0; }
        static int CompleteAnimation(lua_State* L) { U(L).Finish(E(L), true); return 0; }
        static int RegisterState(lua_State* L)
        {
            Element* e = E(L); if (!lua_istable(L, 3)) return 0; State s; Look& l = s.look; const auto mark = [&](const float* at, int n) { s.set |= ((uint64_t(1) << n) - 1) << (at - reinterpret_cast<const float*>(&l)); };
            const auto field = [&](const char* k, float& v) { lua_getfield(L, 3, k); const bool there = !lua_isnil(L, -1); if (there) { v = N(L, -1); mark(&v, 1); } lua_pop(L, 1); return there; };
            const auto on = [&](const char* k) { lua_getfield(L, 3, k); const bool v = lua_toboolean(L, -1) != 0; lua_pop(L, 1); return v; };
            const auto text = [&](const char* k, std::string& v) { lua_getfield(L, 3, k); if (lua_isstring(L, -1)) v = lua_tostring(L, -1); lua_pop(L, 1); };
            const char* const names[2][4] = { { "leftAnchor", "rightAnchor", "left", "right" }, { "topAnchor", "bottomAnchor", "top", "bottom" } };
            // the low edge brings the other three
            for (int i = 0; i < 2; ++i) if (field(names[i][2], l.px[i][0])) { field(names[i][3], l.px[i][1]); Anchors(on(names[i][0]), on(names[i][1]), l.at[i]); mark(l.at[i], 2); mark(l.px[i], 2); }
            field("red", l.rgb[0]); field("green", l.rgb[1]); field("blue", l.rgb[2]); field("alpha", l.alpha); field("scale", l.scale); field("zoom", l.zoom); field("xRot", l.rot[0]); field("yRot", l.rot[1]); field("zRot", l.rot[2]); field("spacing", l.spacing);
            float align = -1; lua_getfield(L, 3, "alignment"); if (lua_isnumber(L, -1)) align = N(L, -1); lua_pop(L, 1); s.align = int(align); text("material", s.image); text("font", s.font);
            e->states[S(L, 2)] = s; return 0;
        }
        static int AnimateToState(lua_State* L)
        {
            Element* e = E(L); const std::string name = S(L, 2); const auto it = e->states.find(name); if (it == e->states.end()) return 0;
            const State s = it->second; const float ms = N(L, 3); Ui& u = U(L); u.Begin(e, name, ms, lua_toboolean(L, 4) != 0, lua_toboolean(L, 5) != 0, int(N(L, 6)));
            Copy(e->to, s.look, s.set); e->aimed = s.set; e->has |= s.set; if (s.align >= 0) e->align = s.align; if (!s.image.empty()) e->image = s.image; if (!s.font.empty()) e->font = s.font;
            if (ms <= 0 && !e->laid) u.Finish(e, false); return 0;   // one that was on screen waits for the next layout
        }

        // ---- Models ----
        static uint32_t M(lua_State* L, int at) { return lua_islightuserdata(L, at) ? uint32_t(size_t(lua_touserdata(L, at))) : 0; }
        static int PushModel(lua_State* L, uint32_t m) { if (m) lua_pushlightuserdata(L, reinterpret_cast<void*>(size_t(m))); else lua_pushnil(L); return 1; }
        static int GetModel(lua_State* L) { return PushModel(L, U(L).Model(M(L, 1), S(L, 2), false)); }
        static int CreateModel(lua_State* L) { return PushModel(L, U(L).Model(M(L, 1), S(L, 2), true)); }
        static int GlobalModel(lua_State* L) { return PushModel(L, 1); }
        static int ControllerModel(lua_State* L) { return PushModel(L, 2); }
        static int SetModelValue(lua_State* L) { Ui& u = U(L); lua_pushboolean(L, u.SetModel(M(L, 1), u.ToValue(2))); return 1; }   // whether the value changed
        static int GetModelValue(lua_State* L) { Ui& u = U(L); const uint32_t m = M(L, 1); if (!m || m >= u.m_models.size()) return 0; u.PushValue(u.m_models[m].value); return 1; }
        static int ForceNotify(lua_State* L) { Ui& u = U(L); const uint32_t m = M(L, 1); if (m && m < u.m_models.size()) u.Notify(m); return 0; }
        static int FreeModel(lua_State* L) { U(L).FreeModel(M(L, 1)); return 0; }
        static int Subscribe(lua_State* L)
        {
            Ui& u = U(L); E(L); const uint32_t m = M(L, 2); if (!m || m >= u.m_models.size() || !lua_isfunction(L, 3)) return 0;
            lua_pushvalue(L, 3); const uint32_t id = u.m_nextSub++; u.m_subs[id] = { m, luaL_ref(L, LUA_REGISTRYINDEX) }; u.m_models[m].subs.push_back(id);
            lua_getfield(L, 1, "subscriptions"); if (lua_isnil(L, -1)) { lua_pop(L, 1); lua_newtable(L); lua_pushvalue(L, -1); lua_setfield(L, 1, "subscriptions"); }
            lua_pushinteger(L, lua_Integer(id)); lua_rawseti(L, -2, int(lua_objlen(L, -2)) + 1); lua_pop(L, 1);
            if (lua_gettop(L) < 4 || lua_toboolean(L, 4)) { lua_pushvalue(L, 3); PushModel(L, m); u.Call(1, 0, "a new subscription"); }
            lua_pushinteger(L, lua_Integer(id)); return 1;
        }
        static void Drop(Ui& u, uint32_t id)
        {
            const auto it = u.m_subs.find(id); if (it == u.m_subs.end()) return;
            auto& s = u.m_models[it->second.model].subs; s.erase(std::remove(s.begin(), s.end(), id), s.end()); luaL_unref(u.L, LUA_REGISTRYINDEX, it->second.fn); u.m_subs.erase(it);
        }
        static int Unsubscribe(lua_State* L) { Drop(U(L), uint32_t(N(L, 2))); return 0; }
        static int UnsubscribeAll(lua_State* L)
        {
            Ui& u = U(L); lua_getfield(L, 1, "subscriptions"); if (!lua_istable(L, -1)) return 0;
            for (int i = 1, n = int(lua_objlen(L, -1)); i <= n; ++i) { lua_rawgeti(L, -1, i); Drop(u, uint32_t(lua_tonumber(L, -1))); lua_pop(L, 1); }
            lua_pushnil(L); lua_setfield(L, 1, "subscriptions"); return 0;
        }
        static int SetElementModel(lua_State* L) { E(L)->model = M(L, 2); return 0; }
        static int GetElementModel(lua_State* L)
        {
            Element* e = E(L); if (!e->model) return 0; Ui& u = U(L); if (e->model >= u.m_models.size() || !u.m_models[e->model].used) return 0;
            if (lua_isstring(L, 3)) return PushModel(L, u.Model(e->model, S(L, 3), false));
            return PushModel(L, e->model);
        }

        // ---- Engine ----
        static int Localize(lua_State* L)
        {
            Ui& u = U(L); const std::string name = S(L, 1); std::string t = u.localize ? u.localize(name) : name;
            if (t == name && u.localize && u.m_game.hashed && !name.empty()) { const std::string hash = u.m_game.hashed(name); t = u.localize(hash); if (t == hash) t = name; }
            for (int i = 2; i <= lua_gettop(L); ++i) { const std::string mark = "&&" + std::to_string(i - 1); for (size_t at; (at = t.find(mark)) != std::string::npos;) t.replace(at, mark.size(), S(L, i)); }
            lua_pushlstring(L, t.data(), t.size()); return 1;
        }
        // The key of a text, not its translation: scripts compare it. Hashed where the game hashes its keys
        static int Key(lua_State* L)
        {
            Ui& u = U(L); std::string name = S(L, 1);
            if (u.localize && u.m_game.hashed && !name.empty()) { const std::string hash = u.m_game.hashed(name); if (u.localize(hash) != hash) name = hash; }
            lua_pushlstring(L, name.data(), name.size()); return 1;
        }
        static int Upper(lua_State* L) { std::string t = S(L, 1); for (char& c : t) c = char(toupper((unsigned char)c)); lua_pushstring(L, t.c_str()); return 1; }
        static int Map(lua_State* L) { lua_pushstring(L, U(L).map.c_str()); return 1; }
        static int Mode(lua_State* L) { lua_pushstring(L, U(L).mode.c_str()); return 1; }
        static int Time(lua_State* L) { lua_pushnumber(L, std::floor(U(L).now)); return 1; }
        static int Setting(lua_State* L) { std::string key = luaL_optstring(L, 1, ""); for (char& c : key) c = char(tolower((unsigned char)c)); const auto& s = U(L).settings; const auto it = s.find(key); lua_pushnumber(L, it == s.end() ? 0 : it->second); return 1; }
        static int Zero(lua_State* L) { lua_pushnumber(L, 0); return 1; }
        static int One(lua_State* L) { lua_pushnumber(L, 1); return 1; }
        static int Yes(lua_State* L) { lua_pushboolean(L, 1); return 1; }
        // A string table of the map or the tools, nullptr when there is none
        static const std::vector<std::vector<std::string>>* Rows(lua_State* L, int at)
        {
            Ui& u = U(L); std::string name = Fold(S(L, at)); std::replace(name.begin(), name.end(), '/', '\\'); if (name.empty() || name[0] == '\\' || name.find("..") != std::string::npos || name.find(':') != std::string::npos) return nullptr;
            const auto it = u.m_tables.find(name); if (it != u.m_tables.end()) return it->second.empty() ? nullptr : &it->second;
            auto& rows = u.m_tables[name]; std::string text; for (const std::string& r : u.roots) if (ReadFile(r + "\\" + name, text)) break;
            std::vector<std::string> row; std::string cell; bool quoted = false; const auto end = [&] { row.push_back(cell); cell.clear(); };
            for (size_t i = 0; i < text.size(); ++i)
            {
                const char c = text[i];
                if (quoted) { if (c != '"') cell += c; else if (i + 1 < text.size() && text[i + 1] == '"') cell += text[++i]; else quoted = false; }
                else if (c == '"') quoted = true; else if (c == ',') end(); else if (c == '\n') { end(); rows.push_back(std::move(row)); row.clear(); } else if (c != '\r') cell += c;
            }
            if (!row.empty() || !cell.empty()) { end(); rows.push_back(std::move(row)); }
            return rows.empty() ? nullptr : &rows;
        }
        static std::string Cell(const std::vector<std::vector<std::string>>& t, double row, double column) { return row >= 0 && row < double(t.size()) && column >= 0 && column < double(t[size_t(row)].size()) ? t[size_t(row)][size_t(column)] : ""; }
        static int RowCount(lua_State* L) { const auto* t = Rows(L, 1); lua_pushnumber(L, t ? double(t->size()) : 0); return 1; }
        static int RowCell(lua_State* L) { const auto* t = Rows(L, 1); lua_pushstring(L, t ? Cell(*t, N(L, 2, -1), N(L, 3, -1)).c_str() : ""); return 1; }
        static int FindRows(lua_State* L)
        {
            const auto* t = Rows(L, 1); const std::string want = S(L, 3); int n = 0; lua_newtable(L);
            if (t) for (size_t i = 0; i < t->size(); ++i) if (_stricmp(Cell(*t, double(i), N(L, 2, -1)).c_str(), want.c_str()) == 0) { lua_pushnumber(L, double(i)); lua_rawseti(L, -2, ++n); }
            if (!n) lua_pushnil(L); return 1;
        }
        static int Lookup(lua_State* L)
        {
            const auto* t = Rows(L, 2); const std::string want = S(L, 4);
            if (!t) if (const char* v = U(L).m_game.cell(U(L).map, want)) { lua_pushstring(L, v); return 1; }
            if (t) for (size_t i = 0; i < t->size(); ++i) if (_stricmp(Cell(*t, double(i), N(L, 3, -1)).c_str(), want.c_str()) == 0) { lua_pushstring(L, Cell(*t, double(i), N(L, 5, -1)).c_str()); return 1; }
            lua_pushstring(L, ""); return 1;
        }
        static int No(lua_State* L) { lua_pushboolean(L, 0); return 1; }
        static int Empty(lua_State* L) { lua_pushstring(L, ""); return 1; }
        static int Nothing(lua_State*) { return 0; }
        static int VisibleBit(lua_State* L)
        {
            Ui& u = U(L); const uint32_t m = u.Model(2, "UIVisibilityBit." + S(L, 2), true); const Value& v = u.m_models[m].value; lua_pushboolean(L, v.type != Value::None && v.number != 0); return 1;
        }
        static int SafeArea(lua_State* L) { const float w = U(L).m_width; lua_pushnumber(L, -w / 2); lua_pushnumber(L, -U(L).m_game.height / 2); lua_pushnumber(L, w / 2); lua_pushnumber(L, U(L).m_game.height / 2); return 4; }
        static int Same(lua_State* L) { lua_settop(L, 1); if (!lua_isstring(L, 1)) lua_pushstring(L, ""); return 1; }
        static int Print(lua_State* L) { Ui& u = U(L); if (u.print) u.print(S(L, 1)); if (u.debugger) u.debugger->Printed(S(L, 1), false); return 0; }
        static int Caught(lua_State* L) { Ui& u = U(L); if (u.debugger) u.debugger->Caught(L, S(L, 1)); return 0; }
        static int Miss(lua_State* L) { ++U(L).m_missing[S(L, 1)]; return 0; }
        static int Load(lua_State* L)
        {
            Ui& u = U(L); std::string path = S(L, 1), text; if (u.m_game.file) path = u.m_game.file(path); else std::replace(path.begin(), path.end(), '.', '\\'); path += ".lua";
            int nth = int(N(L, 2, 1)); std::string why = nth > 1 ? "" : "no file";
            // a slow disk is not the script's fault
            struct Pause { Ui& u; std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now(); ~Pause() { u.m_until += std::chrono::steady_clock::now() - from; } } pause{ u };
            for (size_t i = 0; i < (u.roots.size() + u.stock.size()) * 2; ++i)
            {
                // the source comes before the compiled script of the same folder
                const size_t r = i / 2; const std::string file = path + (i % 2 ? "c" : ""), full = (r < u.roots.size() ? u.roots[r] : u.stock[r - u.roots.size()]) + "\\" + file; if (!ReadFile(full, text) || --nth) continue;
                if (LoadScript(L, text, file, full, r >= u.roots.size())) return 1;
                why = lua_tostring(L, -1); lua_pushboolean(L, 0); lua_pushstring(L, why.c_str()); return 2;
            }
            lua_pushnil(L); lua_pushstring(L, why.c_str()); return 2;
        }
        // The script's function on the stack, or the reason why not
        static bool LoadScript(lua_State* L, std::string& text, const std::string& file, const std::string& full, bool stock)
        {
            Ui& u = U(L); const Game& game = u.m_game;
            if (!game.isCompiled(text))
            {
                const auto lines = std::count(text.begin(), text.end(), '\n'); if (stock) game.mend(text); if (luaL_loadbuffer(L, text.data(), text.size(), ("@" + file).c_str())) return false;
                if (u.debugger) u.debugger->Loaded(L, "@" + file, full, text, stock, std::count(text.begin(), text.end(), '\n') != lines, false); return true;
            }
            std::string chunk, why; if (!game.fromCompiled(text, chunk, why)) { lua_pushstring(L, why.c_str()); return false; }
            ++u.compiled; std::string* left = &chunk;
            const bool ok = !lua_loadcompiled(L, [](lua_State*, void* p, size_t* n) -> const char* { std::string*& s = *static_cast<std::string**>(p); if (!s) return nullptr; const std::string* now = s; s = nullptr; *n = now->size(); return now->data(); }, &left, ("@" + file).c_str());
            if (ok && u.debugger) u.debugger->Loaded(L, "@" + file, full, text, stock, false, true); return ok;
        }
        static void Watch(lua_State* L, lua_Debug* at) { Ui& u = U(L); if (at->event == LUA_HOOKLINE) { if (u.debugger) u.debugger->Line(L, at->currentline); return; } if (u.debugger) u.debugger->Poll(); if (u.m_depth && std::chrono::steady_clock::now() > u.m_until) luaL_error(L, "stopped, it ran too long"); }
        static int Dvar(lua_State* L)
        {
            Ui& u = U(L); const std::string name = Fold(S(L, 1)); if (lua_gettop(L) > 1) { u.m_dvars[name] = u.ToValue(2); return 0; }
            const auto it = u.m_dvars.find(name); if (it == u.m_dvars.end()) return 0; u.PushValue(it->second); return 1;
        }
    };

    void Ui::Libraries()
    {
        static const luaL_Reg element[] = {
            { "addElementToC", Natives::Add }, { "addElementBeforeInC", Natives::AddBefore }, { "addElementAfterInC", Natives::AddAfter }, { "removeElement", Natives::RemoveChild },
            { "removeAllChildren", Natives::RemoveAll }, { "closeElementInC", Natives::Close }, { "getParent", Natives::Parent }, { "getFirstChild", Natives::FirstChild }, { "getLastChild", Natives::LastChild },
            { "getNextSibling", Natives::Next }, { "getPreviousSibling", Natives::Previous }, { "getNumChildren", Natives::Children }, { "setPriority", Natives::Priority },
            { "setLeftRight", Natives::LeftRight }, { "setTopBottom", Natives::TopBottom }, { "getLocalLeftRight", Natives::GetLeftRight }, { "getLocalTopBottom", Natives::GetTopBottom },
            { "getLocalRect", Natives::LocalRect }, { "setWidth", Natives::Width }, { "setHeight", Natives::Height }, { "getWidth", Natives::GetWidth }, { "getHeight", Natives::GetHeight },
            { "setRGB", Natives::Rgb }, { "setAlpha", Natives::Alpha }, { "getAlpha", Natives::GetAlpha }, { "setScale", Natives::Scale }, { "getScale", Natives::GetScale },
            { "setXRot", Natives::Rot<0> }, { "setYRot", Natives::Rot<1> }, { "setZRot", Natives::Rot<2> }, { "setZoom", Natives::Zoom }, { "setShaderVector", Natives::Shader }, { "setLetterSpacing", Natives::Letters }, { "setLineSpacing", Natives::Lines }, { "setupNineSliceShader", Natives::NineSlice },
            { "setUseStencil", Natives::Stencil }, { "setupUIImage", Natives::AsImage }, { "setupUIStreamedImage", Natives::AsStreamed }, { "setupUIText", Natives::AsText }, { "setupUITextUncached", Natives::AsText },
            { "setupGameTimer", Natives::AsGameTimer }, { "setupGameTimerMinutes", Natives::AsGameMinutes }, { "setupGameTimerSeconds", Natives::AsGameSeconds }, { "setupGameTimerZombie", Natives::AsGameTimer }, { "setupEndTimer", Natives::AsEndTimer }, { "setupServerTime", Natives::AsServerTime }, { "setupPrematchTimer", Natives::AsPrematchTimer }, { "setupBombTimer", Natives::AsBombTimer },
            { "setupUITightText", Natives::AsTight }, { "setupUIVerticalList", Natives::AsColumn }, { "setupUIHorizontalList", Natives::AsRow }, { "setupResizingUIVerticalList", Natives::AsTidyColumn }, { "setupResizingUIHorizontalList", Natives::AsTidyRow }, { "setRoot", Natives::AsRoot }, { "setSpacing", Natives::Spacing },
            { "setImage", Natives::SetImage }, { "setMaterial", Natives::SetMaterial }, { "setRFTMaterial", Natives::SetTarget }, { "setTextInC", Natives::SetText }, { "getTextFromC", Natives::GetText },
            { "setTTF", Natives::Font }, { "setFont", Natives::Font }, { "__away", Natives::Away }, { "__own", Natives::Own }, { "setAlignment", Natives::Align }, { "setFontHeight", Natives::FontHeight }, { "getAlignment", Natives::GetAlign }, { "getTextWidth", Natives::TextWidth }, { "getGlobalTextWidth", Natives::TextWidth }, { "getTextWidthAndHeight", Natives::TextSize },
            { "beginAnimation", Natives::BeginAnimation }, { "completeAnimation", Natives::CompleteAnimation }, { "registerAnimationState", Natives::RegisterState }, { "animateToState", Natives::AnimateToState },
            { "subscribeToModel", Natives::Subscribe }, { "removeSubscription", Natives::Unsubscribe }, { "unsubscribeFromAllModelsInC", Natives::UnsubscribeAll }, { "setModelInC", Natives::SetElementModel },
            { "getModel", Natives::GetElementModel }, { "setLayoutCached", Natives::Nothing }, { "getNextRect", Natives::LocalRect }, { "getRect", Natives::ScreenRect }, { "isInFocus", Natives::InFocus }, { "setFocus", Natives::Focus }, { "isVisible", Natives::Visible },
            { "getImage", Natives::GetImage }, { "getImageName", Natives::GetImage }, { "getImageDimensions", Natives::ImageSize }, { "getPriority", Natives::GetPriority }, { "getAnimationFraction", Natives::Fraction },
            { "setLeftPx", Natives::Edge<0, 0, false> }, { "setRightPx", Natives::Edge<0, 1, false> }, { "setTopPx", Natives::Edge<1, 0, false> }, { "setBottomPx", Natives::Edge<1, 1, false> },
            { "setLeftPt", Natives::Edge<0, 0, true> }, { "setRightPt", Natives::Edge<0, 1, true> }, { "setTopPt", Natives::Edge<1, 0, true> }, { "setBottomPt", Natives::Edge<1, 1, true> }, { nullptr, nullptr } };
        static const luaL_Reg engine[] = {
            { "GetModel", Natives::GetModel }, { "CreateModel", Natives::CreateModel }, { "GetGlobalModel", Natives::GlobalModel }, { "GetModelForController", Natives::ControllerModel },
            { "SetModelValue", Natives::SetModelValue }, { "GetModelValue", Natives::GetModelValue }, { "ForceNotifyModelSubscriptions", Natives::ForceNotify }, { "UnsubscribeAndFreeModel", Natives::FreeModel },
            { "Localize", Natives::Localize }, { "ToUpper", Natives::Upper }, { "GetIString", Natives::Key }, { "GetCurrentMap", Natives::Map }, { "GetCurrentMapName", Natives::Map }, { "milliseconds", Natives::Time }, { "CurrentGameTime", Natives::Time },
            { "IsVisibilityBitSet", Natives::VisibleBit }, { "GetUserSafeAreaForController", Natives::SafeArea }, { "GetPrimaryController", Natives::Zero }, { "GetMaxControllerCount", Natives::One }, { "GetUsedControllerCount", Natives::One },
            { "GetClientNum", Natives::Zero }, { "GetPredictedClientNum", Natives::Zero }, { "GetLocalClientNum", Natives::Zero }, { "IsInGame", Natives::Yes }, { "IsZombiesGame", Natives::Yes },
            { "IsMultiplayerGame", Natives::No }, { "IsCampaignGame", Natives::No }, { "IsDemoPlaying", Natives::No }, { "IsSplitscreen", Natives::No }, { "LastInput_Gamepad", Natives::No }, { "IsCampaignModeZombies", Natives::No },
            { "GetInventoryItemQuantity", Natives::Zero }, { "StringIntegerSubtraction", Natives::Zero }, { "GetTableRowCount", Natives::RowCount }, { "TableGetRowCount", Natives::RowCount }, { "TableGetColumnValueForRow", Natives::RowCell }, { "TableLookupGetColumnValueForRow", Natives::RowCell }, { "TableFindRows", Natives::FindRows }, { "GetGametypeSetting", Natives::Setting }, { "GetProfileVarInt", Natives::Zero }, { "GetTeamID", Natives::Zero }, { "GetDLCBits", Natives::Zero }, { "GetDLCBitForMapName", Natives::Zero },
            { "TableLookup", Natives::Lookup }, { "StructTableLookupString", Natives::Empty }, { "GetCurrentLanguage", Natives::Empty }, { "GetXUID", Natives::Empty }, { "GetXUID64", Natives::Empty }, { "GetClanName", Natives::Empty }, { "GetClanTagForClientNum", Natives::Empty }, { "GetHeroName", Natives::Empty }, { "GetSelfGamertag", Natives::Empty },
            { "PlaySound", Natives::Nothing }, { "StopSound", Natives::Nothing }, { "GCStop", Natives::Nothing }, { "GCRestart", Natives::Nothing }, { nullptr, nullptr } };
        lua_newtable(L); luaL_register(L, nullptr, element); lua_setglobal(L, "__element");
        lua_newtable(L); luaL_register(L, nullptr, engine); lua_setglobal(L, "Engine");
        static const luaL_Reg globals[] = { { "ConstructLUIElement", Natives::Construct }, { "RegisterImage", Natives::Same }, { "RegisterMaterial", Natives::Same }, { "RegisterFont", Natives::Same }, { "DebugPrint", Natives::Print },
            { "print", Natives::Print }, { "__miss", Natives::Miss }, { "__caught", Natives::Caught }, { "__load", Natives::Load }, { "__dvar", Natives::Dvar }, { nullptr, nullptr } };
        lua_pushvalue(L, LUA_GLOBALSINDEX); luaL_register(L, nullptr, globals); lua_pop(L, 1);

        static const char kPrelude[] =
#include "prelude.inl"
            ;
        lua_pushcfunction(L, [](lua_State* s) { Natives::U(s).Error(Natives::S(s, 1)); return 0; }); lua_setglobal(L, "__error");
        lua_pushcfunction(L, [](lua_State* s)
        {
            Ui& u = Natives::U(s); std::string text; if (!u.m_game.data || !u.m_game.data(Natives::S(s, 1), text)) return 0;
            if (!luaL_loadstring(s, text.c_str()) && !lua_pcall(s, 0, 1, 0)) return 1;
            u.Error(std::string("data: ") + Natives::S(s, -1)); return 0;
        });
        lua_setglobal(L, "__data");
        for (const char* n : { "ui_mapname", "mapname" }) { Value v; v.type = Value::String; v.text = map; m_dvars[n] = v; }
        const std::string own = m_game.prelude();
        for (const char* text : { kPrelude, own.c_str() }) if (luaL_loadstring(L, text) || lua_pcall(L, 0, 0, 0)) { Error(std::string("prelude: ") + lua_tostring(L, -1)); lua_pop(L, 1); }
        // the error handler is not for scripts
        lua_getglobal(L, "__trace"); lua_setfield(L, LUA_REGISTRYINDEX, "codlui.trace"); lua_pushnil(L); lua_setglobal(L, "__trace");
    }

    // ---- Life ----

    Ui::Ui(const Game& game) : m_game(game) { m_width = game.height * 16 / 9; m_models.resize(3); m_models[1].used = m_models[2].used = true; m_models[1].name = "global"; m_models[2].name = "controller"; }
    Ui::~Ui() { m_closing = true; if (debugger && L) debugger->Detach(); if (L) lua_close(L); for (const auto& e : m_elements) delete e.second; }

    bool Ui::Open(std::string& error)
    {
        L = luaL_newstate(); if (!L) { error = "no memory"; return false; }
        lua_sethook(L, Natives::Watch, LUA_MASKCOUNT, 100000);
        luaL_openlibs(L);
        lua_pushlightuserdata(L, const_cast<char*>(&kSelf)); lua_pushlightuserdata(L, this); lua_rawset(L, LUA_REGISTRYINDEX);
        lua_pushlightuserdata(L, const_cast<char*>(&kLive)); lua_newtable(L); lua_rawset(L, LUA_REGISTRYINDEX);
        if (debugger) debugger->Attach(*this, L);
        Libraries();
        // a map's scripts are not trusted: no files, no processes, no engine internals
        lua_getfield(L, LUA_REGISTRYINDEX, "_LOADED"); for (const char* n : { "io", "os", "package", "debug", "dofile", "loadfile" }) { lua_pushnil(L); lua_setglobal(L, n); lua_pushnil(L); lua_setfield(L, -2, n); } lua_pop(L, 1);
        lua_getglobal(L, "string"); lua_pushnil(L); lua_setfield(L, -2, "dump"); lua_pop(L, 1);
        return m_game.start(*this, error);
    }

    bool Ui::Require(const std::string& module) { if (!L) return false; lua_getglobal(L, "require"); lua_pushstring(L, module.c_str()); return Call(1, 0, module.c_str()); }

    bool Ui::Run(const std::string& code, std::string& out)
    {
        if (!L) { out = "not started"; return false; }
        if (luaL_loadbuffer(L, code.data(), code.size(), "=run")) { out = lua_tostring(L, -1); lua_pop(L, 1); return false; }
        const size_t errors = m_errors.size(); if (!Call(0, 1, "run")) { out = m_errors.size() > errors ? m_errors.back() : "failed"; return false; }
        const char* t = lua_tostring(L, -1); out = t ? t : lua_toboolean(L, -1) ? "true" : luaL_typename(L, -1); lua_pop(L, 1); return true;
    }

    bool Ui::Has(const std::string& menu) { std::string out; return Run("return LUI.createMenu['" + menu + "'] and 'yes' or 'no'", out) && out == "yes"; }

    bool Ui::Show(const std::string& menu)
    {
        std::string out;
        if (m_game.beforeShow) Run(m_game.beforeShow, out);
        return Run("local m = LUI.createMenu['" + menu + "'](0); LUI.roots.UIRoot0:addElement(m); __shown = __shown or {}; __shown['" + menu + "'] = m; m:processEvent({ name = 'menu_opened', controller = 0 }); " + m_game.afterShow + " return 'ok'", out) && out == "ok";
    }

    void Ui::Event(const std::string& name, const std::map<std::string, Value>& fields)
    {
        if (!m_root) return; const int top = lua_gettop(L); Push(m_root); lua_getfield(L, -1, "processEvent"); lua_insert(L, -2);
        lua_newtable(L); lua_pushstring(L, name.c_str()); lua_setfield(L, -2, "name"); lua_pushinteger(L, 0); lua_setfield(L, -2, "controller");
        for (const auto& f : fields) { PushValue(f.second); lua_setfield(L, -2, f.first.c_str()); }
        Call(2, 0, name.c_str()); lua_settop(L, top);
    }

    void Ui::Set(const std::string& path, double number) { Value v; v.type = Value::Number; v.number = number; SetModel(Model(2, path, true), v); }
    void Ui::Set(const std::string& path, const std::string& text) { Value v; v.type = Value::String; v.text = text; SetModel(Model(2, path, true), v); }
    void Ui::Set(const std::string& path, bool on) { Value v; v.type = Value::Bool; v.number = on; SetModel(Model(2, path, true), v); }

    // As the game lays out: the element, then its children, and what is below an invisible one stands still
    double Ui::Number(const std::string& path) { const uint32_t m = Model(2, path, false); return m ? m_models[m].value.number : 0; }

    void Ui::Fire(Element* e, const char* event, const char* key, bool on)
    {
        const int top = lua_gettop(L); Push(e); if (!lua_isuserdata(L, -1)) { lua_settop(L, top); return; }
        lua_getfield(L, -1, "m_eventHandlers"); if (lua_istable(L, -1)) lua_getfield(L, -1, event);
        if (lua_isfunction(L, -1)) { lua_pushvalue(L, -3); lua_createtable(L, 0, 2); lua_pushstring(L, event); lua_setfield(L, -2, "name"); lua_pushboolean(L, on); lua_setfield(L, -2, key); ++m_changes; Call(2, 0, event); }
        lua_settop(L, top);
    }

    // Facts: docs/t7.md "Timers"
    void Ui::Count(Element* e)
    {
        char text[32] = ""; const int id = e->id; const auto left = [&](double end) { return int(end - server); };
        switch (e->clock)
        {
        case Element::Server:
        {
            const bool zombies = m_game.isZombies(map); const int ms = zombies && e->time < 0 ? int(-e->time) : int(server - e->time), m = ms / 60000, s = ms / 1000 - m * 60;
            if (zombies) snprintf(text, sizeof text, "%d:%02d:%02d", m / 60, m % 60, s); else snprintf(text, sizeof text, "%02d:%02d", m, s); break;
        }
        case Element::Prematch:
        {
            const int ms = left(e->time); if (ms <= 0) { if (!e->over) { e->over = true; Fire(e, "prematch_timer_end", "ended", true); } return; }
            snprintf(text, sizeof text, "%d", ms / 1000 + 1); if (e->sweeps) { const float v = float(ms % 1000) / 1000; Natives::Put(e, Natives::Aim(e).shader[0], &v, 1); } break;
        }
        case Element::Bomb: case Element::BombMinutes:
        {
            const int ms = left(Number(e->time == 1 ? "host.bombB" : "host.bombA")), s = ms / 1000; if (ms <= 0) break;
            if (e->clock == Element::BombMinutes) snprintf(text, sizeof text, "%d:%02d", s / 60, s % 60); else snprintf(text, sizeof text, "%02d", s); break;
        }
        case Element::GameMinutes: case Element::GameSeconds:
        {
            const double end = Number("gameScore.gameTimeEnd"); const int s = (end < 0 ? int(-end) : left(end)) / 1000; if (s < 0 || !end) break;
            if (e->clock == Element::GameMinutes) snprintf(text, sizeof text, "%d", s / 60); else snprintf(text, sizeof text, "%02d", s % 60); break;
        }
        default:
        {
            // a negative end is a clock that stands
            const bool game = e->clock == Element::Game; const double end = game ? Number("gameScore.gameTimeEnd") : e->time; const int ms = end < 0 ? int(-end) : left(end);
            if (ms <= 0) { e->text.clear(); if (game && !e->over) { e->over = true; Fire(e, "countdown_end", "ended", true); } return; }
            const bool low = ms < 30000; const int s = ms / 1000 % 60; if (low) snprintf(text, sizeof text, "%d.%d", s, ms / 100 % 10); else snprintf(text, sizeof text, "%d:%02d", ms / 60000, s);
            if (game && low != e->low) { e->low = low; e->text = text; Fire(e, "countdown_low", "low", low); if (!m_elements.count(id)) return; }
        }
        }
        e->text = text;
    }

    void Ui::Move(Element* e, float ms)
    {
        const int id = e->id; e->laid = true;
        if (e->clock) { Count(e); if (!m_elements.count(id)) return; }
        if (!e->tracks.empty())
        {
            for (Track& t : e->tracks) { t.fresh = false; t.left -= ms; if (t.left > 0) Mix(e->now, t.from, e->to, e->aimed & t.mask, Eased(t, 1 - t.left / t.length)); }
            for (size_t i = 0; i < e->tracks.size();) if (e->tracks[i].fresh || e->tracks[i].left > 0) ++i; else { End(e, i, false); if (!m_elements.count(id)) return; i = 0; }
        }
        else if (e->moving)
        {
            const uint32_t before = m_changes; e->left -= ms;
            if (e->left <= 0) { Finish(e, false); if (m_changes != before && !m_elements.count(id)) return; }
            else Mix(e->now, e->from, e->to, e->aimed, Eased(*e, 1 - e->left / e->length));
        }
        if (e->stream == Element::Loads) { e->stream = Element::Loaded; Tell(e, "streamed_image_ready", 0, false); if (!m_elements.count(id)) return; }
        if (e->now.alpha <= kSeen || e->children.empty()) return;
        std::vector<std::pair<int, Element*>> children; children.reserve(e->children.size()); for (Element* c : e->children) children.emplace_back(c->id, c);
        const uint32_t since = m_changes;
        for (const auto& c : children) { if (m_changes != since) { const auto it = m_elements.find(c.first); if (it == m_elements.end() || it->second->parent != e) continue; } Move(c.second, ms); }
    }
    void Ui::Tick(float ms) { if (!L) return; const double was = std::floor(now); now += ms; server += ms; if (const double end = Number("gameScore.gameTimeEnd"); end > 0) Set("gameScore.gameTimeLow", end - server < 30000); if (m_root) Move(m_root, float(std::floor(now) - was)); }   // whole milliseconds

    // ---- Drawing ----

    void Ui::Size(const Element* e, float& w, float& h, float pw, float ph) const
    {
        const Look& l = e->now; w = (l.at[0][1] - l.at[0][0]) * pw + l.px[0][1] - l.px[0][0]; h = (l.at[1][1] - l.at[1][0]) * ph + l.px[1][1] - l.px[1][0];
        // a tight text is as wide as its words
        if (e->tight && measure && l.at[0][0] == l.at[0][1] && (l.at[0][0] == 0 || l.at[0][0] == 1)) w = e->text.empty() ? 0 : Natives::TextWide(*this, e, e->text, h);
    }

    // An item's size in a list that fits itself to its items: a text that never wraps is as wide as its words, a list inside as long as what shows in it
    float Ui::InRow(const Element* e, int axis, float size) const
    {
        if (e->kind == Element::Text) return !axis && measure && (e->align & kAcross) == kNoWrap ? e->text.empty() ? 0 : Natives::TextWide(*this, e, e->text, e->now.fontHeight > 0 ? e->now.fontHeight : e->now.px[1][1] - e->now.px[1][0]) : size;
        if (!e->tidy || e->kind != (axis ? Element::Column : Element::Row)) return size;
        float total = 0; for (size_t n = e->backed; n < e->children.size(); ++n)
        {
            const Element* c = e->children[n]; if (!c->visible || c->now.alpha <= kSeen) continue;
            float s[2]; Size(c, s[0], s[1], 0, 0); if (const float one = InRow(c, axis, s[axis]); !axis || one > 0) total += one + (total > 0 ? e->now.spacing : 0);
        }
        return total;
    }

    // A group that holds another one shows without its own effect. Facts: docs/runtime.md "Groups"
    static bool HoldsGroup(const Element* e)
    {
        if (e->kind == Element::Image || e->kind == Element::Text) return false;
        for (const Element* c : e->children) if (c->now.alpha > kSeen && (!c->target.empty() || HoldsGroup(c))) return true;
        return false;
    }

    void Ui::DrawElement(const Element* e, const Place& in, const float* placed, Pass& pass)
    {
        const Look& l = e->now; Place at; at.tint[3] = l.alpha * in.tint[3]; if (!e->visible || at.tint[3] <= kSeen || l.scale == 0 || l.tall == 0) return;
        Size(e, at.w, at.h, in.w, in.h); if (placed && e->kind == Element::Text) at.w = placed[2]; const float w = at.w, h = at.h, x = placed ? placed[0] : e->tight && l.at[0][0] == 1 ? in.w + l.px[0][1] - w : l.at[0][0] * in.w + l.px[0][0], y = placed ? placed[1] : l.at[1][0] * in.h + l.px[1][0];
        at.x = in.x + x; at.y = in.y + y; at.into = in.into; at.mask = in.mask; for (int k = 0; k < 3; ++k) at.tint[k] = (e->own ? 1 : in.tint[k]) * l.rgb[k];
        // about the middle and in this order: toward the camera, scale, turns about y, x and z. m: 3 rows of 4
        const auto rad = [](float deg) { return deg * kPi / 180; };
        const float sy = std::sin(rad(l.rot[1])), cy = std::cos(rad(l.rot[1])), sx = std::sin(rad(l.rot[0])), cx = std::cos(rad(l.rot[0])), sz = std::sin(-rad(l.rot[2])), cz = std::cos(-rad(l.rot[2])), k = l.scale, v = l.tall;
        const float r[3][3] = { { k * (cy * cz + sy * sx * sz), v * (sy * sx * cz - cy * sz), k * sy * cx }, { k * cx * sz, v * cx * cz, -v * sx }, { cy * sx * sz - sy * cz, sy * sz + cy * sx * cz, cy * cx } };
        const float mx = w / 2, my = h / 2, t[3] = { x + mx - r[0][0] * mx - r[0][1] * my, y + my - r[1][0] * mx - r[1][1] * my, l.zoom * m_game.zoom * kZoom * m_game.height - r[2][0] * mx - r[2][1] * my };
        for (int i = 0; i < 3; ++i) for (int n = 0; n < 4; ++n) { const auto col = [&](int row) { return n < 3 ? r[row][n] : t[row]; }; at.m[i * 4 + n] = in.m[i * 4] * col(0) + in.m[i * 4 + 1] * col(1) + in.m[i * 4 + 2] * col(2) + (n == 3 ? in.m[i * 4 + 3] : 0); }
        // what the camera in front of the screen's middle sees
        Item i; const float mid[2] = { m_width / 2, m_game.height / 2 }; const int from[3] = { 0, 1, 3 }; i.clip[2] = m_width; i.clip[3] = m_game.height;
        for (int n = 0; n < 3; ++n) { const float depth = (n == 2 ? 1.0f : 0.0f) - at.m[8 + from[n]] / (kCamera * m_game.height); i.m[6 + n] = depth; for (int a = 0; a < 2; ++a) i.m[a * 3 + n] = at.m[a * 4 + from[n]] - (n == 2 ? mid[a] : 0) + mid[a] * depth; }
        if (i.m[8] <= 0.05f) return;
        // a render to texture group: all below is drawn apart, into the box it takes on screen
        float box[4] = { 1e9f, 1e9f, -1e9f, -1e9f }; const bool apart = !e->target.empty() && !HoldsGroup(e); const std::shared_ptr<const Clip> outside = at.mask;
        if (apart)
        {
            for (int c = 0; c < 4; ++c) { float px, py; i.At(c & 1 ? w : 0, c & 2 ? h : 0, px, py); box[0] = (std::min)(box[0], px); box[1] = (std::min)(box[1], py); box[2] = (std::max)(box[2], px); box[3] = (std::max)(box[3], py); }
            if (!(box[2] - box[0] > 0 && box[3] - box[1] > 0) || box[2] <= 0 || box[3] <= 0 || box[0] >= m_width || box[1] >= m_game.height) return;
            at.into = ++pass.groups; at.mask = nullptr;
        }
        const auto vectors = [&] { for (int v = 0; v < 6; ++v) if (e->has >> (l.shader[v] - reinterpret_cast<const float*>(&l)) & 1) std::copy(l.shader[v], l.shader[v] + 4, m_shader[v]); if (e->nine[0] > 0 && w > 0 && h > 0) { m_shader[0][0] = e->nine[0] / w; m_shader[0][1] = e->nine[1] / h; } }; vectors();
        if (e->stencil)
        {
            const float* m = i.m; const float a = m[4] * m[8] - m[5] * m[7], b = m[5] * m[6] - m[3] * m[8], c = m[3] * m[7] - m[4] * m[6], det = m[0] * a + m[1] * b + m[2] * c; if (w <= 0 || h <= 0 || std::fabs(det) < 1e-9f) return;
            Clip cut; cut.up = at.mask;
            if (at.into) { const float flat[9] = { 1 / w, 0, -at.x / w, 0, 1 / h, -at.y / h, 0, 0, 1 }; std::copy(flat, flat + 9, cut.m); }   // the game cuts groups by the box without its turns
            else { const float back[9] = { a / w, (m[2] * m[7] - m[1] * m[8]) / w, (m[1] * m[5] - m[2] * m[4]) / w, b / h, (m[0] * m[8] - m[2] * m[6]) / h, (m[2] * m[3] - m[0] * m[5]) / h, c, m[1] * m[6] - m[0] * m[7], m[0] * m[4] - m[1] * m[3] }; for (int n = 0; n < 9; ++n) cut.m[n] = back[n] / det; }
            at.mask = std::make_shared<const Clip>(std::move(cut));
        }
        if (e->kind == Element::Image || e->kind == Element::Text)   // these draw no children
        {
            i.w = w; i.h = h; std::copy(at.tint, at.tint + 4, i.rgba); i.into = at.into; i.mask = at.mask; i.effect = e->material; std::copy(&m_shader[0][0], &m_shader[0][0] + 24, &i.shader[0][0]);
            if (e->kind == Element::Image) i.image = e->image.empty() ? "$white" : e->image;
            else
            {
                // no alignment: the side it is anchored to, and no line breaks
                const float a = l.at[0][0]; i.text = e->text.find("$(") == std::string::npos ? e->text : Filled(e->text); Keys(i.text, m_game); i.font = e->font; i.letters = l.letters; i.lines = l.lines;
                i.size = e->now.fontHeight; i.shrink = (e->align & (kShrink | kShrinkWrap)) != 0; i.wrap = e->align != 0 && !e->tight && !(e->align & (kShrink | kNoWrap)); i.align = e->align ? e->align : e->tight && a == l.at[0][1] && a != 0.5f ? 1 : a != l.at[0][1] || a == 0.5f ? 2 : a == 0 ? 1 : 4;
            }
            if (e->kind == Element::Image || !i.text.empty()) pass.out.push_back(std::move(i));
        }
        else if (e->kind == Element::Plain) for (const Element* child : e->children) DrawElement(child, at, nullptr, pass);
        else
        {
            const int axis = e->kind == Element::Row ? 0 : 1; const bool middle = e->align & (axis ? 16 : 2), far = !middle && e->align & (axis ? 32 : 4); float total = 0; std::vector<float> sizes, wide;
            const auto counts = [&](size_t n) { const Element* c = e->children[n]; return (!axis || sizes[n] > 0) && !(e->tidy && (!c->visible || c->now.alpha <= kSeen)) && !(e->backed && !n); };
            for (const Element* child : e->children) { float cw, ch; Size(child, cw, ch, w, h); wide.push_back(cw); sizes.push_back(axis ? ch : cw); if (e->tidy) { sizes.back() = InRow(child, axis, sizes.back()); if (!axis) wide.back() = sizes.back(); } if (counts(sizes.size() - 1) && (!e->tidy || total + sizes.back() != 0)) total += sizes.back() + l.spacing; }
            const float room = axis ? h : w; float run = middle ? (room - total + (axis ? 0 : l.spacing)) / 2 : far ? room : 0; bool begun = false;   // in a tidy list an item without width counts only behind another one
            for (size_t n = 0; n < e->children.size(); ++n)
            {
                const Element* child = e->children[n]; const Look& cl = child->now; float p[3] = { cl.at[0][0] * w + cl.px[0][0], cl.at[1][0] * h + cl.px[1][0], wide[n] }; if (n || !e->backed) p[axis] = far ? run - sizes[n] : run;   // from the far end the first is the last
                DrawElement(child, at, p, pass); if (counts(n) && (!e->tidy || begun || sizes[n] != 0)) { run += (sizes[n] + l.spacing) * (far ? -1 : 1); begun = true; }
            }
        }
        if (!apart) return;
        Item g; vectors(); g.m[0] = g.m[4] = g.m[8] = 1; g.m[2] = box[0]; g.m[5] = box[1]; g.w = box[2] - box[0]; g.h = box[3] - box[1]; g.clip[2] = m_width; g.clip[3] = m_game.height; g.into = in.into; g.of = at.into; g.mask = outside; g.effect = e->target;
        std::copy(in.tint, in.tint + 4, g.rgba); std::copy(&m_shader[0][0], &m_shader[0][0] + 24, &g.shader[0][0]); pass.out.push_back(std::move(g));   // the parent's color, the group has its own already
    }

    std::string Ui::Tree()
    {
        std::string out; if (!m_root) return out;
        std::function<void(const Element*, int, bool)> walk = [&](const Element* e, int depth, bool seen)
        {
            Push(const_cast<Element*>(e)); std::string id, state; lua_getfield(L, -1, "id"); if (lua_isstring(L, -1)) id = lua_tostring(L, -1); lua_pop(L, 1); lua_getfield(L, -1, "currentState"); if (lua_isstring(L, -1)) state = lua_tostring(L, -1); lua_pop(L, 2);
            const bool on = seen && e->visible && e->now.alpha > kSeen; const std::string font = e->kind == Element::Text ? e->font + " " + std::to_string(int(e->now.fontHeight)) + " align " + std::to_string(e->align) : ""; char line[320]; snprintf(line, sizeof line, "%*s%s%s [%s] %s%s a %.2f x %.0f..%.0f y %.0f..%.0f %s%s %s %s\n", depth, "", on ? "" : "-", id.c_str(), state.c_str(), e->kind == Element::Image ? "image " : e->kind == Element::Text ? "text " : "",
                (e->image + e->text).c_str(), e->now.alpha, e->now.px[0][0], e->now.px[0][1], e->now.px[1][0], e->now.px[1][1], e->material.c_str(), e->target.c_str(), e->moving ? e->motion.c_str() : "", font.c_str());
            out += line; for (const Element* c : e->children) walk(c, depth + 1, on);
        };
        walk(m_root, 0, true); return out;
    }

    void Ui::Draw(std::vector<Item>& out, float width)
    {
        m_width = width; if (!m_root) return;
        Place all{ { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 }, width, m_game.height, 0, 0, { 1, 1, 1, 1 }, 0, nullptr }; Pass pass{ out }; DrawElement(m_root, all, nullptr, pass);
    }
}
