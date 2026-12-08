#ifndef DUEL6_FINAL_SUMMARY_PRESENTATION_H
#define DUEL6_FINAL_SUMMARY_PRESENTATION_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "Color.h"

namespace Duel6 {
    class Font;
    class Renderer;
}

namespace Duel6::FinalSummaryPresentation {
    enum class Scope { Local, NetworkHost, NetworkGuest };
    enum class Action { ReturnToLobby, EndSession, Leave };
    struct ActionState {
        Action action = Action::Leave;
        bool enabled = true;
        bool focused = false;
        bool pressed = false;
    };
    struct Column {
        std::string heading;
        bool numeric = false;
    };
    struct Row {
        std::vector<std::string> cells;
        bool nested = false;
        // True on team rows EXCEPT the first team. Never on nested players.
        bool teamSeparatorBefore = false;
        std::optional<Color> teamColor;
        // Local ranking supplies life-state colors; historical network names
        // remain neutral. Never derive this from rank or outcome membership.
        Color identityColor{255};
    };
    struct Table {
        std::vector<Column> columns;
        std::vector<Row> rows;
    };
    Table scoreTable();
    struct Model {
        Scope scope = Scope::Local;
        std::uint32_t completedRounds = 0;
        std::uint32_t roundLimit = 0;
        // Supply only cumulative names and score cells, already ordered by the
        // authority. The view does not rank, infer outcomes, or save results.
        Table cumulative;
        std::vector<ActionState> actions;
        bool navigationFocused = false;
        // Preserve local final-wait curtain fade; completed/network uses 200.
        std::uint8_t curtainAlpha = 200;
    };
    // All coordinates, including hit testing, are TOP-LEFT client pixels.
    struct Rect {
        int x = 0, y = 0, width = 0, height = 0;
        bool contains(int px, int py) const;
    };
    struct Layout {
        int width = 0, height = 0;
        Rect panel, title, body, status, footer, roundStatus;
        Rect rows, navigation, horizontalBack, horizontalForward;
    };
    struct Scroll {
        int vertical = 0; // document pixels
        int horizontal = 0; // pixels; navigation advances complete 8px glyphs
    };
    struct ScrollBounds {
        int vertical = 0, horizontal = 0;
        int contentHeight = 0, contentWidth = 0;
        std::size_t totalRows = 0;
        // Include complete-row alignments between the ordinary 18px steps.
        // Both directions follow the same positions, including exact endpoints.
        std::vector<int> verticalPositions{0};
    };
    struct ActionRegion {
        ActionState state;
        Rect bounds;
    };
    struct Command {
        enum class Kind { Fill, Frame, Text };
        Kind kind = Kind::Fill;
        Rect bounds;
        Color color;
        std::string text;
        int size = 16; // text height, or frame line width
    };
    struct Plan {
        Scope scope = Scope::Local;
        Layout layout;
        Scroll scroll;
        ScrollBounds bounds;
        std::vector<ActionRegion> actions;
        std::vector<Command> commands;
    };

    // Font has a fixed half-height glyph advance. UTF-8 clipping in this module
    // uses code-point boundaries and exactly matches Font::getTextWidth.
    Plan compose(const Model &model, int clientWidth, int clientHeight, Scroll requested = {});
    // Same table in top-left logical menu coordinates, without final-screen chrome.
    Plan composeLobbyTable(const Table &table, Rect viewport, Scroll requested);
    // Page within the rendered row viewport, including the space used by team separators.
    void pageLobbyTable(Scroll &scroll, const Plan &plan, bool forward);
    // Draw only the commands, under the caller's existing menu transform.
    void renderCommands(Renderer &renderer, const Font &font, const Plan &plan, int canvasHeight);
    // Caller renders the full retained arena first (without an extra curtain,
    // ranking, final counter or outcome messages), then uses client orthographic
    // projection. No buffers are cleared. The plan owns ALL final-screen chrome.
    // Depth test/write are disabled for overlay and matrices restored afterward.
    // Depth writes are reenabled (including for the next buffer clear); callers
    // explicitly select depth testing before their next 3D pass.
    void render(Renderer &renderer, const Font &font, const Plan &plan);
    std::optional<Action> hitAction(const Plan &plan, int clientX, int clientY);

    enum class LocalInput { PageUp, PageDown, Wheel, Other };
    struct LocalNavigation {
        LocalInput input = LocalInput::Other;
        bool completed = false;
        bool consoleOwnsInput = false;
        bool shift = false;
        int pointerX = 0, pointerY = 0;
        int wheelY = 0; // positive = preceding/up/left
    };
    // Returns input consumption, not whether an offset changed. Never consumes
    // unrelated keys, final-wait inputs, console input or wheel outside the body.
    bool navigateLocal(Scroll &scroll, const Plan &plan, const LocalNavigation &input);
    // Shared bounded movement for EXISTING bindings: vertical steps are at most
    // 18px and stop at complete-row alignments; horizontal units are 8px glyphs.
    // Page movement remains eight vertical steps.
    // Caller retains focus traversal, pointer ownership, confirms and controller.
    void move(Scroll &scroll, const ScrollBounds &bounds, int rows, int columns);
}

#endif
