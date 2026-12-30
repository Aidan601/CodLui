// Black Ops III's pictures, fonts and UI materials. Facts: docs/runtime.md "Pictures and text", docs/t7.md "Materials".
#include "t7.h"
#include "../../core/paint.h"
#include "../../core/text.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>
#include <set>

namespace codlui::t7
{
    namespace
    {
        // Picture names of the asset files, through the mod tools' own sqlite, read only
        struct Gdt
        {
            void* db = nullptr; void* query = nullptr; void* material = nullptr; bool tried = false;
            int (*bind)(void*, int, const char*, int, void (*)(void*)) = nullptr; int (*step)(void*) = nullptr; int (*reset)(void*) = nullptr; const unsigned char* (*column)(void*, int) = nullptr;
            int (*finalize)(void*) = nullptr; int (*close)(void*) = nullptr;
            void Open(const std::wstring& root)
            {
                tried = true; HMODULE dll = GetModuleHandleW(L"sqlite64r.dll"); if (!dll) dll = LoadLibraryW((root + L"\\bin\\sqlite64r.dll").c_str()); if (!dll) return;
                int (*open)(const char*, void**, int, const char*) = nullptr; int (*prepare)(void*, const char*, int, void**, const char**) = nullptr;
                const auto get = [&](auto& fn, const char* name) { fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(GetProcAddress(dll, name)); return fn != nullptr; };
                if (!get(open, "sqlite3_open_v2") || !get(prepare, "sqlite3_prepare_v2") || !get(bind, "sqlite3_bind_text") || !get(step, "sqlite3_step") || !get(reset, "sqlite3_reset") || !get(column, "sqlite3_column_text") ||
                    !get(finalize, "sqlite3_finalize") || !get(close, "sqlite3_close")) return;
                char path[1024] = {}; WideCharToMultiByte(CP_UTF8, 0, (root + L"\\gdtdb\\gdt.db").c_str(), -1, path, sizeof path, nullptr, nullptr);
                if (open(path, &db, 1, nullptr) || prepare(db, "SELECT baseImage FROM image WHERE _name=?1 COLLATE NOCASE LIMIT 1", -1, &query, nullptr)) { query = nullptr; return; }
                if (prepare(db, "SELECT colorMap FROM material WHERE _name=?1 COLLATE NOCASE LIMIT 1", -1, &material, nullptr)) material = nullptr;
            }
            std::string Find(const std::string& name) { return Ask(query, name); }
            std::string ImageOf(const std::string& name) { return Ask(material, name); }
            std::string Ask(void* query, const std::string& name)
            {
                if (!query) return ""; reset(query);
                if (bind(query, 1, name.c_str(), -1, reinterpret_cast<void (*)(void*)>(-1)) || step(query) != 100) return "";
                const unsigned char* t = column(query, 0); std::string s = t ? reinterpret_cast<const char*>(t) : ""; reset(query); return s;
            }
            ~Gdt() { if (query) finalize(query); if (material) finalize(material); if (db && close) close(db); }
        };

        // The game's UI materials by name. Facts: docs/t7.md "Materials"
        const Material kMaterials[] = { { "codlui_compass_add", 41, Add }, { "codlui_compass", 41, Over }, { "codlui_pulse", 42, Over }, { "codlui_strip", 43, Over }, { "uie_smoke", 44, Over },
            { "uie_wipe_delta", 7, Add }, { "uie_wipe_normal", 1, Over }, { "uie_wipe", 1, Add }, { "uie_clock_add", 2, Add }, { "uie_clock_multiply", 2, Times }, { "uie_clock", 2, Over },
            { "uie_flipbook_add", 3, Add }, { "uie_flipbook_animated", 10, Over }, { "uie_flipbook", 3, Over }, { "uie_tile_scroll_animated", 9, Add }, { "uie_tile_scroll_normal", 4, Over }, { "uie_tile_scroll", 4, Add },
            { "uie_feather_edges", 5, Over }, { "uie_feather_add", 17, Add }, { "uie_feather_multiply", 17, Times }, { "uie_feather_blend", 17, Over }, { "uie_aberration_no_blur", 6, Add }, { "uie_aberration_cheap_blur", 13, Add }, { "uie_aberration", 14, Add },
            { "uie_nineslice_add", 11, Add }, { "uie_nineslice", 11, Over }, { "uie_saturation_normal", 12, Over }, { "uie_scene_blur_pass_1_nineslice", 8, Replace }, { "uie_scene_blur_pass_1", 15, Replace }, { "uie_scene_blur_pass_2", 16, Over },
            { "uie_angled_wipe_add", 18, Add }, { "uie_angled_wipe_multiply", 18, Times }, { "uie_angled_wipe", 18, Over }, { "uie_gradient", 19, Add }, { "uie_scanlines_add", 0, Add }, { "ui_add", 0, Add }, { "2d_add", 0, Add }, { "ui_multiplyinverse", 0, Less }, { "ui_multiply", 0, Times } };

        struct Reader : Pictures
        {
            std::wstring root; std::vector<std::wstring> folders; Gdt gdt;
            bool Read(const std::string& name, Bitmap& b) override
            {
                if (!gdt.tried) gdt.Open(root);
                bool have = false;
                const auto load = [&](const std::string& image)
                {
                    const std::string file = gdt.Find(image); if (!file.empty()) have = LoadPicture(root + L"\\" + Wide(file), b);
                    for (const std::wstring& folder : folders) for (const std::string& n : { image, "i_" + image }) if (!have) have = LoadPicture(folder + L"\\" + Wide(n) + L".png", b);
                };
                load(name);
                if (!have) { const std::string image = gdt.ImageOf(name); if (!image.empty()) load(Lower(image)); }
                // stock materials whose image has another name
                static const std::map<std::string, std::string> kStock = { { "specialty_giant_doublepoints_zombies", "specialty_giant_2x_zombies" }, { "specialty_giant_instakill_zombies", "specialty_giant_killjoy_zombies" },
                    { "specialty_doublepoints_zombies", "specialty_2x_zombies" }, { "hud_horizontal_compass_minimap_t7", "t7_hud_compass" } };
                if (!have) { const auto s = kStock.find(name); if (s != kStock.end()) load(s->second); }
                if (!have && name.compare(0, 12, "compass_map_") == 0) load(name + "_t7");
                return have;
            }
        };

        // The fonts a map's zone file lists
        std::set<std::string> Listed(const Painter& own)
        {
            std::set<std::string> listed; if (own.map.empty()) return listed;
            std::ifstream in(own.root + L"\\usermaps\\" + Wide(own.map) + L"\\zone_source\\" + Wide(own.map) + L".zone"); std::string line;
            while (std::getline(in, line)) { line = Lower(line); const size_t b = line.find_first_not_of(" \t"); if (b == std::string::npos || line.compare(b, 4, "ttf,")) continue; line = line.substr(b + 4); line.erase((std::min)(line.size(), line.find_first_of(" \t\r/", line.find('.')))); std::replace(line.begin(), line.end(), '\\', '/'); listed.insert(line); }
            return listed;
        }
    }

    Material Shaded(const std::string& name)
    {
        if (name.find("font_cached_glow") != std::string::npos) return { "", 22, Over };
        if (!name.empty()) for (const Material& m : kMaterials) if (_strnicmp(name.c_str(), m.name, strlen(m.name)) == 0) return m;
        return { "", 0, Over };
    }

    std::unique_ptr<Pictures> OpenPictures(const std::wstring& root, const std::vector<std::wstring>& folders) { auto r = std::make_unique<Reader>(); r->root = root; r->folders = folders; return r; }

    // A font the map's zone lists, the game's, then any file of that name
    std::vector<std::wstring> FontFiles(const Painter& own, const std::string& name)
    {
        const std::wstring file = Wide(name), leaf = file.substr(file.find_last_of(L"/\\") + 1), at = L"\\" + (name.find('/') == std::string::npos ? L"fonts\\" + file : file);
        const std::wstring shared = own.root + L"\\share\\raw" + at, usermap = own.root + L"\\usermaps\\" + Wide(own.map) + at;
        std::vector<std::wstring> tries; if (Listed(own).count(name)) tries = { usermap, shared };
        for (const std::wstring& f : own.stockFonts) tries.push_back(f + L"\\" + leaf);
        tries.push_back(usermap); tries.push_back(shared); return tries;
    }
}
