#ifndef DUEL6_ROUND_SUMMARY_COUNTER_H
#define DUEL6_ROUND_SUMMARY_COUNTER_H

#include <string>

namespace Duel6 {
    class Renderer;
    class Font;
    namespace RoundScoreTable { struct Layout; }

    // Shared finite non-final score panel footer.
    namespace RoundSummaryCounter {
        constexpr int TextHeight = 32, HorizontalPadding = 8, VerticalPadding = 4;
        constexpr int BottomInset = 12, Height = TextHeight + 2 * VerticalPadding, Clearance = 12;

        int backingWidth(const Font &font, const std::string &text);
        void render(Renderer &renderer, const Font &font, const RoundScoreTable::Layout &panel,
                    const std::string &text);
    }
}

#endif
