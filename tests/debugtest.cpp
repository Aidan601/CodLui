// A HUD without a game for tests/daptest.py: debugtest <port> <folder of own scripts> <folder of stock scripts> <seconds>
#include <codlui.hpp>
#include <cstdio>
#include <cstdlib>
#include <windows.h>

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0); if (argc < 5) { printf("debugtest <port> <own> <stock> <seconds>\n"); return 2; }
    codlui::Game game = codlui::T7(); game.start = [](codlui::Ui&, std::string&) { return true; };
    game.mend = [](std::string& text) { if (text.compare(0, 8, "-- moved") == 0) text.insert(0, "-- repaired\n"); };
    codlui::Debugger debugger; std::string error, out; if (!debugger.Listen(atoi(argv[1]), error)) { printf("%s\n", error.c_str()); return 1; }
    const ULONGLONG end = GetTickCount64() + ULONGLONG(atoi(argv[4])) * 1000; debugger.idle = [&] { Sleep(1); return GetTickCount64() < end; };
    for (int run = 0; GetTickCount64() < end; ++run)
    {
        while (!debugger.Ready() && GetTickCount64() < end) { debugger.Poll(); Sleep(1); }
        codlui::Ui ui(game); ui.patience = 300; ui.map = "zm_test"; ui.roots = { argv[2] }; ui.stock = { argv[3] }; ui.debugger = &debugger;
        if (!ui.Open(error)) { printf("open: %s\n", error.c_str()); return 1; }
        ui.Require("ui.test"); printf("run %d, %zu errors\n", run, ui.Errors().size());
        for (int i = 1; debugger.Ready() && GetTickCount64() < end; ++i) { debugger.Poll(); ui.Set("test.count", i); ui.Tick(10); Sleep(10); }
        ui.Run("return total", out); printf("total %s, %zu errors\n", out.c_str(), ui.Errors().size()); for (const auto& e : ui.Errors()) printf("  %.200s\n", e.c_str());
    }
    return 0;
}
