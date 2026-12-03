#ifndef DUEL6_ROUND_SUMMARY_COUNTER_H
#define DUEL6_ROUND_SUMMARY_COUNTER_H

#include <cstdint>
#include <string>

namespace Duel6 {
    class Renderer;
    class Font;
    namespace RoundScoreTable { struct Layout; }

    namespace RoundStatusStrip {
        std::string nextLabel(std::uint64_t seconds);
        int contentWidth(const Font &font, const std::string &progress, const std::string &next);
        void render(Renderer &renderer, const Font &font, const RoundScoreTable::Layout &panel,
                    const std::string &progress, const std::string &next, bool fitLocalProgress = false);
    }
}

#endif
