#pragma once
#include "../../core/game.h"

namespace codlui::t7
{
    bool IsCompiled(const std::string& bytes);
    // The game's compiled script as a Lua 5.1 chunk. Facts: docs/t7-scripts.md "Compiled scripts".
    bool FromCompiled(const std::string& bytes, std::string& chunk, std::string& why);

    Material Shaded(const std::string& name);
    std::unique_ptr<Pictures> OpenPictures(const std::wstring& root, const std::vector<std::wstring>& folders);
    std::vector<std::wstring> FontFiles(const Painter& painter, const std::string& name);
}
