# T7: the script files

## Damage in the decompiled scripts

The extracted scripts are decompiled and some lost code. `Mend` in `src/games/t7/t7.cpp` repairs them while loading, only in the `CODLUI_STOCK_SCRIPTS` folders, never in a map's own Lua. Line numbers stay.

- `f12_local3` belongs to the file's 12th function. A name used without its `local`, or after the block that declares it, is declared at that function's head.
- An empty `if` inside a loop was a `break`.
- `Dvar[x].get( lost[x] )` is `Dvar[x]:get()`.
- `x = a and b or c` lost the `else` around what follows it.
- `x = a and "b" or c` became `if not a or not "b" then local x = c end`, "b" is lost when it is a text or a number. Three places, two of them are the scores of the round end banner.
- `LUI.UIList.gainFocus` is empty in every dump, `__gainListFocus` in the prelude stands in for it.
- A menu named `JumpScare-Tomb` was written as a field. It becomes `["JumpScare-Tomb"]`.
- `LuaEnums` reads a field of its own table before the table exists. The field gets the value.
- The perk lists lost an `else`: an owned perk was added and removed in the same pass.
- Three queues of messages lost an `else` (`T7Hud.lua`, `ToastNotification.lua`, `ZmNotifBGB_ContainerFactory.lua`): a second message while one plays was an error. The compiled script has the jump.
- The scorestreak meter (`ScrStk_Container.lua`) lost the brackets of `(i + max - 1) % max`, a `break`, and the body of an `if` came out behind it. Repaired after the compiled script.
- An inner function got the parameter names of the outer one. In the queue of notices `element` then means the medal and not the queue, and a medal never goes away.

## Compiled scripts

`src/games/t7/compiled.cpp` turns a map's `.luac` into a Lua 5.1 chunk, instruction by instruction, and the bundled Lua runs it.

- A `.lua` beside the `.luac` wins.
- Header: `1B 4C 75 61 51 0E 01 04 08 04 04 00`, 2 bytes, int 13, then 13 of (int id, int length, name).
- Function: int upvalues, int parameters, byte flags (2 = vararg), int registers, u64 instruction count, align 4, instructions, int constant count, constants, int debug, int child count, children.
- Constants: 0 nil, 1 bool, 3 float32, 4 string (u64 length with the 0). 2 and 11 are 64 bit and refused.
- Debug: 1 = stripped, then a 4 byte hash. Anything else is full debug info, no sample to test with.
- Instruction: opcode bits 25-31, A 0-7, C 8-16 (0x100 = constant), B 17-24, Bx 8-24, a jump is Bx - 0xFFFF, SETLIST writes 50 a time.
- `DATA` (84) after `CLOSURE` stands for the upvalues, one each: A 1 = local register, 2 = the parent's upvalue, index in Bx.
- Refused: INTRINSIC (31-36), struct and typed slot instructions (83 and up).
- Numbers are 32 bit, so a compiled 698.39 reads 698.39398.
- Safety: every count and index is checked, the chunk goes through Lua's own checker, same sandbox and time limit as source. Scripts cannot load compiled chunks themselves.

## The same format in Black Ops II and 4

`FromCompiledT6` and `FromCompiledT8` in the same file read them. Black Ops 4 runs in the library, see `t8.md`. For Black Ops II only the reader exists.

| | Black Ops II (`t6`) | Black Ops III (`t7`) | Black Ops 4 (`t8`) |
| - | ------------------- | -------------------- | ------------------ |
| Header byte 5 | `0D` | `0E` | `0E` |
| Header byte 8, size of a length | 4 | 8 | 8 |
| Listed types | 13 | 13 | 14 |
| Bit operators | none, every opcode from 60 up is 8 lower | yes | yes |
| Constant 13 | none | none | a 64 bit name hash |

- A name hash is FNV-1a 64 of the lowercase name without its top bit.
- A name hash becomes the text `x64_` and 16 hex digits.
- `NEWTABLE` holds how many listed (B) and named (C) fields the constructor had, as Lua's floating byte.
- The Black Ops II reader was checked with one script.
