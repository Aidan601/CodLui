// The game's Lua interface without the game: elements, animations, UI models and events under the real LUI scripts.
#pragma once
#include "debug.h"
#include "game.h"
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

struct lua_State;

namespace codlui
{
    struct Look
    {
        float at[2][2] = { { 0.5f, 0.5f }, { 0.5f, 0.5f } }, px[2][2] = {};   // [x, y][low, high] edge: share of the parent plus units
        // scale: of the width, tall: of the height, fontHeight: 0 = as high as the element
        float rgb[3] = { 1, 1, 1 }, alpha = 1, scale = 1, tall = 1, rot[3] = {}, zoom = 0, letters = 0, lines = 0, spacing = 0, shader[6][4] = {}, fontHeight = 0;
    };
    constexpr size_t kLooks = sizeof(Look) / sizeof(float);
    static_assert(kLooks <= 64, "one bit a number");
    // What a state sets, one bit for each number of its look
    struct State { Look look; uint64_t set = 0; std::string image, font; int align = -1; };

    // One property that moves by itself. Its goal is in the element's `to`
    struct Track { uint64_t mask = 0; Look from; bool easeIn = false, easeOut = false, fresh = true; int property = 0, tween = 0; float left = 0, length = 0; std::string motion; };

    struct Element
    {
        enum Kind : uint8_t { Plain, Image, Text, Column, Row };
        enum Clock : uint8_t { None, Game, End, Prematch, Server, Bomb, BombMinutes, GameMinutes, GameSeconds };
        Kind kind = Plain; Clock clock = None; int id = 0; double time = 0; bool low = false, over = false, sweeps = false;   // clock: a text that counts by itself, time in ms or the bomb's number
        Element* parent = nullptr; std::vector<Element*> children;
        Look now, from, to; uint64_t aimed = 0, has = 0;    // the numbers of `to` that were set, the ones ever set
        float nine[2] = {};               // a nine slice picture's corner in units
        bool focus = false, laid = false, moving = false, easeIn = false, easeOut = false, stencil = false, visible = true, root = false, tight = false, tidy = false, backed = false, own = false;   // own: the parents do not tint it. tidy: a list whose invisible items take no space. backed: its first item lies behind it
        enum Stream : uint8_t { Whole, Loads, Loaded }; Stream stream = Whole;   // a picture that tells its script once it is there
        int tween = 0; float left = 0, length = 0, priority = 0; std::string motion; std::vector<Track> tracks;
        std::string image, material, target, text, font; int align = 0; uint32_t model = 0;
        std::map<std::string, State> states;
    };

    // A box that cuts, through turns too: m takes a point of the screen to (u, v, 1) * d, inside is 0 to 1
    struct Clip { float m[9]; std::shared_ptr<const Clip> up; };

    // One thing to draw: a picture or a line of text, in the units of the 720 high screen
    struct Item
    {
        float m[9]{};                                       // rows for x, y and w of a point (px, py, 1), the place is x / w, y / w
        void At(float px, float py, float& x, float& y) const { const float d = m[6] * px + m[7] * py + m[8]; x = (m[0] * px + m[1] * py + m[2]) / d; y = (m[3] * px + m[4] * py + m[5]) / d; }
        float w = 0, h = 0, rgba[4]{}, clip[4]{};
        std::string image, text, font, effect; float letters = 0, lines = 0, shader[6][4]{}; int align = 0; bool wrap = true;   // effect: the material that shades it
        float size = 0; bool shrink = false;                // height of the letters, 0 = h, and whether they get smaller until a line fits
        int into = 0, of = 0;                               // the group it is drawn into, 0 = the screen, and the group that is its picture. Inner groups have higher numbers
        std::shared_ptr<const Clip> mask;
    };

    struct Value { enum Type : uint8_t { None, Bool, Number, String, Ref } type = None; double number = 0; std::string text; int ref = 0; };

    // [{+smoke}] becomes the name of its key
    void Keys(std::string& text, const Game& game);

    class Ui
    {
    public:
        int patience = 4000;                                // ms a script may run in one go
        std::vector<std::string> stock;                     // folders of the game's own scripts, decompiled, read after `roots`
        std::vector<std::string> roots;                     // folders that hold `ui\...`, first wins
        std::string map, mode = "zm";
        std::map<std::string, double> settings;             // game settings by name in lower case, 0 for the rest
        std::function<std::string(const std::string&)> localize;
        std::function<float(const std::string& font, const std::string& text, float height, float letters)> measure;
        std::function<bool(const std::string& picture, float& w, float& h)> size;   // a picture's pixels, false while they are not known
        std::function<void(const std::string&)> print;
        Debugger* debugger = nullptr;                       // set before Open, has to live as long

        explicit Ui(const Game& game); ~Ui();
        bool Open(std::string& error);                      // the LUI library and the shared scripts
        bool Require(const std::string& module);
        bool Show(const std::string& menu);                 // LUI.createMenu[menu], added to the screen
        bool Has(const std::string& menu);
        void Event(const std::string& name, const std::map<std::string, Value>& fields = {});
        void Tick(float ms);
        void Draw(std::vector<Item>& out, float width);
        void Set(const std::string& path, double number); void Set(const std::string& path, int number) { Set(path, double(number)); } void Set(const std::string& path, const std::string& text); void Set(const std::string& path, bool on);
        bool Run(const std::string& code, std::string& out);

        const std::map<std::string, int>& Missing() const { return m_missing; }
        const std::vector<std::string>& Errors() const { return m_errors; }
        std::string Tree();                                 // every element with its state, for looking into a HUD
        size_t Elements() const { return m_elements.size(); }
        int compiled = 0;                                   // scripts that were read from their compiled form
        double now = 0, server = 0;                         // ms: since the start, the match's own time

    private:
        friend struct Natives; friend class Debugger;
        struct Node { std::string name; uint32_t parent = 0; std::vector<uint32_t> children; Value value; std::vector<uint32_t> subs; bool used = false; };
        struct Sub { uint32_t model = 0; int fn = 0; };

        const Game& m_game; lua_State* L = nullptr;
        std::map<int, Element*> m_elements; int m_nextId = 1;
        std::vector<Node> m_models; std::vector<uint32_t> m_freeModels; std::unordered_map<uint32_t, Sub> m_subs; uint32_t m_nextSub = 1;
        std::map<std::string, int> m_missing; std::vector<std::string> m_errors; std::map<std::string, Value> m_dvars;
        std::map<std::string, std::vector<std::vector<std::string>>> m_tables;   // csv files the scripts read, rows of cells
        bool m_closing = false; int m_depth = 0; std::chrono::steady_clock::time_point m_until;   // when the running script is stopped
        Element* m_root = nullptr; float m_width = 0, m_shader[6][4] = {}; uint32_t m_changes = 0;   // m_shader: the vectors as the last element left them

        uint32_t Model(uint32_t parent, const std::string& path, bool create);
        std::string Filled(const std::string& text) const;  // $(model.path) becomes the model's value
        bool SetModel(uint32_t model, Value v); void Notify(uint32_t model); void FreeModel(uint32_t model);
        bool Call(int args, int results, const char* what);  // pcall, false with the error noted
        void Error(const std::string& text);
        void Push(Element* e); void PushValue(const Value& v); Value ToValue(int at);
        void Fire(Element* e, const char* event, const char* key, bool on); void Count(Element* e); double Number(const std::string& path);
        void Move(Element* e, float ms); void Settle(Element* e); void Finish(Element* e, bool interrupted); void Begin(Element* e, const std::string& name, float ms, bool in, bool out, int tween);
        void BeginOne(Element* e, int property, const std::string& name, float ms, bool in, bool out, int tween); void End(Element* e, size_t track, bool interrupted); void Tell(Element* e, const std::string& event, float left, bool interrupted);
        void Size(const Element* e, float& w, float& h, float pw, float ph) const;
        struct Pass { std::vector<Item>& out; int groups = 0; };
        struct Place { float m[12], w, h, x, y, tint[4]; int into; std::shared_ptr<const Clip> mask; };   // a parent: its turn, size, corner without turns, color
        void DrawElement(const Element* e, const Place& in, const float* placed, Pass& pass);
        float InRow(const Element* e, int axis, float size) const;
        void Libraries(); void Remove(Element* e);
    };
}
