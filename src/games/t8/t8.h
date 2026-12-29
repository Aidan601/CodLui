// What Black Ops Cold War shares with Black Ops 4.
#pragma once
#include "../t7/t7.h"

namespace codlui::t8
{
    std::string Prelude();
    std::string File(const std::string& module);
    std::string Hashed(const std::string& name);            // x64_ and 16 digits
    bool Known(uint64_t hash, std::string& name);           // from names.csv
    void ReadNames(const std::string& folder);
    void AddNames(const char* const* names);                // ends with nullptr, a known one stays
    void ReadItems(Ui& ui, const std::string& folder);
    void ReadWeapons(Ui& ui, const std::string& folder);
    bool Zombies(const std::string& map);

    Material Shaded(const std::string& name);
    std::unique_ptr<Pictures> OpenPictures(const std::wstring& root, const std::vector<std::wstring>& folders);
    std::vector<std::wstring> FontFiles(const Painter& painter, const std::string& name);
}
