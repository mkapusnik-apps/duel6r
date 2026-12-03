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
                const std::string &progress, const std::string &next) {
        const int left = panel.left - StripOverhang;
        const int width = panel.width + 2 * StripOverhang;
        const int bottom = panel.bottom + StatusBottomInset;
        renderer.setBlendFunc(BlendFunc::None);
        renderer.quadXY(Vector(left, bottom), Vector(width, StripHeight), Color::BLUE);
        const auto label = [&](const std::string &text, bool right) {
            const int x = statusLabelLeft(left, width, font.getTextWidth(text, StatusTextHeight), right);
            font.print(x, bottom + StatusTextInset, 0, Color::WHITE, text, StatusTextHeight);
        };
        label(progress, false);
        label(next, true);
    }
}
