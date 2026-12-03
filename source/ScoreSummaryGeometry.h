#ifndef DUEL6_SCORE_SUMMARY_GEOMETRY_H
#define DUEL6_SCORE_SUMMARY_GEOMETRY_H

namespace Duel6::ScoreSummaryGeometry {
    // Actual OVER-02 geometry, shared without importing live ranking/state.
    constexpr int SidePadding = 16;
    constexpr int BaseHeight = 160;
    constexpr int StripTop = 28, StripHeight = 36, StripOverhang = 5;
    constexpr int CaptionTop = 32, ColumnsTop = 64, FirstRowTop = 96;
    constexpr int BottomSpace = 64;
    constexpr int StatusBottomInset = 12, StatusClearance = 12, StatusTextHeight = 32;
    constexpr int StatusTextInset = (StripHeight - StatusTextHeight) / 2;
    static_assert(BottomSpace >= StatusBottomInset + StripHeight + StatusClearance);

    inline int statusContentWidth(int widestLabel) {
        return 2 * (widestLabel + 2 * 8) - 2 * (SidePadding + StripOverhang);
    }

    inline int statusLabelLeft(int stripLeft, int stripWidth, int labelWidth, bool right) {
        return stripLeft + ((right ? 3 : 1) * stripWidth - 2 * labelWidth) / 4;
    }

    struct Frame {
        int left, top, width, height;
    };

    inline Frame centered(int tableWidth, int rowHeight, int clientWidth, int clientHeight) {
        const int width = tableWidth + 2 * SidePadding;
        const int height = BaseHeight + rowHeight;
        return {clientWidth / 2 - tableWidth / 2 - SidePadding,
                (clientHeight - height) / 2, width, height};
    }
}

#endif
