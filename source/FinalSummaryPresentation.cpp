#include "FinalSummaryPresentation.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include "Font.h"
#include "renderer/Renderer.h"
#include "ScoreSummaryGeometry.h"

namespace Duel6::FinalSummaryPresentation {
    namespace {
        constexpr int Glyph = 8, Pitch = 18, ScoreHeight = 32, NavigationHeight = 36;
        constexpr int LobbyTextHeight = 16, LobbyNavigationHeight = 22, LobbyNavigationGap = 6;
        const Color White(255), Black(0), Header(0, 0, 255);

        std::vector<std::size_t> boundaries(const std::string &text) {
            std::vector<std::size_t> result;
            for (std::size_t i = 0; i < text.size(); ++i)
                if ((static_cast<unsigned char>(text[i]) & 0xc0) != 0x80) result.push_back(i);
            result.push_back(text.size());
            return result;
        }

        int textWidth(const std::string &text, int height = 16) {
            return static_cast<int>(boundaries(text).size() - 1) * height / 2;
        }

        void fill(Plan &plan, Rect rect, Color color) {
            if (rect.width > 0 && rect.height > 0)
                plan.commands.push_back({Command::Kind::Fill, rect, color, {}, 0});
        }

        void frame(Plan &plan, Rect rect, Color color, int width = 2) {
            plan.commands.push_back({Command::Kind::Frame, rect, color, {}, width});
        }

        void text(Plan &plan, int x, int y, const std::string &value, int height = 16, Color color = White) {
            if (!value.empty()) plan.commands.push_back({Command::Kind::Text,
                    {x, y, textWidth(value, height), height}, color, value, height});
        }

        // Clip whole glyphs, never bytes. We intentionally do NOT add ellipses:
        // horizontal navigation reveals the original complete cell verbatim.
        void clippedText(Plan &plan, int x, int y, const std::string &value, const Rect &clip,
                         int height = 16, Color color = White) {
            if (y < clip.y || y + height > clip.y + clip.height) return;
            const int glyph = height / 2;
            const auto offsets = boundaries(value);
            const int count = static_cast<int>(offsets.size()) - 1;
            const int first = std::clamp((clip.x - x + glyph - 1) / glyph, 0, count);
            const int end = std::clamp((clip.x + clip.width - x) / glyph, first, count);
            text(plan, x + first * glyph, y, value.substr(offsets[first], offsets[end] - offsets[first]), height, color);
        }

        Rect intersection(Rect a, Rect b) {
            const int right = std::min(a.x + a.width, b.x + b.width);
            const int bottom = std::min(a.y + a.height, b.y + b.height);
            a.x = std::max(a.x, b.x); a.y = std::max(a.y, b.y);
            a.width = std::max(0, right - a.x); a.height = std::max(0, bottom - a.y);
            return a;
        }

        int scoreColumnWidth(const std::string &heading, bool lobby) {
            if (lobby) {
                if (heading == "K" || heading == "A" || heading == "D") return 56;
                if (heading == "K/D") return 72;
                if (heading == "PTS") return 80;
                return 0;
            }
            if (heading == "K" || heading == "A" || heading == "D") return 64;
            if (heading == "K/D") return 96;
            if (heading == "PTS") return 80;
            return 0;
        }

        int scoreHeadingInset(const std::string &heading) {
            if (heading == "K" || heading == "K/D") return 16;
            if (heading == "A" || heading == "D") return 32;
            return 0;
        }

        struct MeasuredTable {
            std::vector<int> widths;
            std::vector<int> rowTops;
            int height = ScoreHeight, width = 0;
        };

        MeasuredTable measure(const Table &table, int minimumWidth = 0, bool lobby = false) {
            const int height = lobby ? LobbyTextHeight : ScoreHeight;
            MeasuredTable measured;
            measured.height = lobby ? Pitch : ScoreHeight;
            for (std::size_t i = 0; i < table.columns.size(); ++i) {
                const auto &column = table.columns[i];
                measured.widths.push_back(std::max(column.numeric ? scoreColumnWidth(column.heading, lobby) : 0,
                        textWidth(column.heading, height) + (i == 0 ? 48 : 16)));
            }
            for (const auto &row: table.rows) {
                if (row.teamSeparatorBefore) measured.height += 8;
                measured.rowTops.push_back(measured.height);
                measured.height += lobby ? Pitch : ScoreHeight;
                for (std::size_t i = 0; i < row.cells.size() && i < measured.widths.size(); ++i) {
                    measured.widths[i] = std::max(measured.widths[i],
                            textWidth(row.cells[i], height) + (i == 0 ? 48 : 16));
                }
            }
            for (int width: measured.widths) measured.width += width;
            if (lobby && !measured.widths.empty() && measured.width < minimumWidth) {
                measured.widths.front() += minimumWidth - measured.width;
                measured.width = minimumWidth;
            }
            if (!lobby) measured.width = std::max(measured.width, textWidth("---SCORE---", ScoreHeight));
            return measured;
        }

        const char *caption(Action action) {
            switch (action) {
                case Action::ReturnToLobby: return "Return to lobby";
                case Action::EndSession: return "End session";
                case Action::Leave: return "Leave";
            }
            return "";
        }

        void button(Plan &plan, Rect rect, const std::string &caption, bool enabled,
                    bool focused, bool pressed) {
            fill(plan, rect, Color(192));
            if (enabled) {
                const Color light = pressed ? Black : Color(235);
                const Color dark = pressed ? Color(235) : Black;
                fill(plan, {rect.x, rect.y, rect.width, 2}, light);
                fill(plan, {rect.x, rect.y, 2, rect.height}, light);
                fill(plan, {rect.x, rect.y + rect.height - 2, rect.width, 2}, dark);
                fill(plan, {rect.x + rect.width - 2, rect.y, 2, rect.height}, dark);
            } else frame(plan, rect, Black, 1);
            if (focused) frame(plan, {rect.x - 2, rect.y - 2, rect.width + 4, rect.height + 4}, Black);
            text(plan, rect.x + (rect.width - textWidth(caption)) / 2 + int(pressed),
                 rect.y + (rect.height - 16) / 2 + int(pressed), caption, 16, Black);
        }

        int clampedOffset(std::int64_t value, int maximum) {
            return static_cast<int>(std::clamp<std::int64_t>(value, 0, maximum));
        }

        void layoutTable(Plan &plan, const Table &table, const MeasuredTable &measured,
                         int viewportHeight, Scroll requested, bool lobby = false) {
            const int headerHeight = lobby ? Pitch : ScoreHeight;
            auto &layout = plan.layout;
            auto &bounds = plan.bounds;
            bounds.contentHeight = measured.height;
            bounds.contentWidth = measured.width;
            bounds.totalRows = table.rows.size();
            bounds.vertical = std::max(0, measured.height - viewportHeight);
            bounds.horizontal = std::max(0, measured.width - layout.body.width);
            std::vector<int> alignments{0, bounds.vertical};
            for (const int rowTop: measured.rowTops)
                alignments.push_back(clampedOffset(rowTop - headerHeight, bounds.vertical));
            std::sort(alignments.begin(), alignments.end());
            for (const int alignment: alignments)
                while (bounds.verticalPositions.back() < alignment)
                    bounds.verticalPositions.push_back(lobby ? alignment
                            : std::min(alignment, bounds.verticalPositions.back() + Pitch));
            plan.scroll = {clampedOffset(requested.vertical, bounds.vertical),
                           clampedOffset(requested.horizontal, bounds.horizontal)};
            layout.rows = {layout.body.x, layout.body.y + headerHeight, layout.body.width,
                           std::max(0, viewportHeight - headerHeight)};
        }

        struct ScrollFeedback {
            std::string rows, position;
            std::string singleLine() const {
                return rows + (!rows.empty() && !position.empty() ? " / " : "") + position;
            }
        };

        // Share measurement, row grouping, aligned columns and whole-glyph
        // clipping. The lobby uses the menu's 16px type and inset list surfaces.
        ScrollFeedback drawTable(Plan &plan, const Table &table, const MeasuredTable &measured, bool lobby = false) {
            const int height = lobby ? LobbyTextHeight : ScoreHeight;
            const auto &layout = plan.layout;
            const int tableLeft = layout.rows.x - plan.scroll.horizontal;
            const Rect headerClip{layout.rows.x, layout.body.y, layout.rows.width, height};
            int headingX = tableLeft;
            for (std::size_t c = 0; c < measured.widths.size(); ++c) {
                const auto &column = table.columns[c];
                const int standard = !lobby && column.numeric ? scoreColumnWidth(column.heading, false) : 0;
                const int tx = standard ? headingX + measured.widths[c] - standard + scoreHeadingInset(column.heading)
                        : column.numeric ? headingX + measured.widths[c] - 8 - textWidth(column.heading, height)
                        : headingX + 5;
                clippedText(plan, tx, layout.body.y, column.heading, headerClip, height, lobby ? Black : White);
                headingX += measured.widths[c];
            }
            std::size_t firstVisible = 0, lastVisible = 0;
            std::optional<Color> teamSurface;
            const Rect surfaceClip{layout.rows.x, layout.rows.y - 1, layout.rows.width, layout.rows.height + 1};
            for (std::size_t r = 0; r < table.rows.size(); ++r) {
                const auto &row = table.rows[r];
                if (row.teamColor) teamSurface = row.teamColor->withAlpha(178);
                const int y = layout.body.y + measured.rowTops[r] - plan.scroll.vertical;
                if (row.teamSeparatorBefore) fill(plan,
                        intersection({tableLeft, y - 6, measured.width, 2}, layout.rows),
                        lobby ? Color(170) : Color(255, 255, 255, 178));
                if (y < layout.rows.y || y + height > layout.rows.y + layout.rows.height) continue;
                if (!firstVisible) firstVisible = r + 1;
                lastVisible = r + 1;
                if (lobby) {
                    if (row.teamColor)
                        fill(plan, intersection({tableLeft, y - 1, measured.width, Pitch}, surfaceClip), Color(222));
                } else {
                    const Color surface = row.teamColor ? *teamSurface : row.nested && teamSurface
                            ? teamSurface->scale(0.2f) : Color(0, 0, 255, 178);
                    fill(plan, intersection({tableLeft, y - 1, measured.width, height}, surfaceClip), surface);
                }
                int x = tableLeft;
                for (std::size_t c = 0; c < measured.widths.size(); ++c) {
                    if (c < row.cells.size()) {
                        const bool numeric = table.columns[c].numeric;
                        const Color color = lobby || row.teamColor ? Black : numeric ? Color::YELLOW : row.identityColor;
                        if (c > 0) clippedText(plan, x, y, "|", layout.rows, height,
                                              lobby || row.teamColor ? Black : Color::YELLOW);
                        const int tx = numeric
                                ? x + measured.widths[c] - (lobby ? 8 : 0) - textWidth(row.cells[c], height)
                                : x + (lobby ? row.nested ? 24 : 8 : c == 0 ? row.teamColor ? 0 : 5 : 16);
                        clippedText(plan, tx, y, row.cells[c], layout.rows, height, color);
                    }
                    x += measured.widths[c];
                }
            }
            if (plan.bounds.vertical) {
                const Rect track{layout.body.x + layout.body.width + 4, layout.rows.y, 8, layout.rows.height};
                fill(plan, track, lobby ? Color(170) : Color(0, 0, 0, 120));
                const int viewportHeight = layout.rows.y - layout.body.y + layout.rows.height;
                const int thumb = std::min(track.height, std::max(16,
                        track.height * viewportHeight / std::max(1, plan.bounds.contentHeight)));
                const int y = track.y + static_cast<int>(static_cast<std::int64_t>(track.height - thumb)
                        * plan.scroll.vertical / plan.bounds.vertical);
                fill(plan, {track.x + 1, y, 6, thumb}, Color(192));
            }
            ScrollFeedback feedback;
            if (plan.bounds.vertical) feedback.rows = "Rows " + std::to_string(firstVisible) + "-" + std::to_string(lastVisible)
                    + "/" + std::to_string(plan.bounds.totalRows);
            if (plan.bounds.horizontal) {
                // The retained viewport can clamp between glyphs; don't
                // count the partial leading column that clipping discards.
                const int firstColumn = plan.scroll.horizontal / Glyph + 1
                        + (lobby && plan.scroll.horizontal % Glyph != 0);
                feedback.position = "Position " + std::to_string(firstColumn) + "-"
                        + std::to_string(std::min(plan.bounds.contentWidth, plan.scroll.horizontal + layout.rows.width) / Glyph)
                        + "/" + std::to_string((plan.bounds.contentWidth + Glyph - 1) / Glyph);
            }
            return feedback;
        }
    }

    Table scoreTable() {
        return {{{""}, {"K", true}, {"A", true}, {"D", true}, {"K/D", true}, {"PTS", true}}, {}};
    }

    bool Rect::contains(int px, int py) const {
        return px >= x && py >= y && px < x + width && py < y + height;
    }

    Plan compose(const Model &model, int clientWidth, int clientHeight, Scroll requested) {
        namespace G = ScoreSummaryGeometry;
        Plan plan;
        plan.scope = model.scope;
        auto &layout = plan.layout;
        layout.width = clientWidth; layout.height = clientHeight;
        const bool network = model.scope != Scope::Local;
        const bool guest = model.scope == Scope::NetworkGuest;
        constexpr int WaitingHeight = 16;
        const std::string counter = "Rounds: " + std::to_string(model.completedRounds);
        const std::string completion = "End of Game";
        const std::vector<Action> allowed = model.scope == Scope::NetworkHost
                ? std::vector<Action>{Action::ReturnToLobby, Action::EndSession}
                : guest ? std::vector<Action>{Action::Leave} : std::vector<Action>{};
        int clearBottom = clientHeight - 16;
        if (network) {
            const int actionWidth = model.scope == Scope::NetworkHost ? 436 : 200;
            layout.footer = {(clientWidth - actionWidth) / 2, clientHeight - 16 - 40, actionWidth, 40};
            clearBottom = layout.footer.y - 16;
            if (guest) {
                layout.status = {16, clearBottom - WaitingHeight, clientWidth - 32, WaitingHeight};
                clearBottom = layout.status.y - 16;
            }
        }

        const auto &table = model.cumulative;
        const auto measured = measure(table);
        const int maximumWidth = std::max(1, G::maximumStatusContentWidth(clientWidth));
        const int viewportWidth = std::min(maximumWidth, measured.width);
        const int frameHeight = G::BaseHeight - ScoreHeight;
        const int maximumHeight = std::max(1, clearBottom - 16);
        const bool navigation = measured.width > viewportWidth || measured.height + frameHeight > maximumHeight;
        const int navHeight = navigation ? NavigationHeight : 0;
        const int statusContentWidth = G::statusContentWidth(
                std::max(textWidth(counter, G::StatusTextHeight), textWidth(completion, G::StatusTextHeight)));
        const int panelContentWidth = std::max(viewportWidth,
                network ? statusContentWidth : std::min(statusContentWidth, maximumWidth));
        auto geometry = G::centered(panelContentWidth,
                 measured.height - ScoreHeight + navHeight, clientWidth, clientHeight);
        geometry.height = std::min(geometry.height, maximumHeight);
        geometry.top = std::min((clientHeight - geometry.height) / 2, clearBottom - geometry.height);
        layout.panel = {geometry.left, geometry.top, geometry.width, geometry.height};
        const auto &panel = layout.panel;
        layout.title = {panel.x - ScoreSummaryGeometry::StripOverhang,
                        panel.y + ScoreSummaryGeometry::StripTop,
                        panel.width + 2 * ScoreSummaryGeometry::StripOverhang,
                        ScoreSummaryGeometry::StripHeight};
        layout.roundStatus = {layout.title.x, panel.y + panel.height - G::StatusBottomInset - G::StripHeight,
                              layout.title.width, G::StripHeight};
        layout.body = {clientWidth / 2 - viewportWidth / 2,
                       panel.y + ScoreSummaryGeometry::ColumnsTop, viewportWidth,
                        std::max(0, panel.height - frameHeight)};
        const int documentViewportHeight = std::max(0, layout.body.height - navHeight);
        if (navigation) layout.navigation = {layout.body.x, layout.body.y + documentViewportHeight,
                                            layout.body.width, 24};
        layoutTable(plan, table, measured, documentViewportHeight, requested);
        if (network && plan.bounds.horizontal) {
            layout.horizontalBack = {layout.navigation.x, layout.navigation.y, 32, 24};
            layout.horizontalForward = {layout.navigation.x + layout.navigation.width - 32,
                                         layout.navigation.y, 32, 24};
        }

        fill(plan, {0, 0, clientWidth, clientHeight}, Color(128, 0, 0, model.curtainAlpha));
        fill(plan, panel, Color(255, 255, 255, 80));
        fill(plan, {panel.x + 2, panel.y + 2, panel.width - 4, panel.height - 4}, Color(0, 0, 255, 80));
        fill(plan, layout.title, Header);
        text(plan, panel.x + (panel.width - textWidth("---SCORE---", 32)) / 2,
             panel.y + ScoreSummaryGeometry::CaptionTop, "---SCORE---", 32);
        if (guest) {
            const std::string waiting = "Waiting for host to return to lobby or end session";
            text(plan, (clientWidth - textWidth(waiting, WaitingHeight)) / 2, layout.status.y, waiting, WaitingHeight);
        }

        const auto feedback = drawTable(plan, table, measured).singleLine();
        if (navigation) {
            const auto &nav = layout.navigation;
            // Local feedback is read-only: no new clickable controls or bindings.
            if (network && plan.bounds.horizontal) {
                button(plan, layout.horizontalBack, "<", plan.scroll.horizontal > 0, false, false);
                button(plan, layout.horizontalForward, ">", plan.scroll.horizontal < plan.bounds.horizontal, false, false);
            }
            if (network && model.navigationFocused) frame(plan, {nav.x - 2, nav.y - 2, nav.width + 4, nav.height + 4}, Black);
            const Rect feedbackBounds{nav.x + 40, nav.y, std::max(0, nav.width - 80), nav.height};
            clippedText(plan, feedbackBounds.x, nav.y + 4, feedback, feedbackBounds);
        }

        int actionX = layout.footer.x;
        for (Action action: allowed) {
            const auto found = std::find_if(model.actions.begin(), model.actions.end(),
                    [action](const ActionState &state) { return state.action == action; });
            if (found == model.actions.end()) continue;
            const Rect rect{actionX, layout.footer.y, action == Action::ReturnToLobby ? 220 : 200, 40};
            plan.actions.push_back({*found, rect});
            button(plan, rect, caption(action), found->enabled, found->focused, found->enabled && found->pressed);
            actionX += rect.width + 16;
        }
        const auto &strip = layout.roundStatus;
        fill(plan, strip, Header);
        const auto rounds = network
                ? G::StatusLabel{G::statusLabelLeft(0, strip.width, textWidth(counter, G::StatusTextHeight), false),
                                 G::StatusTextHeight}
                : G::fitLocalRoundsLabel(strip.width, static_cast<int>(counter.size()));
        text(plan, strip.x + rounds.leftInset, strip.y + G::statusTextInset(rounds.height), counter, rounds.height);
        text(plan, G::statusLabelLeft(strip.x, strip.width, textWidth(completion, G::StatusTextHeight), true,
                                     rounds.height < G::StatusTextHeight),
             strip.y + G::statusTextInset(G::StatusTextHeight), completion, G::StatusTextHeight);
        return plan;
    }

    Plan composeLobbyTable(const Table &table, Rect viewport, Scroll requested) {
        Plan plan;
        auto &layout = plan.layout;
        const auto measured = measure(table, viewport.width, true);
        layout.body = viewport;
        const bool horizontal = measured.width > viewport.width;
        if (horizontal || measured.height > viewport.height) {
            const bool twoLines = horizontal && measured.height > viewport.height - LobbyNavigationHeight - LobbyNavigationGap;
            const int height = LobbyNavigationHeight + (twoLines ? LobbyTextHeight : 0);
            layout.body.height -= height + LobbyNavigationGap;
            layout.navigation = {viewport.x, viewport.y + viewport.height - height, viewport.width, height};
        }
        layoutTable(plan, table, measured, layout.body.height, requested, true);
        const auto feedback = drawTable(plan, table, measured, true);
        const auto &nav = layout.navigation;
        const int feedbackInset = horizontal ? 192 : 0; // Back button, scrollbar and padding.
        const Rect feedbackBounds{nav.x + feedbackInset, nav.y,
                nav.width - feedbackInset - (horizontal ? 40 : 0), nav.height};
        const auto drawFeedback = [&](const std::string &line, int offset) {
            clippedText(plan, feedbackBounds.x + (feedbackBounds.width - textWidth(line)) / 2,
                        nav.y + offset, line, feedbackBounds, LobbyTextHeight, Black);
        };
        if (plan.bounds.vertical) drawFeedback(feedback.rows + " • PgUp/PgDn", 3);
        if (horizontal) {
            const int y = nav.y + (nav.height - LobbyNavigationHeight) / 2;
            layout.horizontalBack = {nav.x, y, 32, LobbyNavigationHeight};
            layout.horizontalForward = {nav.x + nav.width - 32, y, 32, LobbyNavigationHeight};
            drawFeedback(feedback.position + " • ←/→", plan.bounds.vertical ? 3 + LobbyTextHeight : 3);
        }
        return plan;
    }

    void pageLobbyTable(Scroll &scroll, const Plan &plan, bool forward) {
        const auto &positions = plan.bounds.verticalPositions;
        const int offset = plan.scroll.vertical;
        // Keep enough overlap that a whole glyph row cannot be clipped on both
        // pages. Round toward the current page so separators cannot eat that overlap.
        const int span = std::max(0, plan.layout.rows.height - LobbyTextHeight + 1);
        scroll.vertical = forward
                ? *std::prev(std::upper_bound(positions.begin(), positions.end(), offset + span))
                : *std::lower_bound(positions.begin(), positions.end(), offset - span);
    }

    void renderCommands(Renderer &renderer, const Font &font, const Plan &plan, int canvasHeight) {
        for (const auto &command: plan.commands) {
            const auto &rect = command.bounds;
            const Vector bottomLeft(rect.x, canvasHeight - rect.y - rect.height);
            if (command.kind == Command::Kind::Text)
                font.print(bottomLeft.x, bottomLeft.y, 0, command.color, command.text, static_cast<float>(command.size));
            else {
                renderer.setBlendFunc(BlendFunc::SrcAlpha);
                if (command.kind == Command::Kind::Fill)
                    renderer.quadXY(bottomLeft, Vector(rect.width, rect.height), command.color);
                else renderer.frame(bottomLeft, Vector(rect.width, rect.height), command.size, command.color);
            }
        }
        renderer.setBlendFunc(BlendFunc::None);
    }

    void render(Renderer &renderer, const Font &font, const Plan &plan) {
        const auto view = renderer.getViewMatrix(), model = renderer.getModelMatrix();
        renderer.setViewMatrix(Matrix::IDENTITY);
        renderer.setModelMatrix(Matrix::IDENTITY);
        renderer.enableDepthTest(false);
        renderer.enableDepthWrite(false);
        renderCommands(renderer, font, plan, plan.layout.height);
        renderer.enableDepthWrite(true);
        renderer.setModelMatrix(model);
        renderer.setViewMatrix(view);
    }

    std::optional<Action> hitAction(const Plan &plan, int clientX, int clientY) {
        for (const auto &action: plan.actions)
            if (action.state.enabled && action.bounds.contains(clientX, clientY)) return action.state.action;
        return std::nullopt;
    }

    void move(Scroll &scroll, const ScrollBounds &bounds, int rows, int columns) {
        scroll.vertical = clampedOffset(scroll.vertical, bounds.vertical);
        if (rows) {
            const auto &positions = bounds.verticalPositions;
            const auto next = rows > 0 ? std::upper_bound(positions.begin(), positions.end(), scroll.vertical)
                                      : std::lower_bound(positions.begin(), positions.end(), scroll.vertical);
            const auto index = std::clamp<std::int64_t>(
                    (next - positions.begin()) + static_cast<std::int64_t>(rows) - (rows > 0 ? 1 : 0),
                    0, static_cast<std::int64_t>(positions.size()) - 1);
            scroll.vertical = positions[index];
        }
        scroll.horizontal = clampedOffset(static_cast<std::int64_t>(scroll.horizontal) + static_cast<std::int64_t>(columns) * Glyph,
                                          bounds.horizontal);
    }

    bool navigateLocal(Scroll &scroll, const Plan &plan, const LocalNavigation &input) {
        if (plan.scope != Scope::Local || !input.completed || input.consoleOwnsInput
            || input.input == LocalInput::Other) return false;
        int units = 0;
        if (input.input == LocalInput::Wheel) {
            if (!plan.layout.body.contains(input.pointerX, input.pointerY) || input.wheelY == 0) return false;
            // Convert in 64-bit space so even synthetic INT_MIN wheel input is bounded.
            const auto direction = -static_cast<std::int64_t>(input.wheelY);
            units = static_cast<int>(std::clamp<std::int64_t>(direction,
                    std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
        } else units = input.input == LocalInput::PageDown ? 8 : -8;
        move(scroll, plan.bounds, input.shift ? 0 : units, input.shift ? units : 0);
        return true;
    }
}
