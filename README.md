# CodLui

Runs and draws the Lua HUDs (LUI) of Call of Duty games outside the game: the real scripts, laid out, animated and drawn the way the engine does it. For editors, previews and tools.

| Label | Game | State |
| ----- | ---- | ----- |
| `t7` | Black Ops III | works: all 13 stock HUDs, scoreboard, minimap, markers in the world, messages, kill feed, scorestreaks, the end of a match, compiled scripts |
| `t8` | Black Ops 4 | zombies HUD runs and draws, checked against screenshots |
| `t9` | Black Ops Cold War | zombies and multiplayer HUD run from decompiled scripts and draw, each checked against a screenshot |

**No game files are in here.** You need your own copy of the game and its extracted scripts, pictures and fonts.

## Build

Visual Studio with C++, then `build.bat`. It makes `codlui.dll`, `codlui.lib`, `codlui_static.lib` and the tests in `build\`. Windows x64, Direct3D 11.

`package.bat` makes the release zip in `dist\`: DLL, both libraries, headers, docs, example.

## Use

```c
CodLui* ui = codlui_create("t7", "zm_mymap");
codlui_add_folder(ui, CODLUI_ROOT, game);
codlui_add_folder(ui, CODLUI_SCRIPTS, my_map);
codlui_add_folder(ui, CODLUI_STOCK_SCRIPTS, extracted_scripts);
codlui_add_folder(ui, CODLUI_IMAGES, extracted_pictures);
codlui_add_folder(ui, CODLUI_FONTS, extracted_fonts);
if (!codlui_start(ui, device) || !codlui_require(ui, "ui.uieditor.menus.hud.T7Hud_zm_factory") || !codlui_show(ui, "T7Hud_zm_factory"))
    puts(codlui_error(ui));

codlui_set_number(ui, "currentWeapon.ammoInClip", 7);
codlui_tick(ui, 16.7f);
codlui_draw(ui, context, 0, 0, 1920, 1080);
```

`tests/example.cpp` is a whole program. The static library is the same interface with `CODLUI_STATIC` defined, or the C++ classes through `codlui.hpp`.

## Which file

| File | For |
| ---- | --- |
| `codlui.dll` + `codlui.lib` | any compiler and language, through `codlui.h` |
| `codlui_static.lib` | Visual Studio at least as new as the one that built it, `/MT`, with `CODLUI_STATIC` defined. For your own build use the source as a submodule |

A program that ships CodLui ships `LICENSE` and the notices of `THIRD_PARTY.md` with it.

## Docs

- `docs/runtime.md`: the parts, the order of calls, what the host has to feed, adding a game
- `docs/t7.md`: how Black Ops III's LUI works
- `docs/t7-scripts.md`: the compiled script format, also of Black Ops II and 4, and the repairs of decompiled ones
- `docs/t8.md`, `docs/t9.md`: what is different in Black Ops 4 and Cold War
- `docs/t9-scripts.md`: the compiled script format of Black Ops Cold War

## License

MIT, see `LICENSE`. The bundled Lua and FreeType keep their own, see `THIRD_PARTY.md`.

Not affiliated with Activision or Treyarch.
