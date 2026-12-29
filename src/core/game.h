// What the core asks of a game. One folder in src/games for each.
#pragma once
#include <memory>
#include <string>
#include <vector>

namespace codlui
{
    class Ui;
    class Painter;
    struct Bitmap;

    enum Blend { Over, Add, Times, Less, Replace, Blends };
    // kind: a branch of the pixel shader in core/paint.cpp
    struct Material { const char* name; int kind; Blend blend; };

    constexpr char kKeyBegin = 2, kKeyEnd = 3;   // around a key's letter in a text, where the game draws the key
    // A picture inside a text, its size in heights of the line. A key has its letter's font and size too, and corners a quarter of its height
    struct Icon { std::string picture; float wide = 1, high = 1; std::string font; float letter = 1; };

    // Finds a picture by its name. Used from one thread at a time
    struct Pictures { virtual ~Pictures() = default; virtual bool Read(const std::string& name, Bitmap& out) = 0; };

    struct Game
    {
        const char* name;                                   // the short name, `t7`
        const char* title;
        const char* const* models;                          // models the engine makes itself, ends with nullptr
        const char* const* zeroUnder;                       // values below these models begin at 0
        std::string (*prelude)();                           // Lua that stands in for the engine, runs before the game's own scripts
        const char* beforeShow;                             // Lua that runs before a menu is built
        bool (*isCompiled)(const std::string& bytes);
        bool (*fromCompiled)(const std::string& bytes, std::string& chunk, std::string& why);   // to a Lua 5.1 chunk
        void (*mend)(std::string& text);                    // repairs a decompiled script
        bool (*start)(Ui& ui, std::string& error);          // loads the game's LUI library in its order
        bool (*isZombies)(const std::string& map);
        const char* (*cell)(const std::string& map, const std::string& key);   // a table's value when the table is not there, or nullptr

        Material (*material)(const std::string& name);
        std::unique_ptr<Pictures> (*pictures)(const std::wstring& root, const std::vector<std::wstring>& folders);
        std::vector<std::wstring> (*fonts)(const Painter& painter, const std::string& name);   // files to try, the best first
        const char* tint; const char* grain;                // pictures of the color fringe
        std::string (*file)(const std::string& module) = nullptr;   // a script's file when it is not the module's path
        const char* const* globals = nullptr;               // like models, under the global model
        float height = 720;                                 // units of a screen, top to bottom
        const char* const* keys = nullptr;                  // command and key by turns, before the usual ones, ends with nullptr
        std::string (*hashed)(const std::string& name) = nullptr;   // a text's name as the hash it is listed under
        const char* afterShow = "";                          // Lua that runs once the menu `m` is on the screen
        float textUp = 0.4987f;                             // added to a text's size in pixels before it is cut to a whole number
        bool lastSpace = true;                              // aligning counts the letter spacing after the last letter
        const char* cut = "transition_complete_";            // begins the event of an animation that was ended early
        bool (*icon)(const std::string& name, Icon& out) = nullptr;   // the picture of ^BNAME^, and for an empty name what a key's letter stands on
        float (*drop)(const std::string& font) = nullptr;   // how much lower a font's letters sit, in heights of the line
        float zoom = 1;                                     // share of an element's zoom that shows
        bool light = false;                                 // what shows through is mixed as light, not as color values
        bool (*data)(const std::string& name, std::string& lua) = nullptr;   // the engine's own data of that name, as Lua that returns it
        const char* const* others = nullptr;                // fonts for letters that a text's own font lacks, ends with nullptr
    };

    const Game& T7();
    const Game& T8();
    const Game& T9();
    const Game* FindGame(const std::string& name);          // nullptr when there is none
}
