#include "RoundSummaryCounter.h"
#include "Font.h"
#include "RoundScoreTable.h"
#include "ScoreSummaryGeometry.h"
#include <algorithm>

namespace Duel6::RoundStatusStrip {
    using namespace ScoreSummaryGeometry;

    std::string nextLabel(std::uint64_t seconds) {
        return "Next in " + std::to_string(std::max<std::uint64_t>(1, seconds)) + "s";
    }

    int contentWidth(const Font &font, const std::string &progress, const std::string &next) {
        return statusContentWidth(std::max(font.getTextWidth(progress, StatusTextHeight),
                                           font.getTextWidth(next, StatusTextHeight)));
    }

    void render(Renderer &renderer, const Font &font, const RoundScoreTable::Layout &panel,
                const std::string &progress, const std::string &next, bool fitLocalProgress) {
        const int left = panel.left - StripOverhang;
        const int width = panel.width + 2 * StripOverhang;
        const int bottom = panel.bottom + StatusBottomInset;
        renderer.setBlendFunc(BlendFunc::None);
        renderer.quadXY(Vector(left, bottom), Vector(width, StripHeight), Color::BLUE);
        const auto rounds = fitLocalProgress ? fitLocalRoundsLabel(width, static_cast<int>(progress.size()))
                : StatusLabel{statusLabelLeft(0, width, font.getTextWidth(progress, StatusTextHeight), false),
                              StatusTextHeight};
        font.print(left + rounds.leftInset, bottom + statusTextInset(rounds.height),
                   0, Color::WHITE, progress, rounds.height);
        font.print(statusLabelLeft(left, width, font.getTextWidth(next, StatusTextHeight), true,
                                   rounds.height < StatusTextHeight),
                   bottom + statusTextInset(StatusTextHeight), 0, Color::WHITE, next, StatusTextHeight);
    }
}
