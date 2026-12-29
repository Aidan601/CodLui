// A debugger for the Lua of a HUD: breakpoints, steps, variables, elements and models. Speaks the Debug Adapter Protocol.
// Facts: docs/runtime.md "Debugger". Everything but the socket runs on the thread that runs the scripts.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

struct lua_State;

namespace codlui
{
    class Ui; struct Element;
    namespace dap { struct Json; class Wire; }

    class Debugger
    {
    public:
        Debugger(); ~Debugger();

        std::function<bool(const std::string& path)> mine;  // the map's own script, not a stock one. Left out: every script of `roots`
        std::function<bool()> idle;                         // called over and over while the scripts are held, false = let go until the next Ui
        bool Listen(int port, std::string& error);          // 127.0.0.1 only
        void Poll();                                        // answers what the editor asked, between frames
        bool Connected() const;
        bool Ready() const { return m_ready; }              // an editor is there and has sent its breakpoints
        bool Held() const { return m_held; }

        // For a host that talks to the editor itself, in place of Listen
        std::function<void(const std::string& message)> say;
        std::function<void()> poll;                         // called where the scripts can answer
        std::string Ask(const std::string& request);        // the answer. `initialized` is the host's to send
        void Gone();                                        // the editor is away
        std::function<void()> left;                         // a step has left Lua, the caller outside may go on with it
        std::function<bool()> enter;                        // may Into stop here
        void Into(bool on);                                // a step into Lua from outside: hold at the next line, or no longer
        int first = 0;                                      // added to every id, to tell them from another debugger's

        // From Ui
        void Attach(Ui& ui, lua_State* L);
        void Detach();
        void Loaded(lua_State* L, const std::string& source, const std::string& path, const std::string& text, bool stock, bool moved, bool compiled);   // its function is on the stack
        void Line(lua_State* L, int line);
        void Caught(lua_State* L, const std::string& what); // where it happened, before the stack is unwound
        void Returned(lua_State* L, bool last);             // a call from outside of Lua is done
        void Printed(const std::string& text, bool error);

    private:
        struct Break { int id = 0, asked = 0, line = 0, hits = 0; std::string condition, hit, log; bool told = false; };
        struct File { int id = 0; std::string source, path, key, text; bool stock = false, moved = false, compiled = false; std::set<int> lines; };
        struct Source { std::string key; File* file = nullptr; std::vector<Break> breaks; };
        struct Frame { int call = 0, line = 0; std::string name; File* file = nullptr; };   // call: its place among Lua's calls
        struct Ref { enum Kind { Locals, Upvalues, Inside, Look, Children, Model } kind = Locals; int frame = 0, value = 0; std::string path; };   // value: a registry key, an element's or a model's number
        enum class Step { None, In, Over, Out, Any };
        struct Quiet;

        dap::Json Answer(const dap::Json& request);
        void Say(const char* event, const dap::Json& body);
        void Output(const std::string& text, const char* category);
        void Hold(lua_State* L, const char* reason, const std::string& text, int id = 0);
        void Go(Step step); void Hook();
        bool Hits(lua_State* L, Break& b);
        std::string Fill(const std::string& text);
        void Stack(lua_State* L);
        void Place(Source& s, bool tell); std::string KeyOf(const dap::Json& source) const;
        dap::Json SourceOf(const File* f) const;
        dap::Json Breaks(const dap::Json& args); dap::Json Frames(const dap::Json& args); dap::Json Scopes(const dap::Json& args); dap::Json Variables(const dap::Json& args);
        dap::Json Show(const std::string& name, const std::string& path);           // takes the value from the stack
        std::string Describe(int at, size_t most = 200);
        bool Evaluate(const std::string& text, int frame, std::string& error);      // leaves the value on the stack
        bool Name(int frame, const std::string& name); bool Rename(int frame, const std::string& name, int upvalues = -1);
        bool Set(const dap::Json& args, dap::Json& body, std::string& error);
        const Element* ElementAt(int at) const; std::string ModelPath(unsigned id) const;
        int Add(Ref r) { m_refs.push_back(std::move(r)); return first + int(m_refs.size()); }
        static int Read(lua_State* L); static int Write(lua_State* L);

        Ui* m_ui = nullptr; lua_State* m_main = nullptr; lua_State* m_at = nullptr;     // m_at: the coroutine that is held
        std::unique_ptr<dap::Wire> m_wire;
        std::map<std::string, std::unique_ptr<File>> m_files;   // by the name Lua has for it
        std::map<std::string, Source> m_sources;                // by full path in lower case
        std::set<int> m_lines;                                  // of every breakpoint, most lines have none
        std::vector<Frame> m_frames; std::vector<Ref> m_refs;
        Step m_step = Step::None; lua_State* m_stepIn = nullptr; int m_stepDepth = 0, m_stepTails = 0;
        bool m_ready = false, m_held = false, m_errors = false, m_ownErrors = false, m_there = false, m_closing = false, m_quiet = false, m_entering = false;
        int m_seq = 0, m_nextBreak = 1; std::string m_lastError;
    };
}
