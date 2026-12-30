// Runs a map's HUD without the game and saves a picture: hudtest <game folder> <map> <stock scripts> <module> <menu> [more stock scripts]
// Environment: HUD_GAME (t7), HUD_IMAGES, HUD_FONTS (folders, split at ;), HUD_STRINGS (KEY<tab>text), HUD_PNG, HUD_SIZE (1920x1080, always drawn as 16:9), HUD_LUA, HUD_FRAMES, HUD_ROUND, HUD_SET, HUD_TREE (files)
#include <sstream>
#include <fstream>
#include "../src/core/paint.h"
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <d3d11.h>
#include <wrl/client.h>
#include <cstdio>

// Folders of an environment variable, split at ;
static std::vector<std::wstring> Folders(const char* name)
{
    std::vector<std::wstring> out; std::stringstream in(getenv(name) ? getenv(name) : ""); std::string s; while (std::getline(in, s, ';')) if (!s.empty()) out.emplace_back(s.begin(), s.end()); return out;
}

static void Picture(codlui::Painter& painter, ID3D11Device* device, const std::vector<codlui::Item>& items, const std::wstring& to)
{
    using Microsoft::WRL::ComPtr; UINT w = 1920, h = 1080; if (getenv("HUD_SIZE")) sscanf(getenv("HUD_SIZE"), "%ux%u", &w, &h); ComPtr<ID3D11DeviceContext> c; device->GetImmediateContext(&c); ComPtr<ID3D11Texture2D> target, copy; ComPtr<ID3D11RenderTargetView> view;
    D3D11_TEXTURE2D_DESC d{}; d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_RENDER_TARGET; device->CreateTexture2D(&d, nullptr, &target);
    d.BindFlags = 0; d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; device->CreateTexture2D(&d, nullptr, &copy); device->CreateRenderTargetView(target.Get(), nullptr, &view);
    float grey[4] = { 0.16f, 0.17f, 0.19f, 1 }; if (const char* back = getenv("HUD_BACK")) sscanf(back, "%f %f %f", &grey[0], &grey[1], &grey[2]); c->ClearRenderTargetView(view.Get(), grey); c->OMSetRenderTargets(1, view.GetAddressOf(), nullptr); painter.Draw(c.Get(), items, 0, 0, float(w), float(h));
    c->CopyResource(copy.Get(), target.Get()); D3D11_MAPPED_SUBRESOURCE m; if (FAILED(c->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &m))) return;
    codlui::Bitmap b; b.w = int(w); b.h = int(h); b.rgba.resize(size_t(w) * h * 4); for (UINT y = 0; y < h; ++y) memcpy(&b.rgba[size_t(y) * w * 4], static_cast<char*>(m.pData) + size_t(y) * m.RowPitch, w * 4); c->Unmap(copy.Get(), 0);
    printf("picture: %s\n", codlui::SavePicture(to, b) ? "saved" : "FAILED");
}

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0); if (argc < 6) { printf("hudtest <BO3 root> <map> <stock lua folder> <module> <menu>\n"); return 2; }
    using Clock = std::chrono::steady_clock; const auto since = [](Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); };
    const codlui::Game* game = codlui::FindGame(getenv("HUD_GAME") ? getenv("HUD_GAME") : "t7"); if (!game) return 2; codlui::Ui ui(*game); const std::string root = argv[1]; ui.map = argv[2]; ui.settings["startround"] = 1; ui.roots = { root + "\\usermaps\\" + argv[2], root + "\\share\\raw" }; ui.stock = { argv[3] };
    for (int i = 6; i < argc; ++i) ui.stock.push_back(argv[i]);
    std::string error; auto t = Clock::now();
    if (getenv("HUD_SET")) { std::stringstream in(getenv("HUD_SET")); std::string w; while (in >> w) if (const size_t at = w.find('='); at != std::string::npos) ui.settings[w.substr(0, at)] = atof(w.c_str() + at + 1); }
    codlui::Painter painter(*game); painter.wait = true; if (getenv("HUD_SIZE")) if (const char* by = strchr(getenv("HUD_SIZE"), 'x')) painter.lines = float(atof(by + 1)); painter.map = argv[2]; painter.root = std::wstring(root.begin(), root.end()); painter.stockImages = Folders("HUD_IMAGES"); painter.stockFonts = Folders("HUD_FONTS");
    Microsoft::WRL::ComPtr<ID3D11Device> device; D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr);
    if (!device || !painter.Start(device.Get(), error)) { printf("painter: FAILED %s\n", error.c_str()); return 1; }
    ui.measure = [&](const std::string& font, const std::string& text, float height, float letters) { return painter.Measure(font, text, height, letters); }; ui.size = [&](const std::string& picture, float& w, float& h) { return painter.Size(picture, w, h); };
    std::map<std::string, std::string> words; { std::ifstream f(getenv("HUD_STRINGS") ? getenv("HUD_STRINGS") : ""); std::string line; while (std::getline(f, line)) { const size_t tab = line.find('\t'); if (tab != std::string::npos) words[line.substr(0, tab)] = line.substr(tab + 1); } }
    ui.localize = [&](const std::string& name) { const auto it = words.find(name); return it == words.end() ? name : it->second; };
    ui.print = [](const std::string& text) { printf("print: %s\n", text.c_str()); };
    const bool open = ui.Open(error); printf("library: %s %s, %.0f ms, %zu errors\n", open ? "open" : "FAILED", error.c_str(), since(t), ui.Errors().size()); if (!open) { for (const auto& e : ui.Errors()) printf("  %s\n", e.c_str()); for (const auto& m : ui.Missing()) printf(" %s", m.first.c_str()); printf("\n"); return 1; }
    std::string out;
    ui.Run("local s = 0; for i = 1, 5 do for j = 1, 3 do if j == 2 then goto basicblock_1: end s = s + j end end; return s .. ' ' .. (6 | 1) .. ' ' .. (1 << 3 & 12) .. ' ' .. tostring(5 & 4 ~= 0)", out); printf("language: %s (20 7 8 true)\n", out.c_str());
    t = Clock::now(); ui.Require(argv[4]); printf("map's HUD: %.0f ms, %zu errors\n", since(t), ui.Errors().size());
    t = Clock::now(); const bool shown = ui.Show(argv[5]); printf("menu %s: %s, %.0f ms, %zu elements\n", argv[5], shown ? "shown" : "FAILED", since(t), ui.Elements());
    // a player in round 1 with the start weapon. The weapon comes before the HUD is visible, as in the game
    ui.Set("currentWeapon.weaponName", std::string("MR6")); ui.Set("currentWeapon.viewmodelWeaponName", std::string("pistol_standard_zm")); ui.Set("currentWeapon.equippedWeaponReference", std::string("pistol_standard_zm")); ui.Set("currentWeapon.weapon", std::string("pistol_standard_zm"));
    ui.Set("currentWeapon.clipMaxAmmo", 8); ui.Set("currentWeapon.ammoInClip", 7); ui.Set("currentWeapon.ammoStock", 32); ui.Set("currentWeapon.ammoInDWClip", -1); ui.Set("currentWeapon.updateWeaponSelect", 1);
    ui.Run("for _, b in ipairs({ 'BIT_HUD_VISIBLE', 'BIT_WEAPON_HUD_VISIBLE' }) do Engine.SetModelValue(Engine.CreateModel(Engine.GetModelForController(0), 'UIVisibilityBit.' .. Enum.UIVisibilityBit[b]), 1) end", out);
    ui.Set("hudItems.playerSpawned", true); ui.Set("gameScore.roundsPlayed", 1 + (getenv("HUD_ROUND") ? atoi(getenv("HUD_ROUND")) : 1)); ui.Set("PlayerList.0.playerScore", 1340);
    if (getenv("HUD_LUA")) { ui.Run(getenv("HUD_LUA"), out); printf("lua: %s\n", out.c_str()); }
    t = Clock::now(); for (int i = 0; i < (getenv("HUD_FRAMES") ? atoi(getenv("HUD_FRAMES")) : 360); ++i) ui.Tick(16.7f); std::vector<codlui::Item> items; ui.Draw(items, game->height * 16 / 9);
    printf("2 s: %.0f ms, %zu things to draw\n", since(t), items.size());
    for (const auto& i : items) printf("  %-34s %7.1f %7.1f %6.1f x %-6.1f a %.2f%s\n", i.text.empty() ? i.image.c_str() : ("'" + i.text + "'").c_str(), (i.m[2] / i.m[8]), (i.m[5] / i.m[8]), i.w, i.h, i.rgba[3], i.of ? (" group " + std::to_string(i.of) + " " + i.effect).c_str() : i.effect.c_str());
    const std::string shot = getenv("HUD_PNG") ? getenv("HUD_PNG") : "hud.png";
    // HUD_STEPS "count x frames x ms": runs HUD_STEP with the global STEP, then the frames. HUD_FILM draws each step to <picture>_00.png and so on, with its tree
    if (const char* steps = getenv("HUD_STEPS"))
    {
        int count = 0, frames = 1; float ms = 16.7f; sscanf(steps, "%dx%dx%f", &count, &frames, &ms);
        for (int s = 0; s < count; ++s)
        {
            ui.Run("STEP = " + std::to_string(s), out); if (getenv("HUD_STEP")) { ui.Run(getenv("HUD_STEP"), out); if (!out.empty()) printf("step %d: %s\n", s, out.c_str()); }
            for (int f = 0; f < frames; ++f) ui.Tick(ms);
            if (getenv("HUD_FILM")) { char n[16]; snprintf(n, sizeof n, "_%02d.png", s); const std::string film = shot.substr(0, shot.size() - 4) + n; items.clear(); ui.Draw(items, game->height * 16 / 9); painter.time = ui.now / 1000; Picture(painter, device.Get(), items, std::wstring(film.begin(), film.end())); if (FILE* l = fopen((film.substr(0, film.size() - 4) + ".tree").c_str(), "w")) { fputs(ui.Tree().c_str(), l); for (const auto& i : items) fprintf(l, "item %s %s %s a %.3f rgb %.2f %.2f %.2f at %.1f %.1f %.1f x %.1f of %d into %d\n", i.text.c_str(), i.image.c_str(), i.effect.c_str(), i.rgba[3], i.rgba[0], i.rgba[1], i.rgba[2], i.m[2], i.m[5], i.w, i.h, i.of, i.into); fclose(l); } }
        }
        items.clear(); ui.Draw(items, game->height * 16 / 9);
    }
    t = Clock::now(); painter.time = ui.now / 1000; Picture(painter, device.Get(), items, std::wstring(shot.begin(), shot.end())); printf("drawn in %.0f ms, %zu textures, no picture for:", since(t), painter.Textures()); for (const auto& u : painter.Unknown()) printf(" %s", u.c_str()); printf("\n");
    for (const auto& f : painter.Fonts()) printf("font %s <- %s\n", f.first.c_str(), f.second.c_str());
    printf("%zu errors\n", ui.Errors().size()); size_t n = 0; for (const auto& e : ui.Errors()) if (n++ < (getenv("HUD_ERRORS") ? 200u : 25u)) printf("  %.600s\n", e.c_str());
    if (getenv("HUD_TREE")) if (FILE* f = fopen(getenv("HUD_TREE"), "w")) { fputs(ui.Tree().c_str(), f); fclose(f); }
    printf("missing:"); for (const auto& m : ui.Missing()) printf(" %s:%d", m.first.c_str(), m.second); printf("\n"); return 0;
}
