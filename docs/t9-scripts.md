# T9: the script files

Black Ops Cold War runs LuaJIT, not Havok Script. The library does not read it yet.

- The file is LuaJIT 2.1 bytecode with version byte `82`.
- Header flags `18`: two slot frames, and the function names are stripped.
- Opcode 40 is new and loads a name hash. Every later opcode is one higher than in LuaJIT 2.1.
- Constant type 4 is a name hash: two ULEB128 numbers, the high half first. Texts start at type 6 instead of 5.
- A name hash is FNV-1a 64 of the lowercase name without its top bit, as in Black Ops 4.
- LuaJIT's compiler tests a name hash like a value that is not constant, so `a and hash or b` keeps its test.
- File names are hashes too.

# T9: where the interface's assets are

Layouts in an unpacked zone. Numbers are bytes, pointers are 8.

| Asset | Size | Layout |
| ----- | ---- | ------ |
| `luafile` | 24 | hash, length, pointer |
| `ttf` | 112 | hash, a second hash, size in the high half, pointer. The data is in `core_ui` and `en_core_ui` |
| `image` | 208 | hash. Small picture: pointer `28`, size `98`, format `9C`, width and height `A0`, `A2`. Large picture: pointer `30` (offsets in hex) |
| `fonticon` | 32 | hash, two counts, pointer to entries of 32: djb2 of the name, 4 unknown, image, 4 unknown, width and height as floats |
| `localizeentry` | 16 | pointer to the text, hash of its key. English is in the `en_` zones |
| `uimodeldatastruct` | 80 | the definition of a data source, fields of 32: kind, flags, name, the source inside |
| `scriptbundle` | 48 | key, category, count and pointer to entries, count and pointer to lists of nested bundles |
| `objective` | 352 | hash of the name, offsets `10`, `14`, `18`, clamp `22`, pointer to the picture `C0`, hash of the text `C8`, count `118` and pointer `120` to entries like those of a script bundle. Numbers are hex |
| `weapon` | 6424 | field upgrade ready `CD8`, used up `CE0`, HUD picture `D88`, kill feed picture `EE0` (offsets in hex) |
| `scriptbundlelist` | 24 | hash of the name, a number, count, pointer to an array of pointers to script bundles |

- Most texts are scrambled: a mark of `80` to `BF`, one byte, the length, the bytes. The mark picks one of 64 ways, a text without such a mark is plain.
- An entry of a script bundle has 32 bytes: name hash, value hash, djb2 of the name, index of a text, kind, value. Kinds: 0 text, 1, 17 and 18 hash (17 a picture, 18 a text's key), 2 whole number, 3 float.
- A list of nested bundles is name, hash, count, pointer. The nested ones follow in the file, depth first.
- The texts of the bundles are in a table of the zone: count at 0, pointers at `28` (hex), then the texts, scrambled like the others. Their length counts the ending 0.

# Games without Lua

World at War (`t4`) and Black Ops (`t5`) hold no Lua. Their menus and HUD are `.menu` files.
