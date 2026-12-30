// Black Ops III's scripts: what its engine gives them, the order they load in, repairs of the decompiled ones. Facts: docs/t7.md.
#include "t7.h"
#include "../../core/ui.h"
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>

namespace codlui
{
    namespace
    {
        // What the engine creates itself, scripts only look these up
        const char* const kZero[] = { "zmInventory", nullptr };
        const char* const kEngineModels[] = { "hudItems", "currentWeapon", "currentPrimaryOffhand", "currentSecondaryOffhand", "currentHeroWeapon", "UIVisibilityBit", "gameScore",
            "PlayerList", "scriptNotify", "deadSpectator", "zmhud", "zmInventory", "ZMInventory", "bgb_current", "bgb_display", "bgb_timer", "bgb_activations_remaining", "bgb_invalid_use",
            "bgb_one_shot_use", "demo", "interactivePrompt", "vehicle", "factions", "displayTop3Players", "scoreboard", "scoreboardInfo", "updateScoreboard", "luielement", "waypoints", "AmmoWidget", "playerConnected", "playerDisconnected", "hudItems", "playerAbilities", "worldSpaceIndicators", "profile", "fastRestart", nullptr };

        bool Zombies(const std::string& map) { return map.compare(0, 3, "zm_") == 0; }

        // the rank tables are not in the tools
        const char* Cell(const std::string& map, const std::string& key)
        {
            if (key != "maxrank") return nullptr; const std::string kind = map.substr(0, 3); return kind == "mp_" ? "54" : kind == "cp_" ? "19" : "34";
        }

        std::string g_goals; std::mutex g_lock;

        // JSON as a Lua table
        std::string Table(const std::string& json)
        {
            std::string lua;
            for (size_t i = 0; i < json.size(); ++i)
            {
                const char c = json[i];
                if (c == '"')
                {
                    size_t e = i + 1; while (e < json.size() && json[e] != '"') e += json[e] == '\\' ? 2 : 1;
                    const std::string text = json.substr(i, e + 1 - i); size_t n = e + 1; while (n < json.size() && isspace(static_cast<unsigned char>(json[n]))) ++n;
                    const bool key = n < json.size() && json[n] == ':'; lua += key ? "[" + text + "]=" : text; i = key ? n : e; continue;
                }
                if (!json.compare(i, 4, "null")) { lua += "nil"; i += 3; } else lua += c == '[' ? '{' : c == ']' ? '}' : c;
            }
            return lua;
        }

        // The goals of a mode are in `gamedata/tables/mp/mp_objectives.json`, a map's own in `common/objectives.json`
        void ReadGoals(const Ui& u)
        {
            const std::string kind = u.map.substr(0, 3) == "mp_" ? "mp" : u.map.substr(0, 3) == "cp_" ? "cp" : "zm"; std::lock_guard<std::mutex> hold(g_lock); g_goals.clear();
            for (const auto* folders : { &u.roots, &u.stock }) for (const std::string& folder : *folders) for (const std::string& name : { kind + "\\" + kind + "_objectives", std::string("common\\objectives") })
            {
                std::ifstream in(folder + "\\gamedata\\tables\\" + name + ".json", std::ios::binary); if (!in) continue;
                std::stringstream all; all << in.rdbuf(); g_goals = "return " + Table(all.str()); return;
            }
        }

        bool Data(const std::string& name, std::string& lua) { std::lock_guard<std::mutex> hold(g_lock); if (name != "objectives" || g_goals.empty()) return false; lua = g_goals; return true; }

        bool Start(Ui& u, std::string& error)
        {
            ReadGoals(u);
            std::string out; u.Require("ui.LUI.lui"); if (!u.Run("return type(LUI)", out) || out != "table") { error = "the game's LUI scripts are not there"; return false; }
            // decompiled scripts write to names that were locals
            u.Run("DisableGlobals = function() end", out); u.Require("ui.uieditor.colorsets"); u.Require("ui.uieditor.soundsets"); u.Require("ui.T6.CoDBase"); u.Require("lua.Shared.LuaUtils"); u.Require("ui.uieditor.conditions"); if (!u.Run("CoD.SetupMode({ controller = 0, abbreviation = 'ZM' })", out)) { error = out; return false; }
            for (const char* m : { "ui.uieditor.datasources", "ui.T6.CoDMenu", "ui.uieditor.actions", "ui.uieditor.modifyFunctions", "ui.uieditor.menus.Core_UI_require", "ui_mp.T6.hud",
                "ui.uieditor.menus.hud.HUD_ZM_require", "ui.uieditor.menus.hud.zm_patch_require", "ui.uieditor.widgets.HUD.ZM_AmmoWidget.ZmAmmo_DpadAmmoNumbers" }) u.Require(m);
            // needs the zombies base, which other maps do not load
            if (Zombies(u.map)) u.Require("ui.uieditor.menus.hud.T7Hud_zm_factory");
            if (!u.Run("local r = LUI.UIRoot.new('UIRootFull'); r:setLeftRight(true, true, 0, 0); r:setTopBottom(true, true, 0, 0); LUI.roots.UIRoot0 = r", out)) { error = out; return false; }
            return true;
        }

        // Puts back what the decompiler lost, line numbers stay. Facts: docs/t7-scripts.md "Damage in the stock scripts".
        void Mend(std::string& text)
        {
            std::vector<std::string> lines; std::string line; std::istringstream in(text);
            while (std::getline(in, line)) { if (!line.empty() && line.back() == '\r') line.pop_back(); lines.push_back(line); }
            auto blank = [&](size_t i) { return lines[i].find_first_not_of(" \t") == std::string::npos; };
            auto depth = [&](size_t i) { return lines[i].find_first_not_of('\t'); };
            auto starts = [](const std::string& s, const std::string& with) { return s.compare(0, with.size(), with) == 0; };
            // a local named after a model path such as `0.zombieWearableIcon` begins with a digit
            for (std::string& s : lines)
            {
                char quote = 0;
                for (size_t i = 0; i < s.size(); ++i)
                {
                    const char c = s[i]; if (quote) { if (c == '\\') ++i; else if (c == quote) quote = 0; continue; }
                    if (c == '"' || c == '\'') { quote = c; continue; } if (c == '-' && i + 1 < s.size() && s[i + 1] == '-') break;
                    if (!isalnum(static_cast<unsigned char>(c)) && c != '_') continue;
                    size_t e = i; while (e < s.size() && (isalnum(static_cast<unsigned char>(s[e])) || s[e] == '_')) ++e;
                    size_t n = i; while (n < e && isdigit(static_cast<unsigned char>(s[n]))) ++n;
                    if (n > i && n < e && isupper(static_cast<unsigned char>(s[n])) && s[n] != 'X' && s[n] != 'E') { s.insert(i, "_"); ++e; } i = e - 1;
                }
            }
            // `x = a and b or c` lost what follows it whenever b was missing, the rest stands in an `else`
            for (size_t i = 0; i + 4 < lines.size(); ++i)
            {
                const size_t d = depth(i); if (d == std::string::npos || d < 1 || lines[i].compare(d, 7, "if not ") || !blank(i + 1) || lines[i + 2] != std::string(d, '\t') + "else") continue;
                const size_t then = lines[i].find(" then", d); if (then == std::string::npos) continue;
                const std::string name = lines[i].substr(d + 7, then - d - 7), end = std::string(d, '\t') + "end", outer = std::string(d - 1, '\t') + "end", other = std::string(d - 1, '\t') + name + " = ";
                size_t e = i + 3; while (e < lines.size() && lines[e] != end) ++e;
                if (e + 3 >= lines.size() || lines[e + 1] != outer || !starts(lines[e + 2], other) || lines[e + 3].find_first_not_of('\t') != d - 2 || d < 2 || lines[e + 3].compare(d - 2, 3, "end")) continue;
                std::vector<std::string> body(lines.begin() + i + 3, lines.begin() + e); for (std::string& b : body) if (starts(b, "\t")) b.erase(0, 1);
                const std::string value = lines[e + 2].substr(other.size()); lines[e + 2] = other + name + " or " + value;
                lines.insert(lines.begin() + e + 3, body.begin(), body.end()); lines.erase(lines.begin() + i, lines.begin() + e + 1);
            }
            // the list's answer to focus lost its body
            for (size_t i = 0; i < lines.size(); ++i)
            {
                if (!starts(lines[i], "LUI.UIList.gainFocus = function ( ")) continue;
                size_t e = i; while (e < lines.size() && lines[e] != "end") ++e;
                for (size_t k = i + 1; k < e; ++k) lines[k].clear();
                lines[i] = "LUI.UIList.gainFocus = function ( list, event ) return __gainListFocus( list, event )"; break;
            }
            // a menu whose name is no Lua name, such as `JumpScare-Tomb`
            for (std::string& s : lines)
            {
                const std::string head = "LUI.createMenu."; const size_t e = s.find(" = function"); if (!starts(s, head) || e == std::string::npos || e < head.size()) continue;
                const std::string name = s.substr(head.size(), e - head.size()); if (name.find('-') != std::string::npos) s.replace(head.size() - 1, name.size() + 1, "[\"" + name + "\"]");
            }
            // a table's field that reads an earlier field of the same table takes its value
            for (size_t i = 0; i < lines.size(); ++i)
            {
                if (!starts(lines[i], "local ") || lines[i].size() < 11 || lines[i].compare(lines[i].size() - 4, 4, " = {")) continue;
                const std::string own = " = " + lines[i].substr(6, lines[i].size() - 10) + "."; std::map<std::string, std::string> fields;
                for (size_t k = i + 1; k < lines.size() && lines[k] != "}"; ++k)
                {
                    const size_t is = lines[k].find(" = "); if (is == std::string::npos || depth(k) != 1 || lines[k].back() != ',') continue;
                    if (!lines[k].compare(is, own.size(), own)) { const auto f = fields.find(lines[k].substr(is + own.size(), lines[k].size() - is - own.size() - 1)); if (f != fields.end()) lines[k].replace(is + 3, std::string::npos, f->second + ","); }
                    fields[lines[k].substr(1, is - 1)] = lines[k].substr(is + 3, lines[k].size() - is - 4);
                }
            }
            // the end of a notice means the queue, which the inner `element` hides
            for (std::string& s : lines)
            {
                const size_t own = s.rfind("function ( element, event )"); if (own != std::string::npos && s.find("event.notificationContainer") != std::string::npos) s.replace(own, 18, "function ( _");
            }
            // the perk lists lost an `else`: a perk that is owned went in and out again
            for (size_t i = 3; i < lines.size(); ++i)
            {
                if (lines[i].find("table.remove( ") == std::string::npos || lines[i].find(".perksList, ") == std::string::npos) continue;
                const size_t d = depth(i - 1); size_t end = i + 1; if (depth(i - 3) != d || lines[i - 3].compare(d, std::string::npos, "end") || lines[i - 1].compare(d, 3, "if ")) continue;
                while (end < lines.size() && depth(end) != d) ++end; if (end >= lines.size()) break;
                lines[i - 3].replace(d, 3, "else"); lines[end] += " end"; break;
            }
            // the grid's lists lost their `elseif`: an entry was put in as a row and as a column
            for (size_t i = 1; i < lines.size(); ++i)
            {
                const size_t d = depth(i), n = lines[i].size(); if (d != 2 || lines[i].compare(d, 3, "if ") || lines[i - 1] != "\t\tend") continue;
                const auto ends = [&](const char* s) { const size_t k = strlen(s); return n > k && !lines[i].compare(n - k, k, s) && lines[i].find(' ', d + 3) == lines[i].find(' ', n - k); };
                if (ends("_arg0.vCount > 1 then") || ends("_arg0.hCount >= 1 then")) { lines[i - 1].clear(); lines[i].replace(d, 3, "elseif "); }
            }
            // queues of messages lost an `else`: the first one that waits went on to the line for all later ones
            for (size_t i = 0; i + 6 < lines.size(); ++i)
            {
                const size_t d = depth(i), is = lines[i].find(" == nil then"); if (d == std::string::npos || is == std::string::npos || lines[i].compare(d, 3, "if ")) continue;
                const std::string tabs(d, '\t'), last = lines[i].substr(d + 3, is - d - 3);
                if (lines[i + 2] != tabs + "end" || lines[i + 3] != tabs + "while " + last + " and " + last + ".next ~= nil do" || lines[i + 5] != tabs + "end" || !starts(lines[i + 6], tabs + last + ".next = ")) continue;
                lines[i + 2] = tabs + "else"; lines[i + 6] += " end";
            }
            // the scorestreak meter lost a pair of brackets, a `break`, and what belongs in its empty `if` came behind it
            for (size_t i = 0; i + 4 < lines.size(); ++i)
            {
                const std::string most = "CoD.CACUtility.maxScorestreaks"; const size_t mod = lines[i].find(most + " - 1 % " + most), d = depth(i); if (mod == std::string::npos || lines[i].compare(d, 3, "if ")) continue;
                const std::string tabs(d, '\t'); const size_t left = lines[i].rfind(".. ", mod); size_t mid = i + 3; while (mid < lines.size() && lines[mid] != tabs + "end") ++mid;
                size_t end = mid + 1; while (end < lines.size() && depth(end) + 1 != d) ++end; if (left == std::string::npos || end >= lines.size() || lines[i + 2] != tabs + "else") break;
                lines[i].insert(mod + most.size() + 4, ")"); lines[i].insert(left + 3, "("); lines[i].insert(d + 3, "not ("); lines[i].insert(lines[i].size() - 5, ")");
                lines[i + 2].clear(); lines[mid] = tabs + "else"; lines[end - 1] += " end break"; break;
            }
            // `x = a and "b" or c` came out as `if not a or not "b" then local x = c end`, without "b"
            for (size_t i = 0; i + 2 < lines.size(); ++i)
            {
                const size_t d = depth(i); if (d == std::string::npos || lines[i].compare(d, 3, "if ")) continue;
                const std::string tabs(d, '\t'), own = tabs + "\tlocal "; const size_t at = lines[i].rfind(" or not "), is = lines[i + 1].find(" = ");
                if (at == std::string::npos || is == std::string::npos || !starts(lines[i + 1], own) || lines[i + 2] != tabs + "end") continue;
                const std::string rest = lines[i].substr(at + 8), name = lines[i + 1].substr(own.size(), is - own.size()); const size_t n = rest.size(); if (n < 6 || rest.compare(n - 5, 5, " then")) continue;
                const std::string value = rest.substr(0, n - 5); const bool text = value.size() > 1 && value[0] == '"' && value.find('"', 1) == value.size() - 1;
                if ((!text && value.find_first_not_of("0123456789.") != std::string::npos) || name.find(',') != std::string::npos) continue;
                lines[i] = tabs + name + " = " + value + " " + lines[i].substr(d, at - d) + " then"; lines[i + 1].erase(d + 1, 6);
            }
            // `f12_local3` belongs to the file's 12th function, one that is only assigned lost its `local`
            std::vector<size_t> heads{ 0 }; std::map<int, std::set<std::string>> lost; std::vector<std::pair<size_t, std::string>> known;
            auto word = [](const std::string& s, size_t& p) { const size_t b = p; while (p < s.size() && (isalnum(static_cast<unsigned char>(s[p])) || s[p] == '_')) ++p; return s.substr(b, p - b); };
            for (size_t i = 0; i < lines.size(); ++i)
            {
                if (blank(i)) continue;
                const std::string& s = lines[i]; const size_t d = depth(i); while (!known.empty() && known.back().first > d) known.pop_back();
                const bool local = !s.compare(d, 6, "local "), loop = !s.compare(d, 4, "for "); size_t p = d + (local ? 6 : loop ? 4 : 0); std::vector<std::string> names;
                for (;;) { const std::string n = word(s, p); if (n.empty()) break; names.push_back(n); if (s.compare(p, 2, ", ")) break; p += 2; }
                if (local || loop) for (const std::string& n : names) known.push_back({ d + (loop ? 1 : 0), n });
                for (size_t at = s.find("_local"); at != std::string::npos; at = s.find("_local", at + 6))
                {
                    size_t b = at; while (b && isdigit(static_cast<unsigned char>(s[b - 1]))) --b; if (!b || s[b - 1] != 'f') continue;
                    size_t e = --b; const std::string n = word(s, e); bool have = false; for (const auto& k : known) have = have || k.second == n;
                    if (!have) lost[atoi(n.c_str() + 1)].insert(n);
                }
                for (size_t at = s.find("function"); at != std::string::npos; at = s.find("function", at + 8))
                {
                    const size_t open = s.find('(', at); if (open == std::string::npos) break;
                    int f = 0; if (sscanf_s(s.c_str() + open + 1, " f%d_arg", &f) == 1 && f > 0) heads.resize(size_t(f), i);
                    heads.push_back(i);
                }
            }
            // one declared in a block and used after it moves to the function's head
            for (size_t i = 0; i < lines.size(); ++i)
            {
                const size_t d = depth(i); if (d == std::string::npos || lines[i].compare(d, 7, "local f")) continue;
                size_t p = d + 6; std::vector<std::string> names; bool move = false;
                for (;;) { const std::string n = word(lines[i], p); if (n.empty()) break; const auto f = lost.find(atoi(n.c_str() + 1)); move = move || (f != lost.end() && f->second.count(n)); names.push_back(n); if (lines[i].compare(p, 2, ", ")) break; p += 2; }
                if (!move) continue;
                for (const std::string& n : names) lost[atoi(n.c_str() + 1)].insert(n);
                lines[i].erase(d, 6); if (lines[i].find('=') == std::string::npos) lines[i].clear();
            }
            for (const auto& f : lost) if (size_t(f.first) < heads.size())
            {
                std::string all; for (const std::string& n : f.second) all += (all.empty() ? "local " : ", ") + n;
                std::string& head = lines[heads[f.first]]; if (!f.first) head = all + " " + head; else if (head.back() == ')') head += " " + all;
            }
            for (size_t i = 0; i + 2 < lines.size(); ++i)
            {
                const size_t at = lines[i].find(".get( "), dvar = lines[i].find("Dvar[");   // `Dvar[x].get( lost[x] )` is `Dvar[x]:get()`
                if (dvar != std::string::npos && at != std::string::npos && dvar < at && lines[i].back() == ')') lines[i] = lines[i].substr(0, at) + ":get()";
                const size_t t = depth(i); if (!t || t == std::string::npos || lines[i].compare(t, 3, "if ") || !blank(i + 1)) continue;
                const std::string& s = lines[i]; if (s.size() < 5 || s.compare(s.size() - 5, 5, " then")) continue;
                const std::string tabs(t, '\t'), out(t - 1, '\t');
                if (lines[i + 2] == tabs + "end")
                {
                    // an empty `if` in a loop was a `break`
                    size_t d = t; bool loop = false;
                    for (size_t k = i; k-- > 0 && d;) { const size_t at2 = depth(k); if (at2 == std::string::npos || at2 >= d) continue; d = at2; if (starts(lines[k].substr(d), "for ") || starts(lines[k].substr(d), "while ")) { loop = true; break; } if (lines[k].find("function") != std::string::npos) break; }
                    if (loop) lines[i + 1] = "break";
                    continue;
                }
                if (lines[i + 2] != tabs + "else" || s.compare(t, 7, "if not ")) continue;
                // `x = a and b or c` with the rest of its block put in the else
                const std::string name = s.substr(t + 7, s.size() - 5 - t - 7); if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos) continue;
                size_t e = i + 3; while (e < lines.size() && lines[e] != tabs + "end") ++e;
                if (e + 2 >= lines.size() || lines[e + 1] != out + "end" || !starts(lines[e + 2], out + name + " = ")) continue;
                const std::string value = lines[e + 2]; if (strchr("({,", value.back()) || value.find("function") != std::string::npos) continue;
                lines[i] = tabs + "end if not " + name + " then " + value.substr(t - 1) + " end do"; lines[i + 2].clear(); lines[e + 1].clear(); lines[e + 2].clear();
            }
            text.clear(); for (const std::string& l : lines) { text += l; text += '\n'; }
        }
    }

            std::string t7::Prelude()
            {
                static const char kText[] =
#include "prelude.inl"
                    ;
                static const char kEnums[] =   // on its own, one literal holds 64 KB
#include "enums.inl"
                    ;
                return std::string("Enum = {") + kEnums + "}\n" + kText;
            }

    const Game& T7()
    {
        // there is no gum pack, its panel would be an empty box
        static const Game game = [] { Game g = { "t7", "Call of Duty: Black Ops III", kEngineModels, kZero, t7::Prelude,
            "if CoD.BubbleGumPackInGame then CoD.BubbleGumPackInGame.new = function() return LUI.UIElement.new() end end __consolecolors()",
            t7::IsCompiled, t7::FromCompiled, Mend, Start, Zombies, Cell, t7::Shaded, t7::OpenPictures, t7::FontFiles, "t7_hud_color_grad", "img_t7_hud_noise_urand" };
            g.data = Data; g.afterShow = "__objectives(m)"; return g; }();
        return game;
    }
}
