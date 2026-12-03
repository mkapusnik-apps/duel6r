#ifndef DUEL6_SCORE_SUMMARY_GEOMETRY_H
#define DUEL6_SCORE_SUMMARY_GEOMETRY_H

#include <algorithm>

namespace Duel6::ScoreSummaryGeometry {
    // Actual OVER-02 geometry, shared without importing live ranking/state.
    constexpr int SidePadding = 16;
    constexpr int BaseHeight = 160;
    constexpr int StripTop = 28, StripHeight = 36, StripOverhang = 5;
    constexpr int CaptionTop = 32, ColumnsTop = 64, FirstRowTop = 96;
    constexpr int BottomSpace = 64;
    constexpr int StatusBottomInset = 12, StatusClearance = 12, StatusTextHeight = 32;
    constexpr int StatusLabelPadding = 8, StatusClientClearance = 16;
    constexpr int StripExtraWidth = 2 * (SidePadding + StripOverhang);
    static_assert(BottomSpace >= StatusBottomInset + StripHeight + StatusClearance);

    inline int statusContentWidth(int widestLabel) {
        return 2 * (widestLabel + 2 * StatusLabelPadding) - StripExtraWidth;
    }

    inline int maximumStatusContentWidth(int clientWidth) {
        return clientWidth - 2 * StatusClientClearance - StripExtraWidth;
    }

    inline int statusTextInset(int height) {
        return (StripHeight - height) / 2;
    }

    inline int statusLabelLeft(int stripLeft, int stripWidth, int labelWidth, bool right, bool nearestPixel = false) {
        return stripLeft + ((right ? 3 : 1) * stripWidth - 2 * labelWidth + (nearestPixel ? 2 : 0)) / 4;
    }

    struct StatusLabel {
        int leftInset, height;
    };

    inline StatusLabel fitLocalRoundsLabel(int stripWidth, int characters) {
        // The font advances by half the text height per glyph. Use doubled
        // widths so an odd height cannot round a half-pixel past the padding.
        const int height = std::clamp((stripWidth - 4 * StatusLabelPadding) / characters,
                                      1, StatusTextHeight);
        const int remaining = stripWidth - characters * height;
        // Keep the original placement at 32px; snap a scaled label to the
        // nearest pixel without losing either side's 8px clearance.
        return {(remaining + (height < StatusTextHeight ? 2 : 0)) / 4, height};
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
