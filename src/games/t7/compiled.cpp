// Turns the game's compiled scripts into Lua 5.1 chunks. Facts: docs/t7-scripts.md "Compiled scripts".
// MAP: In (bounded reader) | Out | Writer (one function: Code, Constants, Function) | FromCompiled
#include "t7.h"
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C"
{
#include "../../../third_party/lua/lopcodes.h"
}

namespace codlui::t7
{
    namespace
    {
        constexpr unsigned char kHead[] = { 0x1B, 'L', 'u', 'a', 0x51, 0x0E, 1, 4, 8, 4, 4, 0 };
        constexpr int kHash = 13, kMaxDepth = 60, kMaxRegisters = 250, kJumpBias = 0xFFFF;
        constexpr uint32_t kNone = 0xFFFFFFFF, kNoBits = 60, kBitOpcodes = 8;

        // What differs between the games. Black Ops II has 32 bit sizes and no bit operators, so its later opcodes are lower
        struct Format { const char* wrong; int types; bool hashes, old; };
        constexpr Format kT6{ "it is not compiled for Black Ops II", 13, false, true }, kT7{ "it is not compiled for Black Ops III", 13, false, false }, kT8{ "it is not compiled for Black Ops 4", 14, true, false };

        struct Broken { std::string why; };
        [[noreturn]] void Fail(const std::string& why) { throw Broken{ why }; }

        // Every read is checked against the end of the file
        struct In
        {
            const std::string& b; size_t at = 0; bool old = false;
            const char* Take(size_t n) { if (n > b.size() - at) Fail("the file ends too early"); const char* p = b.data() + at; at += n; return p; }
            uint8_t Byte() { return static_cast<uint8_t>(*Take(1)); }
            uint32_t Int() { uint32_t v; memcpy(&v, Take(4), 4); return v; }
            uint64_t Long() { uint64_t v; memcpy(&v, Take(8), 8); return v; }
            uint64_t Size() { return old ? Int() : Long(); }
            // a count of things that take at least `each` bytes
            uint32_t Count(size_t each) { const uint32_t n = Int(); if (n > (b.size() - at) / each) Fail("a count is larger than the file"); return n; }
            // with its final zero, empty when there is none
            std::string Text() { const uint64_t n = Size(); if (!n) return {}; if (n > b.size() - at) Fail("a text is larger than the file"); return std::string(Take(size_t(n)), size_t(n)); }
        };

        struct Out
        {
            std::string& b;
            void Byte(int v) { b.push_back(static_cast<char>(v)); }
            void Int(uint32_t v) { b.append(reinterpret_cast<const char*>(&v), 4); }
            void Size(uint64_t v) { b.append(reinterpret_cast<const char*>(&v), 8); }
            void Number(double v) { b.append(reinterpret_cast<const char*>(&v), 8); }
            void Text(const std::string& s) { Size(s.size()); b += s; }
        };

        // Opcode numbers of the game's compiler
        enum : uint32_t
        {
            GETFIELD = 0, TEST = 1, CALL_I = 2, CALL_C = 3, EQ = 4, GETGLOBAL = 6, MOVE = 7, SELF = 8, RETURN = 9, GETTABLE_S = 10, GETTABLE_N = 11, GETTABLE = 12, LOADBOOL = 13, TFORLOOP = 14, SETFIELD = 15,
            SETTABLE_S = 16, SETTABLE_BK = 21, TAILCALL_I = 22, TAILCALL_C = 23, TAILCALL_M = 24, LOADK = 25, LOADNIL = 26, SETGLOBAL = 27, JMP = 28, CALL_M = 29, CALL = 30, TAILCALL = 37, GETUPVAL = 38, SETUPVAL = 39,
            ADD = 40, SUB = 42, MUL = 44, DIV = 46, MOD = 48, POW = 50, NEWTABLE = 52, UNM = 53, NOT = 54, LEN = 55, LT = 56, LE = 58, SHL = 60, SHR = 62, BAND = 64, BOR = 66, CONCAT = 68, TESTSET = 69, FORPREP = 70, FORLOOP = 71,
            SETLIST = 72, CLOSE = 73, CLOSURE = 74, VARARG = 75, TAILCALL_I_R1 = 76, CALL_I_R1 = 77, SETUPVAL_R1 = 78, TEST_R1 = 79, NOT_R1 = 80, GETFIELD_R1 = 81, SETFIELD_R1 = 82, DATA = 84, GETFIELD_MM = 96, GETGLOBAL_MEM = 99
        };

        struct Word
        {
            uint32_t w;
            uint32_t Op() const { return w >> 25; }
            int A() const { return w & 0xFF; }
            int B() const { return (w >> 17) & 0xFF; }
            int C() const { return (w >> 8) & 0x1FF; }
            int RkB() const { return (w >> 17) & 0x1FF; }   // the opcode's lowest bit marks a constant
            int Bx() const { return (w >> 8) & 0x1FFFF; }
            int Jump() const { return Bx() - kJumpBias; }
        };

        // The shortest decimal that gives the same 32 bit float
        double Wide(float f) { char t[64]; const auto r = std::to_chars(t, t + sizeof(t) - 1, f); if (r.ec != std::errc()) return f; *r.ptr = 0; return strtod(t, nullptr); }

        struct Writer
        {
            In in; Out out; int depth = 0; const Format& format = kT7; const Names* names = nullptr;

            struct Shape { uint32_t ups, params, registers, constants, children; const std::vector<uint8_t>* types; const std::vector<uint32_t>* childUps; };

            // The 5.1 instructions and, for each, the place it came from
            void Code(const std::vector<uint32_t>& words, const Shape& s, std::vector<uint32_t>& code, std::vector<uint32_t>& from, uint32_t& room)
            {
                const uint32_t n = uint32_t(words.size()); std::vector<uint32_t> to(n, kNone); std::vector<std::pair<uint32_t, uint32_t>> jumps;
                const auto reg = [&](int r) { if (uint32_t(r) >= s.registers) Fail("a register is out of range"); return r; };
                const auto constant = [&](int k) { if (uint32_t(k) >= s.constants) Fail("a constant is out of range"); return k; };
                const auto name = [&](int k) { constant(k); if ((*s.types)[k] != 4) Fail("a name is not a text"); return k; };
                const auto up = [&](int u) { if (uint32_t(u) >= s.ups) Fail("an upvalue is out of range"); return u; };
                const auto rk = [&](int v) { if (v & 0x100) constant(v & 0xFF); else reg(v); return v; };
                const auto jumpNext = [&](uint32_t pc) { if (pc + 1 >= n || Word{ words[pc + 1] }.Op() != JMP) Fail("a test has no jump"); };
                const auto takesTop = [&](uint32_t pc)
                {
                    // results up to the top go straight into the next instruction
                    if (pc + 1 >= n) Fail("the results of a call are not used"); const Word w{ words[pc + 1] };
                    switch (w.Op()) { case CALL_I: case CALL_C: case CALL_M: case CALL: case CALL_I_R1: case TAILCALL_I: case TAILCALL_C: case TAILCALL_M: case TAILCALL: case TAILCALL_I_R1: case RETURN: case SETLIST: if (!w.B() && (w.A() < Word{ words[pc] }.A() || (w.Op() == RETURN && w.A() == Word{ words[pc] }.A()))) return; }
                    Fail("the results of a call are not used");
                };
                const auto put = [&](uint32_t pc, uint32_t i) { code.push_back(i); from.push_back(pc); };
                const auto abc = [&](uint32_t pc, OpCode op, int a, int b, int c) { put(pc, CREATE_ABC(op, a, b, c)); };
                const auto jump = [&](uint32_t pc, OpCode op, int a, int by)
                {
                    const int64_t t = int64_t(pc) + 1 + by; if (t < 0 || t >= n) Fail("a jump leaves its function");
                    jumps.push_back({ uint32_t(code.size()), uint32_t(t) }); put(pc, CREATE_ABx(op, a, 0));
                };
                for (uint32_t pc = 0; pc < n; ++pc)
                {
                    const Word w{ words[pc] }; const uint32_t op = w.Op(); const int a = w.A(); if (op != DATA) to[pc] = uint32_t(code.size());
                    switch (op)
                    {
                    case DATA: break;   // room for the game's lookup cache
                    case MOVE: abc(pc, OP_MOVE, reg(a), reg(w.B()), 0); break;
                    case LOADK: put(pc, CREATE_ABx(OP_LOADK, reg(a), constant(w.Bx()))); break;
                    case LOADBOOL: if (w.C() > 1 || (w.C() && (pc + 2 >= n || Word{ words[pc + 1] }.Op() != LOADBOOL))) Fail("a skip is not understood"); abc(pc, OP_LOADBOOL, reg(a), w.B() != 0, w.C()); break;
                    case LOADNIL: if (w.B() < a) Fail("a range is empty"); abc(pc, OP_LOADNIL, reg(a), reg(w.B()), 0); break;
                    case GETGLOBAL: case GETGLOBAL_MEM: put(pc, CREATE_ABx(OP_GETGLOBAL, reg(a), name(w.Bx()))); break;
                    case SETGLOBAL: put(pc, CREATE_ABx(OP_SETGLOBAL, reg(a), name(w.Bx()))); break;
                    case GETUPVAL: abc(pc, OP_GETUPVAL, reg(a), up(w.B()), 0); break;
                    case SETUPVAL: case SETUPVAL_R1: abc(pc, OP_SETUPVAL, reg(a), up(w.B()), 0); break;
                    case GETFIELD: case GETFIELD_R1: case GETFIELD_MM: abc(pc, OP_GETTABLE, reg(a), reg(w.B()), name(w.C() & 0xFF) | BITRK); break;
                    case SETFIELD: case SETFIELD_R1: abc(pc, OP_SETTABLE, reg(a), name(w.B()) | BITRK, rk(w.C())); break;
                    case GETTABLE_S: case GETTABLE_N: case GETTABLE: abc(pc, OP_GETTABLE, reg(a), reg(w.B()), rk(w.C())); break;
                    case SELF: reg(a + 1); abc(pc, OP_SELF, reg(a), reg(w.B()), rk(w.C())); break;
                    case NEWTABLE: abc(pc, OP_NEWTABLE, reg(a), 0, 0); break;   // the sizes are hints
                    case UNM: abc(pc, OP_UNM, reg(a), reg(w.B()), 0); break;
                    case NOT: case NOT_R1: abc(pc, OP_NOT, reg(a), reg(w.B()), 0); break;
                    case LEN: abc(pc, OP_LEN, reg(a), reg(w.B()), 0); break;
                    case CONCAT: if (w.C() <= w.B()) Fail("a range is empty"); abc(pc, OP_CONCAT, reg(a), reg(w.B()), reg(w.C())); break;
                    case JMP: jump(pc, OP_JMP, 0, w.Jump()); break;
                    case TEST: case TEST_R1: jumpNext(pc); abc(pc, OP_TEST, reg(a), 0, w.C() != 0); break;
                    case TESTSET: jumpNext(pc); abc(pc, OP_TESTSET, reg(a), reg(w.B()), w.C() != 0); break;
                    case TFORLOOP: jumpNext(pc); if (!w.C()) Fail("a loop has no variable"); reg(a + 2 + w.C()); if (uint32_t(a) + 6 > room) room = uint32_t(a) + 6; abc(pc, OP_TFORLOOP, reg(a), 0, w.C()); break;
                    case FORPREP: case FORLOOP: reg(a + 3); jump(pc, op == FORPREP ? OP_FORPREP : OP_FORLOOP, reg(a), w.Jump()); break;
                    case CLOSE: abc(pc, OP_CLOSE, reg(a), 0, 0); break;
                    case RETURN: if (w.B() > 1) reg(a + w.B() - 2); abc(pc, OP_RETURN, reg(a), w.B(), 0); break;
                    case VARARG: if (w.B() > 1) reg(a + w.B() - 2); if (!w.B()) takesTop(pc); abc(pc, OP_VARARG, reg(a), w.B(), 0); break;
                    case CALL_I: case CALL_C: case CALL_M: case CALL: case CALL_I_R1:
                        if (w.B()) reg(a + w.B() - 1); if (w.C() > 1) reg(a + w.C() - 2); if (!w.C()) takesTop(pc); abc(pc, OP_CALL, reg(a), w.B(), w.C()); break;
                    case TAILCALL_I: case TAILCALL_C: case TAILCALL_M: case TAILCALL: case TAILCALL_I_R1:
                        if (pc + 1 >= n || Word{ words[pc + 1] }.Op() != RETURN || Word{ words[pc + 1] }.B()) Fail("a tail call has no return");
                        if (w.B()) reg(a + w.B() - 1); abc(pc, OP_TAILCALL, reg(a), w.B(), 0); break;
                    case SETLIST:
                    {
                        int batch = w.C(); if (w.B()) reg(a + w.B());
                        if (!batch) { if (++pc >= n || Word{ words[pc] }.Op() != DATA) Fail("a list has no position"); batch = Word{ words[pc] }.Bx(); if (!batch) Fail("a list has no position"); }
                        abc(pc, OP_SETLIST, reg(a), w.B(), batch <= MAXARG_C ? batch : 0); if (batch > MAXARG_C) put(pc, uint32_t(batch)); break;
                    }
                    case CLOSURE:
                    {
                        if (uint32_t(w.Bx()) >= s.children) Fail("a function is out of range"); put(pc, CREATE_ABx(OP_CLOSURE, reg(a), w.Bx()));
                        for (uint32_t u = (*s.childUps)[w.Bx()]; u; --u)
                        {
                            if (++pc >= n || Word{ words[pc] }.Op() != DATA) Fail("a function has too few upvalues"); const Word d{ words[pc] };
                            if (d.A() == 1) abc(pc, OP_MOVE, 0, reg(d.Bx()), 0); else if (d.A() == 2) abc(pc, OP_GETUPVAL, 0, up(d.Bx()), 0); else Fail("an upvalue is not understood");
                        }
                        break;
                    }
                    default:
                        if (op >= SETTABLE_S && op <= SETTABLE_BK) { abc(pc, OP_SETTABLE, reg(a), rk(w.RkB()), rk(w.C())); break; }
                        if (op == EQ || op == EQ + 1 || (op >= LT && op <= LE + 1)) { jumpNext(pc); abc(pc, op < LT ? OP_EQ : op < LE ? OP_LT : OP_LE, a != 0, rk(w.RkB()), rk(w.C())); break; }
                        if ((op >= ADD && op <= POW + 1) || (op >= SHL && op <= BOR + 1))
                        {
                            static const OpCode sums[] = { OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_POW }, bits[] = { OP_SHL, OP_SHR, OP_BAND, OP_BOR };
                            abc(pc, op < SHL ? sums[(op - ADD) / 2] : bits[(op - SHL) / 2], reg(a), rk(w.RkB()), rk(w.C())); break;
                        }
                        Fail("instruction " + std::to_string(op) + " is not supported");
                    }
                }
                if (!n || Word{ words[n - 1] }.Op() != RETURN) Fail("a function has no end");
                for (uint32_t i = n; i-- > 0;) if (to[i] == kNone && i + 1 < n) to[i] = to[i + 1];   // cache words do nothing
                for (const auto& j : jumps) { const int by = int(to[j.second]) - int(j.first) - 1; SETARG_sBx(code[j.first], by); }
            }

            uint32_t Function(uint32_t& ups)
            {
                if (++depth > kMaxDepth) Fail("functions are nested too deep");
                Shape s{}; s.ups = ups = in.Int(); s.params = in.Int(); const uint8_t flags = in.Byte(); s.registers = in.Int(); const uint64_t count = in.Size();
                if (s.ups > 255 || s.registers > kMaxRegisters || s.params > s.registers) Fail("a function's head is out of range");
                if (depth == 1 && s.ups) Fail("the script expects upvalues");
                in.Take((4 - in.at % 4) % 4); if (count > (in.b.size() - in.at) / 4) Fail("a count is larger than the file");
                std::vector<uint32_t> words(static_cast<size_t>(count)); if (count) memcpy(words.data(), in.Take(words.size() * 4), words.size() * 4);
                if (format.old) for (uint32_t& w : words) if (w >> 25 >= kNoBits) { if (w >> 25 >= 128 - kBitOpcodes) Fail("an instruction is out of range"); w += kBitOpcodes << 25; }

                std::string constants; Out k{ constants }; std::vector<uint8_t> types(in.Count(1)); s.constants = uint32_t(types.size()); s.types = &types;
                for (uint8_t& t : types)
                {
                    t = in.Byte();
                    if (t == 0) k.Byte(0);
                    else if (t == 1) { k.Byte(1); k.Byte(in.Byte() != 0); }
                    else if (t == 3) { float f; memcpy(&f, in.Take(4), 4); k.Byte(3); k.Number(Wide(f)); }
                    else if (t == 4) { std::string text = in.Text(); if (text.empty()) text.push_back(0); if (text.back()) Fail("a text has no end"); k.Byte(4); k.Text(text); }
                    else if (t == kHash && format.hashes)
                    {
                        const uint64_t hash = in.Long(); char text[24]; sprintf_s(text, "x64_%016llX", static_cast<unsigned long long>(hash)); const bool known = names && names->count(hash);
                        t = 4; k.Byte(4); k.Text((known ? names->at(hash) : std::string(text)) + '\0');
                    }
                    else Fail("a constant of type " + std::to_string(t) + " is not supported");
                }
                // 1 = stripped, a hash stands in. Else lines and names, only the lines are kept
                std::vector<uint32_t> lines; const uint32_t debug = in.Int();
                if (debug == 1) in.Int();
                else if (debug)
                {
                    const uint32_t nLines = in.Int(), locals = in.Int(), names = in.Int(); in.Take(8); in.Text(); in.Text();
                    if (nLines > (in.b.size() - in.at) / 4) Fail("a count is larger than the file"); lines.resize(nLines); if (nLines) memcpy(lines.data(), in.Take(size_t(nLines) * 4), size_t(nLines) * 4);
                    for (uint32_t i = 0; i < locals; ++i) { in.Text(); in.Take(8); } for (uint32_t i = 0; i < names; ++i) in.Text();
                }
                s.children = in.Count(32); std::vector<uint32_t> childUps(s.children); s.childUps = &childUps; std::string children;
                for (uint32_t& u : childUps) { std::string one; Writer child{ { in.b, in.at, in.old }, { one }, depth, format, names }; child.Function(u); in.at = child.in.at; children += one; }

                std::vector<uint32_t> code, from; uint32_t room = s.registers < 2 ? 2 : s.registers; Code(words, s, code, from, room); if (room > kMaxRegisters) Fail("a function's head is out of range");
                out.Size(0); out.Int(depth == 1 ? 0 : 1); out.Int(0); out.Byte(int(s.ups)); out.Byte(int(s.params)); out.Byte(flags & 2); out.Byte(int(room));
                out.Int(uint32_t(code.size())); out.b.append(reinterpret_cast<const char*>(code.data()), code.size() * 4);
                out.Int(s.constants); out.b += constants; out.Int(s.children); out.b += children;
                // without lines an error names the instruction, as the game's own errors do
                out.Int(uint32_t(from.size())); for (uint32_t pc : from) out.Int(lines.size() == words.size() ? lines[pc] & 0x7FFFFFFF : pc);
                out.Int(0); out.Int(0); return s.ups;
            }
        };
    }

    bool IsCompiled(const std::string& bytes) { return bytes.size() >= 4 && !memcmp(bytes.data(), kHead, 4); }

    static bool Convert(const std::string& bytes, std::string& chunk, std::string& why, const Format& format, const Names* names = nullptr)
    {
        unsigned char wanted[sizeof(kHead)]; memcpy(wanted, kHead, sizeof(kHead)); if (format.old) { wanted[5] = 0x0D; wanted[8] = 4; }
        try
        {
            In in{ bytes, 0, format.old }; if (memcmp(in.Take(sizeof(kHead)), wanted, sizeof(kHead))) Fail(format.wrong);
            in.Take(2); if (in.Int() != uint32_t(format.types)) Fail(format.wrong); for (int i = 0; i < format.types; ++i) { in.Int(); in.Take(in.Count(1)); }
            const char head[] = { 0x1B, 'L', 'u', 'a', 0x51, 0, 1, 4, 8, 4, 8, 0 }; chunk.assign(head, sizeof(head));
            Writer w{ in, { chunk }, 0, format, names }; uint32_t ups = 0; w.Function(ups); if (w.in.at != bytes.size()) Fail("something follows the script"); return true;
        }
        catch (const Broken& b) { why = "compiled script: " + b.why; }
        catch (const std::exception& e) { why = std::string("compiled script: ") + e.what(); }
        chunk.clear(); return false;
    }
    bool FromCompiled(const std::string& bytes, std::string& chunk, std::string& why) { return Convert(bytes, chunk, why, kT7); }
    bool FromCompiledT6(const std::string& bytes, std::string& chunk, std::string& why) { return Convert(bytes, chunk, why, kT6); }
    bool FromCompiledT8(const std::string& bytes, std::string& chunk, std::string& why, const Names* names) { return Convert(bytes, chunk, why, kT8, names); }
}
