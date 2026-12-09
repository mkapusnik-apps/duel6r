#ifndef DUEL6_ARENAROUNDCOUNTER_H
#define DUEL6_ARENAROUNDCOUNTER_H

#include "Font.h"

namespace Duel6::ArenaRoundCounter {
    inline void render(Renderer &renderer, const Font &font, Int32 clientWidth, Int32 clientHeight,
                       Int32 currentRound, Int32 roundLimit) {
        constexpr Int32 width = 134;
        const Int32 x = clientWidth / 2 - width / 2;
        const Int32 y = clientHeight - 20;

        renderer.quadXY(Vector(x - 1, y - 1), Vector(width + 2, 18), Color::BLACK);
        font.print(x + 8, y, Color::WHITE, Format("Rounds: {0,3}|{1,3}") << currentRound << roundLimit);
    }
}

#endif
