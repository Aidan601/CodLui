// Compiled scripts without the game: luactest load <files...> | pair <compiled> <source> | fuzz <seconds> <seed> <files...>
#include "../src/games/t7/t7.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <vector>

extern "C"
{
#include "../third_party/lua/lua.h"
#include "../third_party/lua/lauxlib.h"
#include "../third_party/lua/lualib.h"
#include "../third_party/lua/lobject.h"
#include "../third_party/lua/lopcodes.h"
#include "../third_party/lua/lstate.h"
}

// Black Ops II says 0D in its header, Black Ops 4 lists 14 types, Black Ops III 0E and 13
static bool FromCompiled(const std::string& b, std::string& chunk, std::string& why)
{
    if (b.size() > 14 && b[5] == 0x0D) return codlui::t7::FromCompiledT6(b, chunk, why);
    return b.size() > 14 && b[14] == 14 ? codlui::t7::FromCompiledT8(b, chunk, why) : codlui::t7::FromCompiled(b, chunk, why);
}

using Clock = std::chrono::steady_clock;
static Clock::time_point g_until;
static std::string Read(const char* p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
static void Watch(lua_State* L, lua_Debug*) { if (Clock::now() > g_until) luaL_error(L, "too long"); }
static bool Load(lua_State* L, const std::string& chunk, const char* name)
{
    struct Left { const std::string* s; } left{ &chunk };
    return !lua_loadcompiled(L, [](lua_State*, void* p, size_t* n) -> const char* { auto& l = *static_cast<Left*>(p); if (!l.s) return nullptr; const std::string* s = l.s; l.s = nullptr; *n = s->size(); return s->data(); }, &left, name);
}
static int Functions(const Proto* p) { int n = 1; for (int i = 0; i < p->sizep; ++i) n += Functions(p->p[i]); return n; }

static std::string K(const Proto* p, int k)
{
    const TValue* v = &p->k[k]; char t[64];
    if (ttisstring(v)) return "'" + std::string(svalue(v), tsvalue(v)->len) + "'";
    if (ttisnumber(v)) { sprintf_s(t, "%.7g", nvalue(v)); return t; }
    return ttisnil(v) ? "nil" : bvalue(v) ? "true" : "false";
}

// One line for each instruction, the same for both compilers
static std::vector<std::string> List(const Proto* p)
{
    std::vector<std::string> out;
    for (int pc = 0; pc < p->sizecode; ++pc)
    {
        const Instruction i = p->code[pc]; const OpCode op = GET_OPCODE(i); std::string s = luaP_opnames[op]; char t[64]; if (op != OP_JMP) { sprintf_s(t, " %d", GETARG_A(i)); s += t; }
        const auto arg = [&](int v, OpArgMask m) { s += " "; s += m == OpArgK && ISK(v) ? K(p, INDEXK(v)) : std::to_string(v); };
        if (op == OP_NEWTABLE) {}   // the sizes are hints
        else if (op == OP_TAILCALL) arg(GETARG_B(i), OpArgU);
        else if (getOpMode(op) == iABC) { if (getBMode(op) != OpArgN) arg(GETARG_B(i), getBMode(op)); if (getCMode(op) != OpArgN) arg(GETARG_C(i), getCMode(op)); }
        else if (getOpMode(op) == iABx) s += " " + (getBMode(op) == OpArgK ? K(p, GETARG_Bx(i)) : std::to_string(GETARG_Bx(i)));
        else s += " " + std::to_string(GETARG_sBx(i));
        out.push_back(s);
    }
    return out;
}
struct Score { int functions = 0, same = 0, instructions = 0, shown = 0; };
static void Compare(const Proto* a, const Proto* b, const std::string& path, Score& s)
{
    const auto x = List(a), y = List(b); ++s.functions; s.instructions += int(x.size());
    const bool head = a->nups == b->nups && a->numparams == b->numparams && a->is_vararg == b->is_vararg && a->sizep == b->sizep;
    if (x == y && head) ++s.same;
    else if (s.shown++ < 6)
    {
        size_t i = 0; while (i < x.size() && i < y.size() && x[i] == y[i]) ++i;
        printf("  %s: %zu and %zu instructions, ups %d %d, functions %d %d, stack %d %d, first difference at %zu\n", path.c_str(), x.size(), y.size(), a->nups, b->nups, a->sizep, b->sizep, a->maxstacksize, b->maxstacksize, i);
        for (size_t k = i; k < i + 4; ++k) printf("    %-46s | %s\n", k < x.size() ? x[k].c_str() : "", k < y.size() ? y[k].c_str() : "");
    }
    for (int i = 0; i < a->sizep && i < b->sizep; ++i) Compare(a->p[i], b->p[i], path + "." + std::to_string(i), s);
}

// Anything a script asks for is there: indexed, called and compared without an error
static const char kWorld[] = R"(
local meta = {} ; local function new() return setmetatable({}, meta) end
meta.__index = function(t, k) if type(k) == 'number' then return nil end local v = new() rawset(t, k, v) return v end
meta.__call = function(_, ...) for i = 1, select('#', ...) do local f = select(i, ...) if type(f) == 'function' and __deep < 6 then __deep = __deep + 1 pcall(f, new(), new(), 1, 'x') __deep = __deep - 1 end end return new(), 1, 'x' end
for _, n in ipairs { '__add', '__sub', '__mul', '__div', '__mod', '__pow', '__unm', '__len' } do meta[n] = function() return 1 end end
meta.__concat = function() return 'x' end meta.__lt = function() return true end meta.__le = function() return true end
__deep = 0
setmetatable(_G, { __index = function(t, k) local v = new() rawset(t, k, v) return v end })
)";
static lua_State* World()
{
    lua_State* L = luaL_newstate(); luaL_openlibs(L); for (const char* n : { "io", "os", "package", "debug", "dofile", "loadfile", "require", "print" }) { lua_pushnil(L); lua_setglobal(L, n); }
    if (luaL_dostring(L, kWorld)) printf("world: %s\n", lua_tostring(L, -1)); lua_sethook(L, Watch, LUA_MASKCOUNT, 1000); return L;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0); const std::string mode = argc > 1 ? argv[1] : ""; int bad = 0; std::string chunk, why;
    if (mode == "load")
    {
        int functions = 0, ran = 0; for (int i = 2; i < argc; ++i)
        {
            lua_State* L = World(); g_until = Clock::now() + std::chrono::seconds(2); bool ok = FromCompiled(Read(argv[i]), chunk, why);
            if (ok && !Load(L, chunk, "=x")) { ok = false; why = lua_tostring(L, -1); }
            if (!ok) { ++bad; printf("FAILED %s: %s\n", argv[i], why.c_str()); lua_close(L); continue; }
            functions += Functions(clvalue(L->top - 1)->l.p); if (!lua_pcall(L, 0, 0, 0)) ++ran; else printf("ran into %s: %s\n", lua_tostring(L, -1), argv[i]); lua_close(L);
        }
        printf("%d files, %d not loaded, %d functions, %d ran\n", argc - 2, bad, functions, ran); return bad != 0;
    }
    if (mode == "pair" && argc == 4)
    {
        lua_State* L = luaL_newstate(); const std::string source = Read(argv[3]); if (!FromCompiled(Read(argv[2]), chunk, why) || !Load(L, chunk, "=x")) { printf("compiled: %s\n", why.empty() ? lua_tostring(L, -1) : why.c_str()); return 1; }
        if (luaL_loadbuffer(L, source.data(), source.size(), "=x")) { printf("source: %s\n", lua_tostring(L, -1)); return 1; }
        Score s; Compare(clvalue(L->top - 2)->l.p, clvalue(L->top - 1)->l.p, "main", s); printf("%d of %d functions are the same, %d instructions, %s\n", s.same, s.functions, s.instructions, argv[2]); return s.same != s.functions;
    }
    if (mode == "fuzz" && argc > 4)
    {
        const auto end = Clock::now() + std::chrono::seconds(atoi(argv[2])); std::mt19937 r(unsigned(atoi(argv[3]))); std::vector<std::string> files; for (int i = 4; i < argc; ++i) files.push_back(Read(argv[i]));
        long tried = 0, loaded = 0, ran = 0;
        while (Clock::now() < end)
        {
            std::string b = files[r() % files.size()]; const int changes = 1 + r() % 6;
            for (int c = 0; c < changes && b.size() > 300; ++c)
            {
                const size_t at = 0xF8 + r() % (b.size() - 0xF8);
                switch (r() % 5) { case 0: b[at] = char(r()); break; case 1: b[at] ^= char(1 << (r() % 8)); break; case 2: { const size_t w = at & ~size_t(3); if (w + 4 <= b.size()) { uint32_t v; memcpy(&v, &b[w], 4); v = (v & 0x1FFFFFF) | (uint32_t(r() % 100) << 25); memcpy(&b[w], &v, 4); } break; }
                case 3: { const size_t x = at & ~size_t(3), y = (0xF8 + r() % (b.size() - 0xF8)) & ~size_t(3); if (x + 4 <= b.size() && y + 4 <= b.size()) memcpy(&b[x], &b[y], 4); break; } case 4: if (r() % 8 == 0) b.resize(at); else b[at] = char(r() % 8); break; }
            }
            ++tried; if (!FromCompiled(b, chunk, why)) continue;
            lua_State* L = World(); if (Load(L, chunk, "=x")) { ++loaded; g_until = Clock::now() + std::chrono::milliseconds(40); lua_gc(L, LUA_GCSETPAUSE, 100); lua_gc(L, LUA_GCSETSTEPMUL, 1000); if (!lua_pcall(L, 0, 0, 0)) ++ran; } lua_gc(L, LUA_GCCOLLECT, 0); lua_close(L);
        }
        printf("%ld damaged files, %ld loaded, %ld ran to the end, no crash\n", tried, loaded, ran); return 0;
    }
    printf("luactest load <files...> | pair <compiled> <source> | fuzz <seconds> <seed> <files...>\n"); return 2;
}
