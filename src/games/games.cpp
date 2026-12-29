#include "../core/game.h"

namespace codlui
{
    const Game* FindGame(const std::string& name) { for (const Game* g : { &T7(), &T8(), &T9() }) if (name == g->name) return g; return nullptr; }
}
