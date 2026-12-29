// The C interface. No exception leaves it.
#include "../include/codlui.h"
#include "core/paint.h"
#include "core/text.h"
#include <exception>

using namespace codlui;

struct CodLui
{
    Ui ui; Painter painter; bool draws = false, started = false; std::string error, result; std::vector<Item> items;
    explicit CodLui(const Game& game) : ui(game), painter(game) {}
};

namespace
{
    template <class F> int Safe(CodLui* c, F f)
    {
        if (!c) return 0;
        try { return f() ? 1 : 0; }
        catch (const std::exception& e) { try { c->error = e.what(); } catch (...) {} }
        catch (...) { try { c->error = "unknown error"; } catch (...) {} }
        return 0;
    }
    std::string Text(const char* s) { return s ? s : ""; }
}

extern "C"
{
    int codlui_version(void) { return CODLUI_VERSION; }
    const char* codlui_game(int index) { return index == 0 ? T7().name : nullptr; }

    CodLui* codlui_create(const char* game, const char* map)
    {
        try { const Game* g = FindGame(Text(game)); if (!g) return nullptr; auto c = std::make_unique<CodLui>(*g); c->ui.map = c->painter.map = Text(map); return c.release(); }
        catch (...) { return nullptr; }
    }
    void codlui_destroy(CodLui* c) { delete c; }

    void codlui_add_folder(CodLui* c, int kind, const char* path)
    {
        Safe(c, [&]
        {
            const std::string p = Text(path); if (p.empty()) return false;
            switch (kind)
            {
            case CODLUI_ROOT: c->painter.root = Wide(p); break;
            case CODLUI_SCRIPTS: c->ui.roots.push_back(p); break;
            case CODLUI_STOCK_SCRIPTS: c->ui.stock.push_back(p); break;
            case CODLUI_IMAGES: c->painter.stockImages.push_back(Wide(p)); break;
            case CODLUI_FONTS: c->painter.stockFonts.push_back(Wide(p)); break;
            default: return false;
            }
            return true;
        });
    }
    void codlui_setting(CodLui* c, const char* name, double value) { Safe(c, [&] { c->ui.settings[Lower(Text(name))] = value; return true; }); }
    void codlui_callbacks(CodLui* c, CodLuiLocalize localize, CodLuiPrint print, void* user)
    {
        Safe(c, [&]
        {
            c->ui.localize = nullptr; c->ui.print = nullptr;
            if (localize) c->ui.localize = [=](const std::string& name) { const char* t = localize(user, name.c_str()); return t ? std::string(t) : name; };
            if (print) c->ui.print = [=](const std::string& text) { print(user, text.c_str()); };
            return true;
        });
    }
    void codlui_wait_for_pictures(CodLui* c, int wait) { if (c) c->painter.wait = wait != 0; }

    int codlui_start(CodLui* c, ID3D11Device* device)
    {
        return Safe(c, [&]
        {
            if (c->started) { c->error = "already started"; return false; } c->started = true;
            if (device && !c->painter.Start(device, c->error)) return false; c->draws = device != nullptr;
            if (c->draws) c->ui.measure = [c](const std::string& font, const std::string& text, float height, float letters) { return c->painter.Measure(font, text, height, letters); };
            if (c->draws) c->ui.size = [c](const std::string& picture, float& w, float& h) { return c->painter.Size(picture, w, h); };
            return c->ui.Open(c->error);
        });
    }
    int codlui_require(CodLui* c, const char* module) { return Safe(c, [&] { const size_t had = c->ui.Errors().size(); if (c->ui.Require(Text(module)) && c->ui.Errors().size() == had) return true; if (c->ui.Errors().size() > had) c->error = c->ui.Errors()[had]; return false; }); }
    int codlui_show(CodLui* c, const char* menu)
    {
        return Safe(c, [&]
        {
            const std::string name = Text(menu); if (!c->ui.Has(name)) { c->error = "no script made the menu " + name; return false; }
            if (c->ui.Show(name)) return true; c->error = c->ui.Errors().empty() ? "the menu failed" : c->ui.Errors().back(); return false;
        });
    }

    void codlui_set_number(CodLui* c, const char* path, double v) { Safe(c, [&] { c->ui.Set(Text(path), v); return true; }); }
    void codlui_set_text(CodLui* c, const char* path, const char* v) { Safe(c, [&] { c->ui.Set(Text(path), Text(v)); return true; }); }
    void codlui_set_bool(CodLui* c, const char* path, int v) { Safe(c, [&] { c->ui.Set(Text(path), v != 0); return true; }); }

    int codlui_run(CodLui* c, const char* code, const char** result)
    {
        const int ok = Safe(c, [&] { const bool r = c->ui.Run(Text(code), c->result); if (!r) c->error = c->result; return r; });
        if (result) *result = c ? c->result.c_str() : ""; return ok;
    }
    void codlui_tick(CodLui* c, float ms) { Safe(c, [&] { c->ui.Tick(ms); return true; }); }
    void codlui_draw(CodLui* c, ID3D11DeviceContext* context, float x, float y, float width, float height)
    {
        Safe(c, [&]
        {
            if (!c->draws || !context || width <= 0 || height <= 0) return false;
            c->items.clear(); c->ui.Draw(c->items, c->painter.game.height * width / height); c->painter.time = c->ui.now / 1000; c->painter.Draw(context, c->items, x, y, width, height); return true;
        });
    }

    const char* codlui_error(CodLui* c) { return c ? c->error.c_str() : "no handle"; }
    int codlui_script_errors(CodLui* c) { return c ? int(c->ui.Errors().size()) : 0; }
    const char* codlui_script_error(CodLui* c, int i) { return c && i >= 0 && i < int(c->ui.Errors().size()) ? c->ui.Errors()[size_t(i)].c_str() : ""; }
    int codlui_elements(CodLui* c) { return c ? int(c->ui.Elements()) : 0; }
}
