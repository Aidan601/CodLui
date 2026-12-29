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

    // Finds a picture by its name. Used from one thread at a time
    struct Pictures { virtual ~Pictures() = default; virtual bool Read(const std::string& name, Bitmap& out) = 0; };

    struct Game
    {
        const char* name;                                   // the short name, `t7`
        const char* title;
        const char* const* models;                          // models the engine makes itself, ends with nullptr
        const char* zeroUnder;                              // values below this model begin at 0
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
    };

    const Game& T7();
    const Game* FindGame(const std::string& name);          // nullptr when there is none
}
