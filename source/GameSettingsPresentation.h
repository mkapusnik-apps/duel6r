#pragma once

namespace Duel6::GameSettingsPresentation {
    // The Local Play stack ends at Rounds; the lobby appends the two level rows.
    enum class Row {
        Mode, Teams, FriendlyFire, Assistance, QuickLiquid, BurnableTrees, Rounds, LevelPlan, Level
    };

    constexpr int StackPitch = 28;
    constexpr int CheckboxSize = 16;
    constexpr int CheckboxLabelOffset = 32;

    constexpr bool visible(Row row, bool team) {
        return team || (row != Row::Teams && row != Row::FriendlyFire);
    }

    constexpr int stackIndex(Row row, bool team) {
        return static_cast<int>(row) - (!team && row > Row::FriendlyFire ? 2 : 0);
    }

    constexpr int stackY(Row row, bool team, int firstY) {
        return firstY - stackIndex(row, team) * StackPitch;
    }

    constexpr bool isToggle(Row row) {
        return row >= Row::FriendlyFire && row <= Row::BurnableTrees;
    }
}
