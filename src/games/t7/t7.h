#pragma once
#include "../../core/game.h"
#include <cstdint>
#include <unordered_map>

namespace codlui::t7
{
    bool IsCompiled(const std::string& bytes);
    // The game's compiled script as a Lua 5.1 chunk. Facts: docs/t7-scripts.md "Compiled scripts".
    bool FromCompiled(const std::string& bytes, std::string& chunk, std::string& why);
    // The same format with 32 bit sizes and no bit operators, Black Ops II.
    bool FromCompiledT6(const std::string& bytes, std::string& chunk, std::string& why);
    // The same format with name hashes, Black Ops 4. A hash becomes its name, or the text x64_ and 16 digits.
    using Names = std::unordered_map<uint64_t, std::string>;
    bool FromCompiledT8(const std::string& bytes, std::string& chunk, std::string& why, const Names* names = nullptr);
    std::string Prelude();

    Material Shaded(const std::string& name);
    std::unique_ptr<Pictures> OpenPictures(const std::wstring& root, const std::vector<std::wstring>& folders);
    std::vector<std::wstring> FontFiles(const Painter& painter, const std::string& name);
}
