// Black Ops Cold War's scripts, as Lua text with the hashes left in. Facts: docs/t9.md.
#include "../t8/t8.h"
#include "../../core/ui.h"
#include <cstring>
#include <fstream>
#include <algorithm>
#include <map>
#include <mutex>
#include <vector>

namespace codlui
{
    namespace
    {
        std::string Prelude() { static const char kText[] =
#include "prelude.inl"
            ; return t8::Prelude() + "\n" + kText; }

        bool Never(const std::string&) { return false; }
        bool FromCompiled(const std::string&, std::string&, std::string& why) { why = "LuaJIT scripts are not read"; return false; }
        const char* Cell(const std::string&, const std::string&) { return nullptr; }

        bool Word(const std::string& s)
        {
            static const char* const kOwn[] = { "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while" };
            if (s.empty() || isdigit(static_cast<unsigned char>(s[0]))) return false; for (const char c : s) if (!isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
            for (const char* w : kOwn) if (s == w) return false; return true;
        }

        // Every x64_ hash becomes its name when that is known and a word, fields and values alike. The first line tells which texts were hashes
        void Mend(std::string& text)
        {
            std::string out, name, texts; out.reserve(text.size()); size_t from = text.compare(0, 3, "\xEF\xBB\xBF") ? 0 : 3;
            for (size_t at; (at = text.find("x64_", from)) != std::string::npos;)
            {
                size_t end = at + 4; while (end < text.size() && isxdigit(static_cast<unsigned char>(text[end]))) ++end;
                out.append(text, from, at - from); if (end - at == 20 && t8::Known(strtoull(text.c_str() + at + 4, nullptr, 16), name) && Word(name)) { if (at && text[at - 1] == '"') texts += name + " "; out += name; } else out.append(text, at, end - at); from = end;
            }
            out.append(text, from, std::string::npos);
            for (size_t at = 0; (at = out.find("type(", at)) != std::string::npos; at += 7) if (!at || !(isalnum(static_cast<unsigned char>(out[at - 1])) || strchr("_.:", out[at - 1]))) out.insert(at, "__");
            text = texts.empty() ? out : "__hashes[[" + texts + "]] " + out;
        }

        std::map<uint32_t, Icon> g_icons; std::mutex g_lock;
        struct Tables { std::string text; std::map<uint64_t, size_t> at; } g_bundles, g_objectives, g_lists;

        // `bundles.txt`, `objectives.txt` and `lists.txt` beside the scripts: a hash, a tab, a Lua table. Read once
        void ReadTables(const std::string& file, Tables& t)
        {
            std::lock_guard<std::mutex> hold(g_lock); if (!t.text.empty()) return;
            std::ifstream in(file, std::ios::binary); if (!in) return;
            in.seekg(0, std::ios::end); t.text.resize(size_t(in.tellg())); in.seekg(0); in.read(t.text.data(), std::streamsize(t.text.size()));
            for (size_t at = 0; at + 21 < t.text.size(); ++at) { t.at.emplace(strtoull(t.text.c_str() + at + 4, nullptr, 16), at + 21); if ((at = t.text.find('\n', at)) == std::string::npos) break; }
        }

        // A script bundle by its name, an objective by `objective:` and its name, the names in a list of bundles by `list:` and its name, `hash:` joins a hash and a text as the game does
        bool Data(const std::string& asked, std::string& lua)
        {
            if (!asked.compare(0, 9, "hash:x64_") && asked.size() > 25)
            {
                uint64_t h = strtoull(asked.substr(9, 16).c_str(), nullptr, 16); for (size_t i = 25; i < asked.size(); ++i) h = (h ^ uint64_t(tolower(static_cast<unsigned char>(asked[i])))) * 0x100000001B3ull;
                char name[24]; snprintf(name, sizeof name, "x64_%016llX", static_cast<unsigned long long>(h & ~(1ull << 63))); lua = "return \"" + std::string(name) + "\""; Mend(lua); return true;
            }
            if (!asked.compare(0, 5, "name:")) { lua = "return \"" + t8::Hashed(asked.substr(5)) + "\""; Mend(lua); return true; }   // a text's hash, spelled the way the scripts spell it
            const bool objective = !asked.compare(0, 10, "objective:"), list = !asked.compare(0, 5, "list:"); const std::string name = asked.substr(objective ? 10 : list ? 5 : 0);
            const std::string key = name.compare(0, 4, "x64_") ? t8::Hashed(name) : name; const Tables& t = objective ? g_objectives : list ? g_lists : g_bundles;
            {
                std::lock_guard<std::mutex> hold(g_lock); const auto it = t.at.find(strtoull(key.c_str() + 4, nullptr, 16)); if (it == t.at.end()) return false;
                lua = "return " + t.text.substr(it->second, t.text.find('\n', it->second) - it->second);
            }
            Mend(lua); return true;
        }

        // `icons.csv` beside the scripts: hash of a name, picture, width, height
        void ReadIcons(const std::string& folder)
        {
            std::ifstream in(folder + "\\icons.csv"); std::string line; std::lock_guard<std::mutex> hold(g_lock);
            while (std::getline(in, line)) { unsigned hash = 0; unsigned long long picture = 0; Icon i; if (sscanf(line.c_str(), "%x,%llx,%f,%f", &hash, &picture, &i.wide, &i.high) != 4) continue; char name[24]; snprintf(name, sizeof name, "x64_%016llX", picture); i.picture = name; g_icons[hash] = i; }
        }

        // `BUTTON_ZM_ESSENCE` is listed as `zmessence`, `mouseButtonLeft` as it is
        bool IconOf(const std::string& name, Icon& out)
        {
            // a letter as on the game's own key widget, the box measured beside a text of 22
            if (name.empty()) { out = { "x64_4A84F2FE9CA1A9A3", 21 / 22.0f, 21 / 22.0f, "maxima_med", 18 / 22.0f }; return true; }
            const auto find = [&](const std::string& n) { uint32_t h = 5381; for (const char c : n) h = h * 33 + uint32_t(tolower(static_cast<unsigned char>(c))); const auto it = g_icons.find(h); if (it == g_icons.end()) return false; out = it->second; return true; };
            std::string brief = name.compare(0, 7, "BUTTON_") ? name : name.substr(7); brief.erase(std::remove(brief.begin(), brief.end(), '_'), brief.end());
            std::lock_guard<std::mutex> hold(g_lock); if (find(name) || find(brief)) return true;
            return !brief.compare(0, 5, "MOUSE") && find("mousebutton" + brief.substr(5));   // the last one is assumed
        }

        // The minimap is drawn by the engine, these are our own for it
        Material Shaded(const std::string& name) { static const Material map{ "codlui_map", 38, Over }, icon{ "codlui_icon", 39, Over }, sweep{ "codlui_sweep", 40, Over }; return name == map.name ? map : name == icon.name ? icon : name == sweep.name ? sweep : t8::Shaded(name); }

        // Half their descent, measured on a screenshot at four sizes
        const char* const kOthers[] = { "notosanscjk_regular", nullptr };   // Chinese, Japanese and Korean letters
        float Drop(const std::string& font) { return font.compare(0, 6, "maxima") ? 0 : 0.1435f; }

        // `models.csv` beside the scripts: a definition, its root and path, then kind:name:definition for each field
        void ReadModels(Ui& u, const std::string& folder)
        {
            std::ifstream in(folder + "\\models.csv"); std::string line, code, out, name;
            const auto text = [&](const std::string& hex) { const uint64_t h = strtoull(hex.c_str(), nullptr, 16); return "'" + (!h ? "" : t8::Known(h, name) && name.find_first_of("'\\\n") == std::string::npos ? name : "x64_" + hex) + "'"; };
            while (std::getline(in, line))
            {
                std::vector<std::string> cell(1); for (const char c : line) if (c == ',') cell.emplace_back(); else if (c != '\r') cell.back() += c;
                if (cell.size() < 5) continue;
                code += "__models[" + text(cell[0]) + "]={root='" + cell[1] + "',path=" + text(cell[3]);
                for (size_t i = 4; i < cell.size(); ++i) if (cell[i].size() >= 19) code += ",{'" + cell[i].substr(0, 1) + "'," + text(cell[i].substr(2, 16)) + "," + text(cell[i].substr(19)) + "}";
                code += "} ";
            }
            if (!code.empty()) u.Run(code, out);
        }

        // `fields.csv` beside the scripts: a field, then b, s or n
        void ReadFields(Ui& u, const std::string& folder)
        {
            std::ifstream in(folder + "\\fields.csv"); std::string line, code, out;
            while (std::getline(in, line)) { const size_t comma = line.find(','); if (comma != std::string::npos && Word(line.substr(0, comma)) && comma + 1 < line.size()) code += "__fields." + line.substr(0, comma) + "='" + line[comma + 1] + "' "; }
            if (!code.empty()) u.Run(code, out);
        }

        const char* const kModels[] = { "hudItems", "currentWeapon", "UIVisibilityBit", "ButtonBits", "KeyPressBits", "BindingBits", "LastInput", "PlayerSettingsUpdate", "gameScore", "PlayerList", "Clients", "scriptNotify", "zmhud", "zmInventory", "playerAbilities", "profile", "predictedClientModel", "clientModel", "heldWeapons", "luielement", nullptr };
        const char* const kKeys[] = { "smoke", "Q", "frag", "E", "weapoffhandspecial", "X", "scorestreak_zm", "4", "scorestreak1", "3", "scorestreak2", "4", "scorestreak3", "5", "attack", "^BmouseButtonLeft^", "speed_throw", "^BmouseButtonRight^", nullptr };
        const char* const kZero[] = { "zmInventory", "zmhud", "luielement", nullptr };
        const char* const kGlobals[] = { "hudItems", "ZMHudGlobal", "demo", "storageGlobalRoot", "clientInfo", "Clients", "scoreboard", "PlayerList", "GametypeSettings", "socialRoot", nullptr };

        bool Start(Ui& u, std::string& error)
        {
            for (const std::string& folder : u.stock) t8::ReadNames(folder); t8::AddNames(kModels); t8::AddNames(kGlobals);
            for (const std::string& folder : u.stock) { t8::ReadItems(u, folder); t8::ReadWeapons(u, folder); ReadFields(u, folder); ReadModels(u, folder); ReadIcons(folder); ReadTables(folder + "\\bundles.txt", g_bundles); ReadTables(folder + "\\objectives.txt", g_objectives); ReadTables(folder + "\\lists.txt", g_lists); }
            std::string out, code; for (int n = 0; n < 100; ++n) code += "__numbers['" + t8::Hashed(std::to_string(n)) + "']='" + std::to_string(n) + "' "; u.Run(code, out);
            const auto need = [&](const char* path) { u.Require("x64:" + t8::Hashed(path).substr(4)); };
            need("ui/base"); if (!u.Run("return type(LUI)", out) || out != "table") { error = "the game's LUI scripts are not there"; return false; }
            u.Run("DisableGlobals = function() end", out);
            // the mode decides which HUD parts get loaded. The wz_ maps are Outbreak, which is zombies
            if (!u.Run("local m = string.sub(__dvar('ui_mapname') or '', 1, 3); CoD.SetupMode({ controller = 0, abbreviation = m == 'mp_' and 'MP' or m == 'cp_' and 'CP' or 'ZM' })", out)) { error = out; return false; }
            need("ui/main"); u.Run("HUD_DelayLoadMenus()", out);
            u.Run("rawset(LobbyData, 'GetCurrentMenuTarget', function() return __target end)", out);
            if (!u.Run("local r = LUI.UIRoot.new('UIRootFull', 0); r:setRoot(); r:setLeftRight(0, 1, 0, 0); r:setTopBottom(0, 1, 0, 0); LUI.roots.UIRoot0 = r", out)) { error = out; return false; }
            return true;
        }
    }

    const Game& T9()
    {
        static const Game game = { "t9", "Call of Duty: Black Ops Cold War", kModels, kZero, Prelude, "", Never, FromCompiled, Mend, Start, t8::Zombies, Cell, Shaded, t8::OpenPictures, t8::FontFiles, "", "", t8::File, kGlobals, 1080, kKeys, t8::Hashed, "__opened(m)", 0, false, "interrupted_", IconOf, Drop, 0, true, Data, kOthers };
        return game;
    }
}
