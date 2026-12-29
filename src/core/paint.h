// Draws the Lua HUD's items with Direct3D 11: pictures, text, clipping.
#pragma once
#include "ui.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace codlui
{
    struct Bitmap { int w = 0, h = 0; std::vector<uint8_t> rgba; std::vector<std::vector<uint8_t>> levels; };   // levels: smaller copies, may be empty

    class Painter
    {
    public:
        const Game& game;
        std::wstring root;                                  // the game's folder
        std::vector<std::wstring> stockImages, stockFonts;  // folders with the game's own pictures and fonts, may be empty
        std::string map;                                    // its zone file may say which fonts are its own

        bool wait = false;                                  // true reads pictures while drawing, false shows them once they are read
        float lines = 1080;                                 // height of the screen that text is measured for
        double time = 0;                                    // seconds, for pictures that move

        explicit Painter(const Game& game); ~Painter();
        bool Start(ID3D11Device* device, std::string& error);
        float Measure(const std::string& font, const std::string& text, float height, float letters = 0);   // width in the unit of `height`
        bool Size(const std::string& picture, float& w, float& h);   // its pixels, false while it is not read
        // Into the bound render target, whose picture is `w` x `h` pixels at `x`, `y`. The context's state comes back as it was
        void Draw(ID3D11DeviceContext* context, const std::vector<Item>& items, float x, float y, float w, float h);
        const std::vector<std::string>& Unknown() const;    // pictures no source has
        std::map<std::string, std::string> Fonts() const;   // font name -> file it came from, `?` in front when it stands in for another
        size_t Textures() const;

    private:
        struct Impl; std::unique_ptr<Impl> m;
    };

    bool LoadPicture(const std::wstring& file, Bitmap& out);
    bool SavePicture(const std::wstring& file, const Bitmap& picture);
}
