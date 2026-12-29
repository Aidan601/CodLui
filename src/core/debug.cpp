// MAP: life (Attach, Loaded, Poll, Hold) | stopping (Line, Caught, Hits) | breakpoints | stack | variables (Describe, Show) | expressions (Read, Write, Evaluate) | requests (Answer)
#include "../dap/wire.h"
#include "debug.h"
#include "ui.h"
#include <algorithm>
#include <filesystem>

extern "C"
{
#include "../../third_party/lua/lua.h"
#include "../../third_party/lua/lauxlib.h"
#include "../../third_party/lua/lobject.h"
#include "../../third_party/lua/lstate.h"
}

namespace codlui
{
    using dap::Json;

    namespace
    {
        constexpr size_t kMostInside = 5000; constexpr int kMostFrames = 200;
        std::string Norm(const std::string& p)
        {
            std::string s = p; std::error_code e; const std::string real = std::filesystem::weakly_canonical(std::filesystem::u8path(p), e).u8string(); if (!e && !real.empty()) s = real;
            for (char& c : s) c = c == '/' ? '\\' : char(tolower(static_cast<unsigned char>(c))); return s;
        }
        std::string NameOf(const std::string& path) { const size_t s = path.find_last_of("\\/"); return s == std::string::npos ? path : path.substr(s + 1); }
        bool Plain(const std::string& s) { if (s.empty() || isdigit(static_cast<unsigned char>(s[0]))) return false; for (const char c : s) if (!isalnum(static_cast<unsigned char>(c)) && c != '_') return false; return true; }
        std::string Quoted(const std::string& s) { std::string out = "\""; for (const char c : s) { if (c == '"' || c == '\\') out += '\\'; if (c == '\n') out += "\\n"; else out += c; } return out + "\""; }
        std::string Digits(double v) { char t[40]; snprintf(t, sizeof t, "%.14g", v); return t; }
        void Lines(const Proto* p, std::set<int>& out) { for (int i = 0; i < p->sizelineinfo; ++i) out.insert(p->lineinfo[i]); for (int i = 0; i < p->sizep; ++i) Lines(p->p[i], out); }
        // An element's own fields, which its metatable leads to
        void Fields(lua_State* L, int at) { lua_getmetatable(L, at); lua_getfield(L, -1, "__index"); lua_remove(L, -2); }
        int Depth(const lua_State* L) { return int(L->ci - L->base_ci); }
        Json Scope(const char* name, int ref, bool slow = false) { return Json::object().set("name", name).set("variablesReference", ref).set("expensive", slow); }
    }

    // Code that the editor asked for: no breakpoints, a second at most, and the scripts' own time does not run on
    struct Debugger::Quiet
    {
        Debugger& d; lua_State* L; const bool quiet; const lu_byte hooks; const std::chrono::steady_clock::time_point until;
        explicit Quiet(Debugger& own) : d(own), L(own.m_at), quiet(own.m_quiet), hooks(own.m_at->allowhook), until(own.m_ui->m_until)
        {
            d.m_quiet = true; L->allowhook = 1; ++d.m_ui->m_depth; d.m_ui->m_until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        }
        ~Quiet() { d.m_quiet = quiet; L->allowhook = hooks; --d.m_ui->m_depth; d.m_ui->m_until = until; d.m_ui->L = L; }
    };

    // ---- Life ----

    Debugger::Debugger() = default;
    Debugger::~Debugger() { if (m_ui) m_ui->debugger = nullptr; Detach(); }
    bool Debugger::Listen(int port, std::string& error) { m_wire = std::make_unique<dap::Wire>(); if (m_wire->Start(port, error)) return true; m_wire.reset(); return false; }
    bool Debugger::Connected() const { return m_wire ? bool(m_wire->there) : m_there; }
    void Debugger::Attach(Ui& ui, lua_State* L)
    {
        Detach(); m_ui = &ui; m_main = m_at = L; m_closing = false; for (auto& s : m_sources) for (Break& b : s.second.breaks) b.hits = 0; Hook();
    }
    void Debugger::Detach()
    {
        m_refs.clear(); m_frames.clear(); m_files.clear(); m_lines.clear(); m_step = Step::None; m_ui = nullptr; m_main = m_at = nullptr;
        for (auto& s : m_sources) { s.second.file = nullptr; for (Break& b : s.second.breaks) b.line = 0; }
    }
    void Debugger::Loaded(lua_State* L, const std::string& source, const std::string& path, const std::string& text, bool stock, bool moved, bool compiled)
    {
        std::unique_ptr<File>& f = m_files[source]; if (!f) { f = std::make_unique<File>(); f->id = int(m_files.size()); }
        f->source = source; f->path = path; f->stock = stock; f->moved = moved; f->compiled = compiled; f->text = moved ? text : std::string(); f->lines.clear();
        std::error_code e; const std::string real = std::filesystem::canonical(std::filesystem::u8path(path), e).u8string(); if (!e) f->path = real;   // as it is written on disk, else the editor opens it twice
        if (!compiled) Lines(clvalue(L->top - 1)->l.p, f->lines);
        f->key = Norm(f->path); const auto s = m_sources.find(moved ? "#" + std::to_string(f->id) : f->key); if (s != m_sources.end()) { Place(s->second, true); Hook(); }
    }
    void Debugger::Poll()
    {
        if (poll) poll();
        if (!m_wire) return;
        std::string body, error;
        while (m_wire->Next(body))
        {
            if (body.empty()) { Gone(); continue; }
            Json q; if (!Json::parse(body, q, error) || !q.isObject() || q.str("type") != "request") continue;
            m_wire->Send(Answer(q).dump()); if (q.str("command") == "initialize") Say("initialized", Json::object());
        }
    }
    std::string Debugger::Ask(const std::string& request) { Json q; std::string error; return Json::parse(request, q, error) && q.isObject() ? Answer(q).dump() : std::string(); }
    void Debugger::Gone() { m_ready = m_there = m_errors = m_ownErrors = false; m_sources.clear(); Go(Step::None); }
    void Debugger::Hold(lua_State* L, const char* reason, const std::string& text, int id)
    {
        if (m_held || m_closing || !m_ready || m_quiet) return;
        lua_State* const before = m_at; m_at = L; Stack(L); if (m_frames.empty()) { m_at = before; return; }
        const auto from = std::chrono::steady_clock::now(); const int top = lua_gettop(L); m_held = true; m_entering = false; m_step = Step::None; m_lastError = text;
        Json b = Json::object(); b.set("reason", reason).set("threadId", first + 1).set("allThreadsStopped", true);
        if (!text.empty()) b.set("description", !strcmp(reason, "exception") ? "Paused on a script error" : text).set("text", text);
        if (id) b.set("hitBreakpointIds", Json::array().push(first + id));
        Say("stopped", b);
        while (m_held)
        {
            Poll(); if (!m_held) break;
            if (idle ? idle() : (Sleep(2), true)) continue;
            m_closing = true; Say("continued", Json::object().set("threadId", first + 1).set("allThreadsContinued", true)); Go(Step::None);
        }
        lua_settop(L, top); m_at = before; m_ui->L = L; m_ui->m_until += std::chrono::steady_clock::now() - from;   // the wait is not the script's
    }
    void Debugger::Go(Step step)
    {
        if (m_main) for (const Ref& r : m_refs) if (r.kind == Ref::Inside) luaL_unref(m_main, LUA_REGISTRYINDEX, r.value);
        m_refs.clear(); m_entering = false; m_step = step; m_stepIn = m_at;
        if (m_held && step != Step::None) { const CallInfo* c = m_at->base_ci + m_frames[0].call; m_stepDepth = m_frames[0].call; m_stepTails = c->tailcalls; }
        m_frames.clear(); m_held = false; Hook();
    }
    void Debugger::Into(bool on) { if (m_held || on == m_entering || (on && m_step != Step::None) || !m_ready) return; m_entering = on; m_step = on ? Step::Any : Step::None; Hook(); }
    // Lua counts instructions for the time limit in any case, lines only while they matter
    void Debugger::Hook()
    {
        m_lines.clear(); for (const auto& s : m_sources) for (const Break& b : s.second.breaks) if (b.line) m_lines.insert(b.line);
        const bool lines = m_ready && (m_step != Step::None || !m_lines.empty());
        for (lua_State* L : { m_main, m_at }) if (L && lua_gethook(L)) lua_sethook(L, lua_gethook(L), LUA_MASKCOUNT | (lines ? LUA_MASKLINE : 0), lua_gethookcount(L));
    }

    // ---- Stopping ----

    void Debugger::Line(lua_State* L, int line)
    {
        if (m_quiet || !m_ready || m_closing || m_held) return;
        const bool here = m_lines.count(line) != 0; if (!here && m_step == Step::None) return;
        lua_Debug ar; if (!lua_getstack(L, 0, &ar)) return; lua_getinfo(L, "S", &ar);
        const auto f = m_files.find(ar.source); if (f == m_files.end()) return;
        if (here) for (auto& s : m_sources) if (s.second.file == f->second.get()) for (Break& b : s.second.breaks) if (b.line == line && Hits(L, b)) { Hold(L, "breakpoint", "", b.id); return; }
        if (m_step == Step::None || (m_entering && enter && !enter())) return;
        const int depth = Depth(L), tails = L->ci->tailcalls; bool stop = m_step == Step::Any || m_step == Step::In;
        if (!stop && L == m_stepIn) stop = depth < m_stepDepth || (m_step == Step::Over && depth == m_stepDepth && tails <= m_stepTails);
        if (stop) Hold(L, m_step == Step::Any && !m_entering ? "pause" : "step", "");
    }
    void Debugger::Returned(lua_State* L, bool last)
    {
        if (m_step == Step::None || m_step == Step::Any || m_quiet) return;
        if (last) { m_step = Step::None; Hook(); if (left) left(); }                          // nothing is left to step in
        else if (L == m_stepIn) m_stepDepth = (std::min)(m_stepDepth, Depth(L));    // the stepped function is over, the next callback is not its caller
    }
    void Debugger::Caught(lua_State* L, const std::string& what)
    {
        if (!m_ready || m_quiet || m_held || !(m_errors || m_ownErrors)) return;
        bool own = m_errors; lua_Debug ar;
        for (int i = 0; !own && i < kMostFrames && lua_getstack(L, i, &ar); ++i)
        {
            lua_getinfo(L, "S", &ar); const auto f = m_files.find(ar.source); if (f == m_files.end()) continue;
            own = mine ? mine(f->second->path) : !f->second->stock;
        }
        if (own) Hold(L, "exception", what);
    }
    bool Debugger::Hits(lua_State* L, Break& b)
    {
        lua_State* const before = m_at; m_at = L; Stack(L); const int top = lua_gettop(L); std::string error, log; bool on = !m_frames.empty();
        if (on && !b.condition.empty())
        {
            if (Evaluate(b.condition, 0, error)) on = lua_toboolean(L, -1) != 0; else { on = false; if (!b.told) Output("breakpoint condition \"" + b.condition + "\": " + error + "\n", "stderr"); b.told = true; }
        }
        if (on) ++b.hits;
        if (on && !b.hit.empty())
        {
            const size_t digits = b.hit.find_first_of("0123456789"); const int n = digits == std::string::npos ? 1 : atoi(b.hit.c_str() + digits); const char c = b.hit[0]; const bool eq = b.hit.size() > 1 && b.hit[1] == '=';
            on = c == '%' ? n > 0 && b.hits % n == 0 : c == '=' ? b.hits == n : c == '>' ? (eq ? b.hits >= n : b.hits > n) : c == '<' ? (eq ? b.hits <= n : b.hits < n) : b.hits >= n;
        }
        if (on && !b.log.empty()) { Output(Fill(b.log) + "\n", "console"); on = false; }
        lua_settop(L, top); m_frames.clear(); m_at = before; return on;
    }
    std::string Debugger::Fill(const std::string& text)
    {
        std::string out;
        for (size_t i = 0; i < text.size();)
        {
            const size_t end = text[i] == '{' ? text.find('}', i) : std::string::npos; if (end == std::string::npos) { out += text[i++]; continue; }
            std::string error; if (!Evaluate(text.substr(i + 1, end - i - 1), 0, error)) out += "{" + error + "}"; else { out += lua_type(m_at, -1) == LUA_TSTRING ? lua_tostring(m_at, -1) : Describe(-1); lua_pop(m_at, 1); } i = end + 1;
        }
        return out;
    }
    void Debugger::Printed(const std::string& text, bool error) { if (m_ready) Output((error ? "script error: " : "") + text + (!text.empty() && text.back() == '\n' ? "" : "\n"), error ? "stderr" : "stdout"); }
    void Debugger::Output(const std::string& text, const char* category)
    {
        Json b = Json::object(); b.set("category", category).set("output", text); if (!m_frames.empty()) b.set("source", SourceOf(m_frames[0].file)).set("line", m_frames[0].line); Say("output", b);
    }

    // ---- Breakpoints ----

    Json Debugger::SourceOf(const File* f) const
    {
        Json s = Json::object(); s.set("name", NameOf(f->path)); if (f->moved) s.set("sourceReference", first + f->id).set("origin", "repaired by the library, its lines are not the file's"); else s.set("path", f->path); return s;
    }
    std::string Debugger::KeyOf(const Json& source) const { const int id = source.integer("sourceReference", 0); return id ? "#" + std::to_string(id - first) : Norm(source.str("path")); }
    // Moves each breakpoint to the first line with code from the one asked for
    void Debugger::Place(Source& s, bool tell)
    {
        s.file = nullptr; for (const auto& f : m_files) if (s.key[0] == '#' ? s.key == "#" + std::to_string(f.second->id) : f.second->key == s.key) s.file = f.second.get();
        for (Break& b : s.breaks)
        {
            b.line = 0; if (s.file && !(s.file->moved && s.key[0] != '#')) { const auto at = s.file->lines.lower_bound(b.asked); if (at != s.file->lines.end()) b.line = *at; }
            if (tell) Say("breakpoint", Json::object().set("reason", "changed").set("breakpoint", Json::object().set("id", first + b.id).set("verified", b.line != 0).set("line", b.line ? b.line : b.asked)));
        }
    }
    Json Debugger::Breaks(const Json& args)
    {
        const Json* source = args.get("source"); const std::string key = source ? KeyOf(*source) : ""; Json out = Json::array(); if (key.empty()) return Json::object().set("breakpoints", out);
        Source& s = m_sources[key]; s.key = key; s.breaks.clear();
        if (const Json* list = args.get("breakpoints")) for (const Json& j : list->a) { Break b; b.id = m_nextBreak++; b.asked = j.integer("line", 0); b.condition = j.str("condition"); b.hit = j.str("hitCondition"); b.log = j.str("logMessage"); s.breaks.push_back(b); }
        Place(s, false); Hook();
        for (const Break& b : s.breaks)
        {
            Json x = Json::object(); x.set("id", first + b.id).set("verified", b.line != 0).set("line", b.line ? b.line : b.asked);
            if (!b.line) x.set("message", !m_ui ? "waits for the HUD to load" : !s.file ? "the HUD has not loaded this file" : s.file->moved ? "the HUD runs a repaired copy with other lines, stop in it once to set breakpoints there" : s.file->compiled ? "a compiled script has no lines" : "no code from here on");
            out.push(x);
        }
        return Json::object().set("breakpoints", out);
    }

    // ---- Stack ----

    void Debugger::Stack(lua_State* L)
    {
        m_frames.clear(); lua_Debug ar;
        for (int i = 0; int(m_frames.size()) < kMostFrames && lua_getstack(L, i, &ar); ++i)
        {
            lua_getinfo(L, "Snl", &ar); const auto f = m_files.find(ar.source); if (!ar.i_ci || f == m_files.end()) continue;   // a lost tail call, C or the library's own Lua
            Frame x; x.call = ar.i_ci; x.line = ar.currentline; x.file = f->second.get();
            x.name = ar.name && *ar.name ? ar.name : !strcmp(ar.what, "main") ? NameOf(x.file->path) : f->second->compiled ? "function" : "function at line " + std::to_string(ar.linedefined); m_frames.push_back(std::move(x));
        }
    }
    Json Debugger::Frames(const Json& args)
    {
        Json list = Json::array(); const size_t from = size_t((std::max)(0, args.integer("startFrame", 0))), most = size_t((std::max)(0, args.integer("levels", 0)));
        for (size_t i = from; i < m_frames.size() && (!most || i < from + most); ++i)
        {
            const Frame& f = m_frames[i]; Json j = Json::object(); j.set("id", first + int(i) + 1).set("name", f.name).set("source", SourceOf(f.file)).set("line", f.line).set("column", 1);
            if (mine ? !mine(f.file->path) : f.file->stock) j.set("presentationHint", "subtle"); list.push(j);
        }
        return Json::object().set("stackFrames", list).set("totalFrames", m_frames.size());
    }

    // ---- Variables ----

    const Element* Debugger::ElementAt(int at) const
    {
        if (lua_type(m_at, at) != LUA_TUSERDATA || lua_objlen(m_at, at) != sizeof(Element*)) return nullptr;
        const Element* e = *static_cast<Element* const*>(lua_touserdata(m_at, at)); for (const auto& x : m_ui->m_elements) if (x.second == e) return e;
        return nullptr;
    }
    std::string Debugger::ModelPath(unsigned id) const
    {
        std::string out; const auto& all = m_ui->m_models; for (uint32_t m = id; m > 2 && m < all.size(); m = all[m].parent) out = all[m].name + (out.empty() ? "" : "." + out); return out;
    }
    std::string Debugger::Describe(int at, size_t most)
    {
        lua_State* const L = m_at;
        switch (lua_type(L, at))
        {
        case LUA_TNIL: case LUA_TNONE: return "nil";
        case LUA_TBOOLEAN: return lua_toboolean(L, at) ? "true" : "false";
        case LUA_TNUMBER: return Digits(lua_tonumber(L, at));
        case LUA_TSTRING: { size_t n = 0; const char* t = lua_tolstring(L, at, &n); return n > most ? Quoted(std::string(t, most)) + "..." : Quoted(std::string(t, n)); }
        case LUA_TTABLE:
        {
            lua_pushvalue(L, at); size_t n = 0; lua_pushnil(L); while (lua_next(L, -2)) { lua_pop(L, 1); if (++n == 1000) { lua_pop(L, 1); break; } } lua_pop(L, 1);
            return "table, " + std::to_string(n) + (n == 1000 ? " or more" : "") + (n == 1 ? " entry" : " entries");
        }
        case LUA_TFUNCTION:
        {
            lua_Debug ar; lua_pushvalue(L, at); lua_getinfo(L, ">S", &ar); const auto f = m_files.find(ar.source);
            return f == m_files.end() ? "function of the engine" : f->second->compiled ? "function in " + NameOf(f->second->path) : "function at " + NameOf(f->second->path) + ":" + std::to_string(ar.linedefined);
        }
        case LUA_TLIGHTUSERDATA:
        {
            const size_t m = reinterpret_cast<size_t>(lua_touserdata(L, at)); const auto& all = m_ui->m_models; if (!m || m >= all.size() || !all[m].used) return "no model";
            const std::string path = ModelPath(unsigned(m)); m_ui->L = L; m_ui->PushValue(all[m].value); const std::string v = all[m].value.type == Value::None ? "" : " = " + (lua_type(L, -1) == LUA_TLIGHTUSERDATA ? "a model" : Describe(-1)); lua_pop(L, 1); return "model " + (path.empty() ? all[m].name : path) + v;
        }
        case LUA_TUSERDATA:
            if (const Element* e = ElementAt(at))
            {
                static const char* const kKinds[] = { "element", "image", "text", "column", "row" }; std::string name; m_ui->L = L; Fields(L, at); lua_getfield(L, -1, "id"); if (lua_type(L, -1) == LUA_TSTRING) name = lua_tostring(L, -1); lua_pop(L, 2);
                return std::string(kKinds[e->kind]) + " " + std::to_string(e->id) + (name.empty() ? "" : " " + name) + (e->kind == Element::Image ? " " + Quoted(e->image) : e->kind == Element::Text ? " " + Quoted(e->text) : "");
            }
            [[fallthrough]];
        default: return luaL_typename(L, at);
        }
    }
    Json Debugger::Show(const std::string& name, const std::string& path)
    {
        lua_State* const L = m_at; Json j = Json::object(); int ref = 0; const int type = lua_type(L, -1);
        j.set("name", name).set("value", Describe(-1)).set("type", ElementAt(-1) ? "element" : type == LUA_TLIGHTUSERDATA ? "model" : lua_typename(L, type));
        if (type == LUA_TLIGHTUSERDATA) { const int m = int(reinterpret_cast<size_t>(lua_touserdata(L, -1))); if (m > 0 && size_t(m) < m_ui->m_models.size() && !m_ui->m_models[size_t(m)].children.empty()) ref = Add({ Ref::Model, 0, m, "" }); lua_pop(L, 1); }
        else if (type == LUA_TTABLE || ElementAt(-1)) ref = Add({ Ref::Inside, 0, luaL_ref(L, LUA_REGISTRYINDEX), path });
        else lua_pop(L, 1);
        j.set("variablesReference", ref); if (!path.empty()) j.set("evaluateName", path); return j;
    }
    Json Debugger::Scopes(const Json& args)
    {
        Json list = Json::array(); const int f = args.integer("frameId", 0) - first - 1;
        if (m_held && f >= 0 && size_t(f) < m_frames.size())
        {
            list.push(Scope("Locals", Add({ Ref::Locals, f, 0, "" })).set("presentationHint", "locals")); list.push(Scope("Upvalues", Add({ Ref::Upvalues, f, 0, "" })));
            list.push(Scope("Models", Add({ Ref::Model, f, 2, "" }))); lua_pushvalue(m_at, LUA_GLOBALSINDEX); list.push(Scope("Globals", Add({ Ref::Inside, f, luaL_ref(m_at, LUA_REGISTRYINDEX), "_G" }), true));
        }
        return Json::object().set("scopes", list);
    }
    Json Debugger::Variables(const Json& args)
    {
        Json list = Json::array(); const auto done = [&] { return Json::object().set("variables", list); }; const int id = args.integer("variablesReference", 0) - first; if (!m_ui || id < 1 || size_t(id) > m_refs.size()) return done();
        const Ref r = m_refs[size_t(id) - 1]; lua_State* const L = m_at; luaL_checkstack(L, 20, "debugger"); m_ui->L = L; const char* n;
        const auto text = [&](const char* name, const std::string& v) { list.push(Json::object().set("name", name).set("value", v).set("variablesReference", 0)); };
        if (r.kind == Ref::Locals)
        {
            if (size_t(r.frame) >= m_frames.size()) return done(); lua_Debug ar{}; ar.i_ci = m_frames[size_t(r.frame)].call; const bool bare = m_frames[size_t(r.frame)].file->compiled;
            // a name that is used again hides the one before
            std::vector<std::pair<std::string, int>> names; for (int i = 1; (n = lua_getlocal(L, &ar, i)) != nullptr; ++i) { lua_pop(L, 1); std::string s = n; if (s[0] == '(') { if (!bare) continue; s = "#" + std::to_string(i); } names.erase(std::remove_if(names.begin(), names.end(), [&](const auto& x) { return x.first == s; }), names.end()); names.push_back({ s, i }); }
            for (const auto& x : names) if (lua_getlocal(L, &ar, x.second)) list.push(Show(x.first, Plain(x.first) ? x.first : ""));
        }
        else if (r.kind == Ref::Upvalues)
        {
            if (size_t(r.frame) >= m_frames.size()) return done(); lua_Debug ar{}; ar.i_ci = m_frames[size_t(r.frame)].call; lua_getinfo(L, "f", &ar); const int fn = lua_gettop(L);
            for (int i = 1; (n = lua_getupvalue(L, fn, i)) != nullptr; ++i) { const std::string s = *n ? n : "#" + std::to_string(i); list.push(Show(s, Plain(s) ? s : "")); }
            lua_settop(L, fn - 1);
        }
        else if (r.kind == Ref::Model)
        {
            const auto& all = m_ui->m_models; if (size_t(r.value) >= all.size()) return done(); std::vector<uint32_t> kids = all[size_t(r.value)].children;
            std::sort(kids.begin(), kids.end(), [&](uint32_t a, uint32_t b) { return _stricmp(all[a].name.c_str(), all[b].name.c_str()) < 0; }); if (kids.size() > kMostInside) kids.resize(kMostInside);
            for (const uint32_t k : kids)
            {
                const Value& v = all[k].value; m_ui->PushValue(v); const int in = all[k].children.empty() ? 0 : Add({ Ref::Model, 0, int(k), "" });
                list.push(Json::object().set("name", all[k].name).set("value", v.type == Value::None ? (in ? "" : "not set") : Describe(-1)).set("type", "model").set("variablesReference", in)); lua_pop(L, 1);
            }
        }
        else if (r.kind == Ref::Look || r.kind == Ref::Children)
        {
            const auto it = m_ui->m_elements.find(r.value); if (it == m_ui->m_elements.end()) return done(); Element* const e = it->second;
            if (r.kind == Ref::Children) { for (size_t i = 0; i < e->children.size() && i < kMostInside; ++i) { m_ui->Push(e->children[i]); list.push(Show("[" + std::to_string(i + 1) + "]", "")); } return done(); }
            const Look& l = e->now; const auto edge = [&](int a) { return Digits(l.at[a][0]) + ", " + Digits(l.at[a][1]) + ", " + Digits(l.px[a][0]) + ", " + Digits(l.px[a][1]); };
            text("left right", edge(0)); text("top bottom", edge(1)); text("alpha", Digits(l.alpha)); text("rgb", Digits(l.rgb[0]) + ", " + Digits(l.rgb[1]) + ", " + Digits(l.rgb[2])); text("scale", Digits(l.scale));
            text("rotation", Digits(l.rot[0]) + ", " + Digits(l.rot[1]) + ", " + Digits(l.rot[2])); text("zoom", Digits(l.zoom)); text("visible", e->visible ? "true" : "false"); if (!e->motion.empty()) text("animation", Quoted(e->motion) + ", " + Digits(e->left) + " ms left");
            if (e->kind == Element::Image) { text("image", Quoted(e->image)); text("material", Quoted(e->material)); } if (e->kind == Element::Text) { text("text", Quoted(e->text)); text("font", Quoted(e->font)); }
            if (e->model) { lua_pushlightuserdata(L, reinterpret_cast<void*>(size_t(e->model))); list.push(Show("model", "")); } if (e->parent) { m_ui->Push(e->parent); list.push(Show("parent", "")); }
        }
        else
        {
            const int top = lua_gettop(L); lua_rawgeti(L, LUA_REGISTRYINDEX, r.value); const Element* e = ElementAt(-1);
            if (e)
            {
                list.push(Json::object().set("name", "(on screen)").set("value", "place, color, picture").set("variablesReference", Add({ Ref::Look, 0, e->id, "" })));
                if (!e->children.empty()) list.push(Json::object().set("name", "(children)").set("value", std::to_string(e->children.size())).set("variablesReference", Add({ Ref::Children, 0, e->id, "" })));
                Fields(L, -1);
            }
            const int table = lua_gettop(L); struct Key { int type; double number; std::string name; int ref; }; std::vector<Key> keys;
            lua_pushnil(L);
            while (lua_next(L, table))
            {
                lua_pop(L, 1); Key k{ lua_type(L, -1), 0, "", LUA_NOREF }; if (k.type == LUA_TNUMBER) k.number = lua_tonumber(L, -1); else if (k.type == LUA_TSTRING) k.name = lua_tostring(L, -1);
                else { lua_pushvalue(L, -1); k.name = Describe(-1); k.ref = luaL_ref(L, LUA_REGISTRYINDEX); }
                keys.push_back(std::move(k)); if (keys.size() >= kMostInside) { lua_pop(L, 1); break; }
            }
            std::sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) { return a.type != b.type ? (a.type == LUA_TNUMBER) > (b.type == LUA_TNUMBER) || (a.type != LUA_TNUMBER && b.type != LUA_TNUMBER && a.type < b.type) : a.type == LUA_TNUMBER ? a.number < b.number : a.name < b.name; });
            for (const Key& k : keys)
            {
                if (k.type == LUA_TNUMBER) lua_pushnumber(L, k.number); else if (k.type == LUA_TSTRING) lua_pushlstring(L, k.name.data(), k.name.size()); else { lua_rawgeti(L, LUA_REGISTRYINDEX, k.ref); luaL_unref(L, LUA_REGISTRYINDEX, k.ref); }
                lua_rawget(L, table); const bool plain = k.type == LUA_TSTRING && Plain(k.name); const std::string in = "[" + (k.type == LUA_TNUMBER ? Digits(k.number) : k.type == LUA_TSTRING ? Quoted(k.name) : k.name) + "]";
                list.push(Show(plain ? k.name : in, r.path.empty() || (k.type != LUA_TNUMBER && k.type != LUA_TSTRING) ? "" : r.path == "_G" && plain ? k.name : r.path + (plain ? "." + k.name : in)));
            }
            if (lua_getmetatable(L, table)) { lua_pushstring(L, "__index"); lua_rawget(L, -2); if (lua_istable(L, -1) && !lua_rawequal(L, -1, table)) list.push(Show("(inherits)", "")); }
            lua_settop(L, top);
        }
        return done();
    }
    bool Debugger::Set(const Json& args, Json& body, std::string& error)
    {
        const int id = args.integer("variablesReference", 0) - first; if (!m_ui || id < 1 || size_t(id) > m_refs.size()) { error = "no longer there"; return false; }
        const Ref r = m_refs[size_t(id) - 1]; const std::string name = args.str("name"); if (!Evaluate(args.str("value"), r.kind == Ref::Locals || r.kind == Ref::Upvalues ? r.frame : m_frames.empty() ? -1 : 0, error)) return false;
        lua_State* const L = m_at; const Quiet quiet(*this); m_ui->L = L;
        if (r.kind == Ref::Locals || r.kind == Ref::Upvalues) { lua_pushvalue(L, -1); if (!Rename(r.frame, name, r.kind == Ref::Upvalues)) { lua_pop(L, 2); error = "this cannot be changed"; return false; } }
        else if (r.kind == Ref::Inside)
        {
            const int value = lua_gettop(L); lua_rawgeti(L, LUA_REGISTRYINDEX, r.value); if (ElementAt(-1)) Fields(L, -1); const int table = lua_gettop(L);
            if (name.size() > 2 && name[0] == '[' && name[1] != '"') lua_pushnumber(L, atof(name.c_str() + 1)); else if (name.size() > 4 && name[0] == '[') lua_pushlstring(L, name.data() + 2, name.size() - 4); else lua_pushstring(L, name.c_str());
            lua_pushvalue(L, -1); lua_rawget(L, table); if (lua_isnil(L, -1)) { lua_settop(L, value - 1); error = "this cannot be changed"; return false; } lua_pop(L, 1);
            lua_pushvalue(L, value); lua_rawset(L, table); lua_settop(L, value);
        }
        else if (r.kind == Ref::Model)
        {
            uint32_t to = 0; for (const uint32_t k : m_ui->m_models[size_t(r.value)].children) if (m_ui->m_models[k].name == name) to = k;
            if (!to || lua_type(L, -1) > LUA_TSTRING || lua_isnil(L, -1)) { lua_pop(L, 1); error = "a model holds a number, a text, true or false"; return false; }
            const Value v = m_ui->ToValue(-1); m_ui->SetModel(to, v);
        }
        else { lua_pop(L, 1); error = "this cannot be changed"; return false; }
        body = Show(name, ""); return true;
    }

    // ---- Expressions ----

    // Pushes what the name is in that function, false when it is neither a local nor an upvalue
    bool Debugger::Name(int frame, const std::string& name)
    {
        if (frame < 0 || size_t(frame) >= m_frames.size()) return false;
        lua_State* const L = m_at; lua_Debug ar{}; ar.i_ci = m_frames[size_t(frame)].call; int found = 0; const char* n;
        for (int i = 1; (n = lua_getlocal(L, &ar, i)) != nullptr; ++i) { if (name == n) found = i; lua_pop(L, 1); }
        if (found) { lua_getlocal(L, &ar, found); return true; }
        lua_getinfo(L, "f", &ar); for (int i = 1; (n = lua_getupvalue(L, -1, i)) != nullptr; ++i) { if (name == n) { lua_remove(L, -2); return true; } lua_pop(L, 1); }
        lua_pop(L, 1); return false;
    }
    // Takes the value from the stack when there is such a name. upvalues: 0 only locals, 1 only upvalues
    bool Debugger::Rename(int frame, const std::string& name, int upvalues)
    {
        if (frame < 0 || size_t(frame) >= m_frames.size()) return false;
        lua_State* const L = m_at; lua_Debug ar{}; ar.i_ci = m_frames[size_t(frame)].call; int found = 0; const char* n;
        if (upvalues != 1) for (int i = 1; (n = lua_getlocal(L, &ar, i)) != nullptr; ++i) { if (name == n && *n != '(') found = i; lua_pop(L, 1); }
        if (found) { lua_setlocal(L, &ar, found); return true; }
        if (upvalues == 0) return false;
        lua_getinfo(L, "f", &ar); for (int i = 1; (n = lua_getupvalue(L, -1, i)) != nullptr; ++i) { lua_pop(L, 1); if (name == n) { lua_insert(L, -2); lua_setupvalue(L, -2, i); lua_pop(L, 1); return true; } }
        lua_pop(L, 1); return false;
    }
    int Debugger::Read(lua_State* L)
    {
        Debugger& d = *static_cast<Debugger*>(lua_touserdata(L, lua_upvalueindex(1))); const int frame = int(lua_tointeger(L, lua_upvalueindex(2)));
        if (L == d.m_at && lua_type(L, 2) == LUA_TSTRING && d.Name(frame, lua_tostring(L, 2))) return 1;
        lua_pushvalue(L, 2); lua_gettable(L, LUA_GLOBALSINDEX); return 1;
    }
    int Debugger::Write(lua_State* L)
    {
        Debugger& d = *static_cast<Debugger*>(lua_touserdata(L, lua_upvalueindex(1))); const int frame = int(lua_tointeger(L, lua_upvalueindex(2)));
        lua_settop(L, 3); if (L == d.m_at && lua_type(L, 2) == LUA_TSTRING && d.Rename(frame, lua_tostring(L, 2))) return 0;
        lua_settable(L, LUA_GLOBALSINDEX); return 0;
    }
    bool Debugger::Evaluate(const std::string& text, int frame, std::string& error)
    {
        if (!m_ui) { error = "no HUD is running"; return false; }
        lua_State* const L = m_at; if (!lua_checkstack(L, 40)) { error = "Lua's stack is full"; return false; } if (text.empty() || text[0] == 0x1B) { error = "not an expression"; return false; }
        if (luaL_loadbuffer(L, ("return " + text).data(), text.size() + 7, "=debugger")) { lua_pop(L, 1); if (luaL_loadbuffer(L, text.data(), text.size(), "=debugger")) { error = lua_tostring(L, -1); lua_pop(L, 1); if (!error.compare(0, 9, "debugger:")) error.erase(0, error.find(": ") + 2); return false; } }
        lua_newtable(L); lua_newtable(L);
        lua_pushlightuserdata(L, this); lua_pushinteger(L, frame); lua_pushcclosure(L, Read, 2); lua_setfield(L, -2, "__index"); lua_pushlightuserdata(L, this); lua_pushinteger(L, frame); lua_pushcclosure(L, Write, 2); lua_setfield(L, -2, "__newindex");
        lua_setmetatable(L, -2); lua_setfenv(L, -2);
        const Quiet quiet(*this); if (!lua_pcall(L, 0, 1, 0)) return true;
        error = lua_tostring(L, -1) ? lua_tostring(L, -1) : "failed"; lua_pop(L, 1); if (!error.compare(0, 9, "debugger:")) error.erase(0, error.find(": ") + 2); return false;
    }

    // ---- Requests ----

    void Debugger::Say(const char* event, const Json& body)
    {
        if (!m_there) return; const std::string m = Json::object().set("seq", ++m_seq).set("type", "event").set("event", event).set("body", body).dump(); if (say) say(m); else if (m_wire) m_wire->Send(m);
    }
    Json Debugger::Answer(const Json& q)
    {
        const std::string c = q.str("command"); const Json none = Json::object(); const Json& args = q.get("arguments") ? *q.get("arguments") : none; Json body = Json::object(); std::string error; const bool held = m_held;
        if (c == "initialize")
        {
            m_there = true; for (const char* k : { "supportsConfigurationDoneRequest", "supportsConditionalBreakpoints", "supportsHitConditionalBreakpoints", "supportsLogPoints", "supportsEvaluateForHovers", "supportsSetVariable", "supportsExceptionInfoRequest" }) body.set(k, true);
            Json filters = Json::array(); filters.push(Json::object().set("filter", "own").set("label", "Script errors in the map's scripts").set("default", true)); filters.push(Json::object().set("filter", "all").set("label", "All script errors").set("default", false)); body.set("exceptionBreakpointFilters", filters);
        }
        else if (c == "attach" || c == "launch") {}
        else if (c == "setBreakpoints") body = Breaks(args);
        else if (c == "setExceptionBreakpoints") { m_errors = m_ownErrors = false; if (const Json* f = args.get("filters")) for (const Json& x : f->a) (x.s == "all" ? m_errors : m_ownErrors) = true; }
        else if (c == "configurationDone") { m_ready = true; Hook(); }
        else if (c == "threads") body.set("threads", m_ui ? Json::array().push(Json::object().set("id", first + 1).set("name", "HUD (Lua)")) : Json::array());
        else if (c == "stackTrace") body = Frames(args);
        else if (c == "scopes") body = Scopes(args);
        else if (c == "variables") body = Variables(args);
        else if (c == "source") { const Json* s = args.get("source"); const int id = (s ? s->integer("sourceReference", 0) : args.integer("sourceReference", 0)) - first; error = "not there"; for (const auto& f : m_files) if (f.second->id == id && f.second->moved) { body.set("content", f.second->text).set("mimeType", "text/x-lua"); error.clear(); } }
        else if (c == "setVariable") Set(args, body, error);
        else if (c == "evaluate")
        {
            const int f = args.integer("frameId", 0) - first - 1; const std::string text = args.str("expression");
            if (Evaluate(text, f >= 0 && size_t(f) < m_frames.size() ? f : -1, error)) { const std::string full = args.str("context") == "hover" || args.str("context") == "repl" ? Describe(-1, 8000) : ""; const Json s = Show("", text); body.set("result", full.empty() ? s.str("value") : full).set("type", s.str("type")).set("variablesReference", s.integer("variablesReference", 0)); }
        }
        else if (c == "exceptionInfo") body.set("exceptionId", "script error").set("description", m_lastError).set("breakMode", "always");
        else if (c == "pause") { if (!m_held) { m_step = Step::Any; m_entering = false; Hook(); } }
        else if (c == "continue" || c == "next" || c == "stepIn" || c == "stepOut")
        {
            if (!held) error = "the scripts are running"; else { body.set("allThreadsContinued", true); Go(c == "continue" ? Step::None : c == "next" ? Step::Over : c == "stepIn" ? Step::In : Step::Out); }
        }
        else if (c == "disconnect" || c == "terminate") { m_ready = m_errors = m_ownErrors = false; m_sources.clear(); Go(Step::None); }
        else error = "not supported: " + c;
        Json r = Json::object(); r.set("seq", ++m_seq).set("type", "response").set("request_seq", q.integer("seq", 0)).set("command", c).set("success", error.empty()); if (!error.empty()) r.set("message", error); return r.set("body", body);
    }
}
