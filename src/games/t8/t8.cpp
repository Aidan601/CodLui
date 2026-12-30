// Black Ops 4's scripts: names in place of hashes, what its engine gives them, the order they load in. Facts: docs/t8.md.
#include "t8.h"
#include "../../core/paint.h"
#include "../../core/text.h"
#include "../../core/ui.h"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>

namespace codlui
{
    namespace t8
    {
        static std::mutex g_lock; static t7::Names g_names; static std::set<uint64_t> g_files;   // the same for every HUD, only added to
        constexpr uint64_t kBits = ~(1ull << 63);

        uint64_t Hash(const std::string& text, uint64_t from = 0xCBF29CE484222325) { for (const char c : text) from = (from ^ static_cast<unsigned char>(tolower(static_cast<unsigned char>(c)))) * 0x100000001B3; return from; }
        std::string Hex(uint64_t hash, const char* form) { char text[24]; sprintf_s(text, form, static_cast<unsigned long long>(hash & kBits)); return text; }

        std::string Prelude() { static const char kText[] =
#include "prelude.inl"
            ; return t7::Prelude() + "\n" + kText; }

        // Scripts are files named by the hash of their path. `require` has the hash of the path without its ending, less the top bit
        std::string File(const std::string& module)
        {
            const uint64_t hash = module.compare(0, 4, "x64:") ? Hash(module) & kBits : strtoull(module.c_str() + 4, nullptr, 16) & kBits, file = Hash(".lua", hash) & kBits, other = Hash(".lua", hash | ~kBits) & kBits;
            std::lock_guard<std::mutex> hold(g_lock); return Hex(g_files.count(other) ? other : file, "%016llx");
        }

        bool FromCompiled(const std::string& bytes, std::string& chunk, std::string& why) { std::lock_guard<std::mutex> hold(g_lock); return t7::FromCompiledT8(bytes, chunk, why, &g_names); }

        // `names.csv` beside the scripts: hash, name. And which scripts there are
        void ReadNames(const std::string& folder)
        {
            std::error_code none; for (const auto& f : std::filesystem::directory_iterator(folder, none)) if (f.path().extension() == ".luac" || f.path().extension() == ".lua") { std::lock_guard<std::mutex> hold(g_lock); g_files.insert(strtoull(f.path().stem().string().c_str(), nullptr, 16)); }
            std::ifstream in(folder + "\\names.csv"); std::string line; std::lock_guard<std::mutex> hold(g_lock);
            while (std::getline(in, line)) { if (!line.empty() && line.back() == '\r') line.pop_back(); const size_t comma = line.find(','); if (comma != std::string::npos) g_names.emplace(strtoull(line.c_str(), nullptr, 16), line.substr(comma + 1)); }
        }

        void AddNames(const char* const* names) { std::lock_guard<std::mutex> hold(g_lock); for (; *names; ++names) g_names.emplace(Hash(*names) & kBits, *names); }

        bool Known(uint64_t hash, std::string& name) { std::lock_guard<std::mutex> hold(g_lock); const auto it = g_names.find(hash); if (it == g_names.end()) return false; name = it->second; return true; }

        // A hash as Lua text, by its name when that is known
        std::string Quoted(const std::string& hex) { const uint64_t hash = strtoull(hex.c_str(), nullptr, 16); const auto it = g_names.find(hash); return "[[" + (it == g_names.end() ? Hex(hash, "x64_%016llX") : it->second) + "]]"; }

        // `items.csv` beside the scripts: hash, text, long text and picture of each item, its line is its index
        void ReadItems(Ui& u, const std::string& folder)
        {
            std::ifstream in(folder + "\\items.csv"); std::string line, code, out; int index = 0; std::lock_guard<std::mutex> hold(g_lock);
            while (std::getline(in, line) && line.size() >= 84)
                code += "__items[" + std::to_string(++index) + "] = { nameHash = " + Quoted(line.substr(0, 16)) + ", displayName = " + Quoted(line.substr(17, 16)) + ", description = " + Quoted(line.substr(34, 16)) + ", longDescription = " + Quoted(line.substr(51, 16)) + ", previewImage = " + Quoted(line.substr(68, 16)) + ", modes = 31 } ";
            if (index) u.Run(code, out);
        }

        // `weapons.csv`: hash, a note, then the pictures of the gadget, of the gadget when it is used up, two of the crosshair, the weapon's, and the one of the kill feed if there
        void ReadWeapons(Ui& u, const std::string& folder)
        {
            std::ifstream in(folder + "\\weapons.csv"); std::string line, code, out; std::lock_guard<std::mutex> hold(g_lock);
            while (std::getline(in, line))
            {
                std::vector<std::string> cell; std::stringstream cells(line); std::string one; while (std::getline(cells, one, ',')) cell.push_back(one); if (cell.size() < 7) continue;
                const auto picture = [&](size_t n) { return strtoull(cell[n].c_str(), nullptr, 16) ? Quoted(cell[n]) : "nil"; };
                code += "__weapons[ " + Quoted(cell[0]) + " ] = { ready = " + picture(2) + ", gone = " + picture(3) + ", hud = " + picture(6) + ", kill = " + (cell.size() > 7 ? picture(7) : "nil") + " } ";
            }
            if (!code.empty()) u.Run(code, out);
        }

        bool Start(Ui& u, std::string& error)
        {
            for (const std::string& folder : u.stock) ReadNames(folder);
            for (const std::string& folder : u.stock) { ReadItems(u, folder); ReadWeapons(u, folder); }
            std::string out; const auto need = [&](const char* path) { u.Require("x64:" + Hex(Hash(path), "%llx")); };
            need("ui/base"); if (!u.Run("return type(LUI)", out) || out != "table") { error = "the game's LUI scripts are not there"; return false; }
            u.Run("DisableGlobals = function() end", out);
            if (!u.Run("CoD.SetupMode({ controller = 0, abbreviation = 'ZM' })", out)) { error = out; return false; }
            need("ui/main"); need("ui/uieditor/menus/hud/hud_zm_require");
            u.Run("rawset(LobbyData, 'GetCurrentMenuTarget', function() return __target end)", out);
            if (!u.Run("local r = LUI.UIRoot.new('UIRootFull'); r:setLeftRight(0, 1, 0, 0); r:setTopBottom(0, 1, 0, 0); LUI.roots.UIRoot0 = r", out)) { error = out; return false; }
            return true;
        }

        // A picture by its name, or by the hash of it
        struct Reader : Pictures
        {
            std::vector<std::wstring> folders;
            bool Read(const std::string& name, Bitmap& b) override
            {
                for (const std::wstring& f : folders) for (const std::string& n : { Hex(Hash(name), "x64_%016llX"), name }) if (LoadPicture(f + L"\\" + Wide(n) + L".png", b)) return true;
                return false;
            }
        };
        std::unique_ptr<Pictures> OpenPictures(const std::wstring&, const std::vector<std::wstring>& folders) { auto r = std::make_unique<Reader>(); r->folders = folders; return r; }

        std::vector<std::wstring> FontFiles(const Painter& own, const std::string& name)
        {
            std::vector<std::wstring> tries; for (const std::wstring& f : own.stockFonts) for (const char* end : { "", ".ttf", ".otf" }) tries.push_back(f + L"\\" + Wide(Hex(Hash(name + end), "x64_%016llX")) + L".ttf"); return tries;
        }

        // Materials that Black Ops III does not have or that differ, by name or hash. Facts: docs/t8.md "Materials"
        const Material kMaterials[] = { { "uie_repeat_nineslice", 33, Over }, { "uie_repeat_add", 30, Add }, { "uie_repeat_normal", 30, Over }, { "uie_tiled_add", 32, Add }, { "uie_tiled_normal", 32, Over },
            { "uie_scene_blur_mask", 34, Over }, { "uie_elliptical_ring_rft", 35, Over }, { "uie_elliptical_ring_normal", 35, Over }, { "uie_elliptical_ring", 35, Add }, { "uie_nineslice_rectangle", 36, Over },
            { "uie_wipe_rft_normal", 1, Over }, { "uie_wipe_delta_rft_add", 7, Add }, { "uie_wipe_delta_rft", 7, Over }, { "uie_wipe_delta_normal", 7, Over }, { "uie_gradient_normal", 19, Over }, { "uie_flipbook_animated_add", 10, Add }, { "ui_normal", 0, Over },
            { "x64_17E89392B94A41DE", 33, Over }, { "x64_5BEEFD90021D3628", 33, Add }, { "x64_31CC85D0A86303B0", 31, Add }, { "x64_0F755127C95CF5B6", 31, Over }, { "x64_6DAB59B2CAE01851", 37, Add },
            { "x64_090D57B1E92D39D7", 23, Over }, { "x64_2AE166D9BA8C6907", 22, Over }, { "x64_56250C6FCAC36BD4", 24, Over } };
        Material Shaded(const std::string& name) { for (const Material& m : kMaterials) if (_strnicmp(name.c_str(), m.name, strlen(m.name)) == 0) return m; return t7::Shaded(name); }

        bool Zombies(const std::string& map) { return map.compare(0, 3, "zm_") == 0; }
        const char* Cell(const std::string&, const std::string&) { return nullptr; }
        void Mend(std::string&) {}
        const char* const kModels[] = {
            "hudItems", "currentWeapon", "UIVisibilityBit", "ButtonBits", "KeyPressBits", "BindingBits", "LastInput", "PlayerSettingsUpdate", "gameScore", "PlayerList", "Clients", "scriptNotify", "zmhud", "zmInventory", "playerAbilities", "profile", "vehicle", "factions", "perks", "predictedClientModel", "clientModel",
            "ChatGlobal", "PC", "EditBoxGlobal", "LockUIShortcutInput", "activeKeys", "GameplayFeedbackSettings", "CodCaster", "deadSpectator", "interactivePrompt", "killstreaks", "heldWeapons", "talents", "luielement", "objective", "objective0", "scoreboardInfo", "scoreboardActiveClient", "forceScoreboard",
            "controllerLayoutState", "identityBadge", "currentSecondaryOffhand", "primaryWeapon", "secondaryWeapon", "XPProgressionBar", "playerObituary", "rewardMomentum", "playerConnected", "currentFocusedClient", "team", "groups", "Regulation", "CTF", "Demolition", "ContextualMenu", nullptr };
        const char* const kZero[] = { "zmInventory", "zmhud", "trials", "luielement", nullptr };
        const char* const kGlobals[] = { "hudItems", "ZMHudGlobal", "demo", "PartyPrivacy", "storageGlobalRoot", "mapLoaded", "SpeakingEnergy", "clientInfo", "Clients", "LobbyClients", "scoreboard", "bombTimer", "cutsceneSkippable", "ButtonStates", "PlayerList", "GametypeSettings", "socialRoot", nullptr };
    }

    std::string t8::Hashed(const std::string& name) { return Hex(Hash(name), "x64_%016llX"); }
    const char* const kKeys[] = { "usebgb1", "3", "usebgb2", "4", "usebgb3", "5", "usebgb4", "6", "weapoffhandspecial", "Q", "frag", "E", nullptr };

    const Game& T8()
    {
        using namespace t8; static const Game game = { "t8", "Call of Duty: Black Ops 4", kModels, kZero, Prelude, "", t7::IsCompiled, FromCompiled, Mend, Start, Zombies, Cell, Shaded, OpenPictures, FontFiles, "", "", File, kGlobals, 1080, kKeys, Hashed, "m:menuOpened(0, m)", 0, false, "interrupted_", nullptr, nullptr, 1, true };
        return game;
    }
}
