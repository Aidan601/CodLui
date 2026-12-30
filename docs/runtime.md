# The runtime

## Parts

| Folder | Job |
| ------ | --- |
| `include/codlui.h` | the C interface of the DLL and the static library |
| `include/codlui.hpp` | the C++ classes, for programs that link the static library |
| `src/core/ui.cpp` | Lua state, elements, layout, animation, models, events, the list of things to draw |
| `src/core/prelude.inl` | Lua every game gets: `require`, `Dvar`, stand-ins for engine functions nobody wrote |
| `src/core/paint.cpp` | Direct3D 11 drawing: pictures, text, material effects, groups |
| `src/core/game.h` | what the core asks of a game |
| `src/games/t7/` | Black Ops III: engine models and functions, load order, script repairs, compiled scripts, enums, pictures, fonts, materials |
| `src/games/t8/` | Black Ops 4: hashes and names, items, weapons, materials, stand-ins for its engine functions |
| `src/games/t9/` | Black Ops Cold War: load order, data sources, icons and keys in texts, stand-ins for its engine functions. Materials are those of `t8` |

## Adding a game

1. A folder `src/games/<name>` that fills a `Game` (see `game.h`), and its function in `game.h` and `games.cpp`.
2. `docs/<name>.md` with the facts, measured or read, and which of the two.
3. The layout, animation and text rules in the core were measured in Black Ops III only. Where another game differs, the rule moves from the core into `Game`.

`isZombies`, `cell`, `tint` and `grain` are in `Game` because Black Ops III needed them. They are the first to change when a second game does not fit.

What Black Ops 4 added to `Game`:

| Field | Job |
| ----- | --- |
| `file` | a script's file when it is not the module's path |
| `globals` | like `models`, under the global model |
| `height` | units of a screen, top to bottom |
| `keys` | command and key, before the usual ones |
| `hashed` | the hash a text's name is listed under |
| `afterShow` | Lua that runs once a menu is on the screen |
| `textUp` | added to a text's size in pixels before it is cut to a whole number |
| `lastSpace` | aligning counts the letter spacing after the last letter |
| `cut` | begins the event of an animation that was ended early |

What Black Ops Cold War added to the core, without effect on the others:

| Part | Job |
| ---- | --- |
| `Element::fontHeight` | size of the letters apart from the box, 0 means the box |
| `Element::tracks` | animations of single properties, `beginAnimation` takes the property as its last argument |
| tween 4 | keeps the old value and jumps at the end, beside the types 0 to 3 of `t7.md` |
| `Element::tidy` | a list whose invisible items take no space, the others only what they show |
| `Element::backed` | such a list whose first item lies behind the others |
| `Game::others` | fonts for letters that a text's own font lacks |
| `Game::icon` | the picture of a `^BNAME^` in a text, and the back of a key when the name is empty |
| `Game::drop` | how much lower a font's letters sit, in heights of the line |
| `Game::zoom` | share of an element's zoom that shows |
| `Game::data` | the engine's own data of a name as Lua, the prelude asks with `__data(name)`. Cold War: a script bundle by its name, `objective:<name>`, `list:<name>` for a list of bundles, `name:<text>` for the hash of a text as the scripts spell it, `hash:<hash><text>` for a hash that goes on over a text |
| `Element::GameMinutes`, `GameSeconds` | the halves of the match clock |
| `Game::light` | mixes what shows through as light. Needs a target of one sample and 8 bits a color, others are mixed as before |

`Painter::lines` is the height of the screen text is measured for, 1080 unless set. The picture may have any size.

## Order

1. `codlui_create`, folders, settings, callbacks.
2. `codlui_start` loads the game's LUI library.
3. `codlui_require` the HUD's script. Create the models the game would have by now, with their first values.
4. `codlui_show`. A menu built before a model exists never hears of it, `Engine.GetModel` gives nil.
5. The weapon's models first, then the visibility bits and `hudItems.playerSpawned`, see `t7.md`.
6. `codlui_tick` and `codlui_draw` each frame, `codlui_set_*` when something changes.

A script that does not run is taken from the next folder that has it. The print callback gets a line that names it and says why.

## What the host works out

Some engine functions answer from the weapon or the match, which a HUD library does not know. The host writes these models:

| Function | Model |
| -------- | ----- |
| `IsAmmoClipLow`, `IsDWAmmoClipLow` | `host.clipLow`, `host.clipLowLeft` (bool) |
| `IsUnlimitedAmmoWeapon` | `host.unlimited` (bool) |
| `IsWeaponType` | `host.weaponType` (text) |
| bomb timers | `host.bombA`, `host.bombB` (server time in ms) |
| flags and their markers, Cold War | `host.objective0` to `host.objective7`, see `t9.md` |
| the minimap, Black Ops III | `host.map`, `host.spot0` to `host.spot15`, `host.mark0` to `host.mark15`, see `t7.md` |
| flags and their markers, Black Ops III | `host.objective0` to `host.objective7`, `host.ads`, see `t7.md` |
| downed players, Black Ops III | `host.down0` to `host.down3`, see `t7.md` |
| the round minimap, Cold War | `host.map`, `host.spot0` to `host.spot15`, see `t9.md` |
| a line of the kill feed, Cold War | `host.kill`, see `t9.md` |

- `startround` is a setting. Without it the round counter treats round 1 as a later one.
- The stock ammo widget shows no numbers until `currentWeapon.equippedWeaponReference` and `currentWeapon.weapon` are set.

## Pictures and text

- A picture name is an image of the game's `gdt.db`, a png of the image folders (also with `i_` in front), or a material whose colour map is one.
- Pictures are read on a thread of their own, a new one shows a moment later. `codlui_wait_for_pictures` reads them while drawing.
- Letters go through the bundled FreeType 2.5.0.1, the game's version. Other versions give other widths.
- Letter widths are made for a 1080 line screen and scaled, so any size breaks lines like the game does.
- The colour fringe needs two pictures of the game in an image folder: `t7_hud_color_grad` and `img_t7_hud_noise_urand`. Without them there is no tint and no grain.

## Groups

- `setRFTMaterial` draws the children into a texture of their own (`Item::into`), then that picture with the material (`Item::of`). Inner groups have higher numbers.
- Sizes are rounded up to 128 pixels and the textures are kept while something of that size is drawn.
- `HoldsGroup`: a group that holds another visible group shows without its own effect. Measured, the cause in the engine was not found.
- The material that blurs the scene copies the picture as it is before the HUD.

## Safety

A map's scripts are not trusted: no files, no processes, no `debug`, no loading of compiled chunks, and a call is stopped after 4 seconds. The time it takes to read scripts does not count.

## Debugger

`src/core/debug.h`: `codlui::Debugger` for programs that link the static library. Set `Ui::debugger` before `Open`, it has to live longer than the `Ui`. An editor attaches over the Debug Adapter Protocol: breakpoints, steps, call stack, variables, stops on script errors.

- `Listen( port )` waits on `127.0.0.1`. A host with its own connection sets `say` and `poll` instead, hands each request to `Ask` and calls `Gone` when the editor leaves. `first` moves all ids, for a second debugger in the same session.
- `mine` says which files are the map's own: errors there stop by default. `idle` is called while the scripts are held, false lets them go until the next `Open`.
- Without an editor there is no line hook, only the hook of the time limit. With one, a hook per line only while a breakpoint or a step needs it.
- One hook serves the time limit and the debugger. The limit stands still while the scripts are held.
- Conditions, hit counts (`5`, `>= 5`, `% 5`) and log points (`{expression}`) work. Expressions run as Lua without breakpoints, a second at most.
- Scopes: locals, upvalues, models, globals. An element shows its fields and children.
- A script that `game.mend` repaired has other lines than its file: the editor gets the repaired text from the session. Compiled scripts have no lines.
- TRAP: a file's path is compared as it is on disk. That costs a file access, so it is worked out once when the file loads.

## Tests

| Program | Use |
| ------- | --- |
| `apitest` | the C interface, needs no game files |
| `example` | a HUD through the DLL, one frame as a bmp |
| `hudtest` | a HUD through the static library with every item, font and error listed |
| `debugtest` | the debugger, driven by `python tests/daptest.py` as an editor would |
| `luactest` | `load <files>`, `pair <luac> <lua>`, `fuzz <seconds> <seed> <files>` for compiled scripts |

`-DCODLUI_ASAN=ON` builds everything with AddressSanitizer, for `luactest fuzz`.

## Not there

Black Ops 4: markers in the world. Black Ops III: emblems and portraits of players, screens on models in the world.
