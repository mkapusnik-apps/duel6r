#include "RoundSummaryCounter.h"
#include "Font.h"
#include "RoundScoreTable.h"
#include "ScoreSummaryGeometry.h"

namespace Duel6::RoundSummaryCounter {
    static_assert(ScoreSummaryGeometry::BottomSpace >= BottomInset + Height + Clearance);

    int backingWidth(const Font &font, const std::string &text) {
        return font.getTextWidth(text, TextHeight) + 2 * HorizontalPadding;
    }

    void render(Renderer &renderer, const Font &font, const RoundScoreTable::Layout &panel,
                const std::string &text) {
        const int width = backingWidth(font, text);
        const float left = panel.left + (panel.width - width) * 0.5f;
        const int bottom = panel.bottom + BottomInset;
        renderer.setBlendFunc(BlendFunc::None);
        renderer.quadXY(Vector(left, float(bottom)), Vector(width, Height), Color::BLACK);
        font.print(left + HorizontalPadding, bottom + VerticalPadding, 0, Color::WHITE, text, TextHeight);
    }
}
