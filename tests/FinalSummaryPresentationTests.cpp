#include <algorithm>
#include <climits>
#include <set>
#include "source/FinalSummaryPresentation.h"
#include "tests/TestHarness.h"

using namespace Duel6;
using namespace Duel6::FinalSummaryPresentation;

namespace {
    Model ordinary(Scope scope = Scope::Local) {
        Model result;
        result.scope = scope;
        result.completedRounds = 123;
        result.roundLimit = 456;
        result.cumulative.columns = {{""}, {"K", true}, {"A", true}, {"D", true},
                                     {"K/D", true}, {"PTS", true}};
        result.cumulative.rows = {{{"1 Cumulative leader", "14", "2", "3", "4.67", "19"}},
                                  {{"2 Final winner", "3", "0", "4", "0.75", "4"}}};
        return result;
    }

    bool hasText(const Plan &plan, const std::string &value) {
        return std::any_of(plan.commands.begin(), plan.commands.end(), [&](const Command &command) {
            return command.kind == Command::Kind::Text && command.text == value;
        });
    }

    const Command &findText(const Plan &plan, const std::string &value) {
        const auto found = std::find_if(plan.commands.begin(), plan.commands.end(), [&](const Command &command) {
            return command.kind == Command::Kind::Text && command.text == value;
        });
        D6R_REQUIRE(found != plan.commands.end());
        return *found;
    }

    void sameRect(const Rect &left, const Rect &right) {
        D6R_REQUIRE_EQ(left.x, right.x); D6R_REQUIRE_EQ(left.y, right.y);
        D6R_REQUIRE_EQ(left.width, right.width); D6R_REQUIRE_EQ(left.height, right.height);
    }

    Model teams() {
        auto model = ordinary();
        model.cumulative.rows.clear();
        const std::vector<std::string> names{"Alpha", "Bravo", "Charlie", "Delta"};
        int person = 1;
        for (int team = 0; team < 4; ++team) {
            Row header{{std::to_string(team + 1) + " " + names[team], "9", "2", "4", "2.25", "12"}};
            header.teamSeparatorBefore = team != 0;
            static const Color colors[] = {Color::RED, Color::GREEN, Color::YELLOW, Color::MAGENTA};
            header.teamColor = colors[team];
            model.cumulative.rows.push_back(header);
            for (int index = 0; index < (team == 3 ? 3 : 4); ++index) {
                Row player{{"Profile " + std::to_string(person++), "1", "0", "1", "1.00", "2"}};
                player.nested = true;
                model.cumulative.rows.push_back(player);
            }
        }
        return model;
    }
}

D6R_TEST_CASE("Compact finals have one score heading and a distinct split round-status strip at supported sizes") {
    for (const auto size: {std::pair<int, int>{850, 700}, {1280, 720}, {1280, 900}, {1920, 1080}}) {
        const auto local = compose(ordinary(), size.first, size.second);
        const auto host = compose(ordinary(Scope::NetworkHost), size.first, size.second);
        const auto guest = compose(ordinary(Scope::NetworkGuest), size.first, size.second);
        for (const auto *p: {&local, &host, &guest}) {
            D6R_REQUIRE_EQ(1, std::count_if(p->commands.begin(), p->commands.end(), [](const auto &c) {
                return c.text == "---SCORE---";
            }));
            D6R_REQUIRE(!hasText(*p, "SCORE"));
            D6R_REQUIRE(p->layout.title.x >= 16);
            D6R_REQUIRE(p->layout.title.x + p->layout.title.width <= size.first - 16);
            D6R_REQUIRE(p->layout.panel.y >= 16);
            D6R_REQUIRE_EQ(p->layout.panel.x - 5, p->layout.title.x);
            D6R_REQUIRE_EQ(p->layout.panel.width + 10, p->layout.title.width);
            D6R_REQUIRE_EQ(36, p->layout.title.height);
            const auto &counter = findText(*p, "Rounds: 123");
            D6R_REQUIRE_EQ(1, std::count_if(p->commands.begin(), p->commands.end(), [](const auto &c) {
                return c.text.find("Rounds: ") == 0;
            }));
            const auto &completion = findText(*p, "End of Game");
            const auto &strip = p->layout.roundStatus;
            D6R_REQUIRE_EQ(p->layout.title.x, strip.x);
            D6R_REQUIRE_EQ(p->layout.title.width, strip.width);
            D6R_REQUIRE_EQ(36, strip.height);
            D6R_REQUIRE_EQ(12, p->layout.panel.y + p->layout.panel.height - strip.y - strip.height);
            D6R_REQUIRE(strip.y >= p->layout.body.y + p->layout.body.height + 12);
            const int midpoint = strip.x + strip.width / 2;
            for (const auto *label: {&counter, &completion}) {
                const int left = label == &counter ? strip.x : midpoint;
                const int right = label == &counter ? midpoint : strip.x + strip.width;
                D6R_REQUIRE_EQ(32, label->size);
                D6R_REQUIRE_EQ(Color::WHITE, label->color);
                D6R_REQUIRE_EQ(strip.y + 2, label->bounds.y);
                D6R_REQUIRE(std::abs(left + right - 2 * label->bounds.x - label->bounds.width) <= 1);
                D6R_REQUIRE(label->bounds.x >= left + 8 && label->bounds.x + label->bounds.width <= right - 8);
            }
            D6R_REQUIRE_EQ(1, std::count_if(p->commands.begin(), p->commands.end(), [&](const auto &c) {
                return c.kind == Command::Kind::Fill && c.color == Color::BLUE
                        && c.bounds.x == strip.x && c.bounds.y == strip.y
                        && c.bounds.width == strip.width && c.bounds.height == strip.height;
            }));
            D6R_REQUIRE(std::none_of(p->commands.begin(), p->commands.end(), [](const auto &c) {
                return c.text.find("Next in ") == 0;
            }));
            D6R_REQUIRE_EQ(Color(128, 0, 0, 200), p->commands.front().color);
            D6R_REQUIRE_EQ(32, findText(*p, "---SCORE---").size);
            D6R_REQUIRE_EQ(224, p->layout.panel.height); // OVER-02: 160 + two 32px rows.
            D6R_REQUIRE_EQ(0, p->bounds.vertical); D6R_REQUIRE_EQ(0, p->bounds.horizontal);
            D6R_REQUIRE_EQ(0, p->layout.navigation.height);
            D6R_REQUIRE_EQ((size.second - p->layout.panel.height) / 2, p->layout.panel.y);
        }
        D6R_REQUIRE_EQ(0, local.layout.footer.height);
        D6R_REQUIRE_EQ(0, local.layout.status.height);
        sameRect({}, host.layout.status);
        for (const auto *p: {&host, &guest}) {
            D6R_REQUIRE(!hasText(*p, "Completed / Session only"));
            D6R_REQUIRE(!hasText(*p, "Not saved to local statistics or Elo"));
        }
        const std::string waiting = "Waiting for host to return to lobby or end session";
        D6R_REQUIRE(!hasText(host, waiting));
        D6R_REQUIRE_EQ(1, std::count_if(guest.commands.begin(), guest.commands.end(), [&](const auto &c) {
            return c.kind == Command::Kind::Text && c.text == waiting;
        }));
        const auto &line = findText(guest, waiting);
        D6R_REQUIRE_EQ(16, guest.layout.status.height);
        D6R_REQUIRE_EQ(guest.layout.status.y, line.bounds.y);
        D6R_REQUIRE_EQ(guest.layout.status.height, line.bounds.height);
        D6R_REQUIRE_EQ(size.first, 2 * line.bounds.x + line.bounds.width);
        D6R_REQUIRE_EQ(16, size.second - host.layout.footer.y - host.layout.footer.height);
        D6R_REQUIRE_EQ(16, size.second - guest.layout.footer.y - guest.layout.footer.height);
        D6R_REQUIRE(host.layout.panel.y + host.layout.panel.height + 16 <= host.layout.footer.y);
        D6R_REQUIRE_EQ(16, guest.layout.footer.y - guest.layout.status.y - guest.layout.status.height);
        D6R_REQUIRE(guest.layout.panel.y + guest.layout.panel.height + 16 <= guest.layout.status.y);
    }
}

D6R_TEST_CASE("A solo completed network result uses one score row and keeps the Guest waiting line") {
    auto model = ordinary();
    const auto local = compose(model, 1280, 720);
    for (const auto *removed: {"Local Play", "Match outcome: Final winner",
                              "Last completed round: 123 / Final winner", "Cumulative ranking", "Player / team"})
        D6R_REQUIRE(!hasText(local, removed));
    D6R_REQUIRE(hasText(local, "1 Cumulative leader"));
    for (const auto &command: local.commands) {
        D6R_REQUIRE(command.text.find("Session only") == std::string::npos);
        D6R_REQUIRE(command.text.find("saved") == std::string::npos);
        if (command.kind == Command::Kind::Text && command.bounds.y < local.layout.rows.y)
            D6R_REQUIRE_EQ(Color(255), command.color);
    }
    model.scope = Scope::NetworkGuest;
    model.cumulative.rows.resize(1); // permitted solo result, not a new winner
    const auto solo = compose(model, 850, 700);
    D6R_REQUIRE(!hasText(solo, "Completed / Session only"));
    D6R_REQUIRE(hasText(solo, "Waiting for host to return to lobby or end session"));
    D6R_REQUIRE(!hasText(solo, "Not saved to local statistics or Elo"));
    D6R_REQUIRE(!hasText(solo, "No winner"));
    D6R_REQUIRE_EQ(std::size_t(1), solo.bounds.totalRows);
    D6R_REQUIRE_EQ(192, solo.layout.panel.height);
    D6R_REQUIRE_EQ(0, solo.layout.navigation.height);
}

D6R_TEST_CASE("Final role actions retain order permission focus geometry and disabled hit testing") {
    auto model = ordinary(Scope::NetworkHost);
    model.actions = {{Action::Leave}, {Action::EndSession, false, true}, {Action::ReturnToLobby}};
    const auto host = compose(model, 1280, 900);
    D6R_REQUIRE_EQ(std::size_t(2), host.actions.size());
    D6R_REQUIRE_EQ(Action::ReturnToLobby, host.actions[0].state.action);
    D6R_REQUIRE_EQ(Action::EndSession, host.actions[1].state.action);
    const auto &first = host.actions[0].bounds;
    D6R_REQUIRE_EQ(Action::ReturnToLobby, *hitAction(host, first.x + 1, first.y + 1));
    D6R_REQUIRE_EQ(844, first.y);
    D6R_REQUIRE(!hitAction(host, first.x + 1, first.y - 112)); // Retired action row.
    D6R_REQUIRE(!hitAction(host, host.layout.roundStatus.x + 1, host.layout.roundStatus.y + 1));
    const auto &disabled = host.actions[1].bounds;
    D6R_REQUIRE(!hitAction(host, disabled.x + 1, disabled.y + 1));
    D6R_REQUIRE(!hitAction(host, first.x + 1, first.y - 1));
    D6R_REQUIRE(host.actions[1].state.focused);
    model.scope = Scope::NetworkGuest;
    const auto guest = compose(model, 1280, 900);
    D6R_REQUIRE_EQ(std::size_t(1), guest.actions.size());
    D6R_REQUIRE_EQ(Action::Leave, guest.actions[0].state.action);
    D6R_REQUIRE_EQ(640, guest.actions[0].bounds.x + guest.actions[0].bounds.width / 2);
    model.scope = Scope::Local;
    const auto local = compose(model, 1280, 900);
    D6R_REQUIRE(local.actions.empty());
    for (const auto &command: local.commands)
        D6R_REQUIRE(!local.layout.footer.contains(command.bounds.x, command.bounds.y));
}

D6R_TEST_CASE("Four team final nesting keeps fifteen profiles and exactly three centered separator bands") {
    const auto model = teams();
    const auto plan = compose(model, 1280, 900);
    D6R_REQUIRE_EQ(std::size_t(19), plan.bounds.totalRows);
    D6R_REQUIRE_EQ(0, plan.bounds.vertical);
    D6R_REQUIRE_EQ(32 + 19 * 32 + 3 * 8, plan.bounds.contentHeight);
    std::set<std::string> seen;
    for (int offset = 0; offset <= plan.bounds.vertical + 18; offset += 18) {
        const auto page = compose(model, 1280, 900, {offset, 0});
        for (const auto &command: page.commands) if (command.kind == Command::Kind::Text) seen.insert(command.text);
    }
    for (int i = 1; i <= 15; ++i) D6R_REQUIRE(seen.count("Profile " + std::to_string(i)));
    const auto &team = findText(plan, "1 Alpha");
    const auto &player = findText(plan, "Profile 1");
    D6R_REQUIRE_EQ(32, player.bounds.y - team.bounds.y);
    D6R_REQUIRE(player.bounds.x > team.bounds.x);
    D6R_REQUIRE_EQ(40, findText(plan, "2 Bravo").bounds.y - findText(plan, "Profile 4").bounds.y);
    std::size_t separators = 0;
    for (const auto &command: plan.commands) if (command.color == Color(255, 255, 255, 178)) {
        ++separators;
        D6R_REQUIRE_EQ(2, command.bounds.height);
    }
    D6R_REQUIRE(separators > 0 && separators <= 3);
    const auto minimum = compose(model, 1280, 720);
    D6R_REQUIRE(minimum.bounds.vertical > 0);
    for (const int offset: minimum.bounds.verticalPositions) {
        const auto page = compose(model, 1280, 720, {offset, 0});
        sameRect(minimum.layout.roundStatus, page.layout.roundStatus);
        D6R_REQUIRE(page.layout.body.y + page.layout.body.height + 12 <= page.layout.roundStatus.y);
    }
    const auto bottom = compose(model, 1280, 720, {INT_MAX, INT_MAX});
    D6R_REQUIRE(hasText(bottom, "Profile 15"));
    D6R_REQUIRE(hasText(bottom, "K/D"));
    D6R_REQUIRE(hasText(bottom, "PTS"));
    D6R_REQUIRE(hasText(bottom, "---SCORE---"));
    sameRect(minimum.layout.footer, bottom.layout.footer);
    sameRect(minimum.layout.roundStatus, bottom.layout.roundStatus);
}

D6R_TEST_CASE("Final body exposes long UTF8 values intact with no ellipsis and numeric cells aligned right") {
    auto model = ordinary();
    // Sixty-four UTF-8 bytes, followed by a long identity/metadata value. All
    // clipping is viewport clipping, never destructive shortening of the model.
    const std::string name = std::string(32, 'A') + "žžžžžžžžžžžžžžžž";
    const std::string value = name + std::string(140, 'x') + "終";
    model.cumulative.rows[0].cells[0] = value;
    const auto plan = compose(model, 850, 700);
    D6R_REQUIRE(plan.bounds.horizontal > 0);
    std::set<std::string> slices;
    for (int x = 0; x <= plan.bounds.horizontal + 8; x += 8) {
        const auto page = compose(model, 850, 700, {0, x});
        for (const auto &command: page.commands) if (command.kind == Command::Kind::Text) {
            const auto &s = command.text;
            D6R_REQUIRE(s.find("...") == std::string::npos);
            if (!s.empty()) D6R_REQUIRE((static_cast<unsigned char>(s.front()) & 0xc0) != 0x80);
            if (command.bounds.y == page.layout.rows.y) slices.insert(s);
        }
    }
    bool foundLast = false, foundAccent = false;
    for (const auto &slice: slices) {
        foundLast |= slice.find("終") != std::string::npos;
        foundAccent |= slice.find("ž") != std::string::npos;
    }
    D6R_REQUIRE(foundLast); D6R_REQUIRE(foundAccent);
    const auto last = compose(model, 850, 700, {0, INT_MAX});
    D6R_REQUIRE(hasText(last, "---SCORE---"));
    const auto &points = findText(last, "19");
    const auto &heading = findText(last, "PTS");
    D6R_REQUIRE_EQ(points.bounds.x + points.bounds.width, heading.bounds.x + heading.bounds.width + 32);
    D6R_REQUIRE_EQ(value, model.cumulative.rows[0].cells[0]);
}

D6R_TEST_CASE("Final completed-only local navigation isolates console wait wheel area Shift and unrelated input") {
    auto model = teams();
    model.cumulative.rows[0].cells[0] = std::string(180, 'A');
    const auto plan = compose(model, 1280, 720);
    Scroll scroll;
    LocalNavigation input;
    input.input = LocalInput::PageDown;
    D6R_REQUIRE(!navigateLocal(scroll, plan, input));
    input.completed = true; input.consoleOwnsInput = true;
    D6R_REQUIRE(!navigateLocal(scroll, plan, input));
    input.consoleOwnsInput = false;
    D6R_REQUIRE(!navigateLocal(scroll, compose(ordinary(Scope::NetworkHost), 1280, 720), input));
    D6R_REQUIRE(navigateLocal(scroll, plan, input));
    D6R_REQUIRE(scroll.vertical > 0);
    D6R_REQUIRE_EQ(0, scroll.horizontal);
    const int vertical = scroll.vertical;
    input.shift = true;
    D6R_REQUIRE(navigateLocal(scroll, plan, input));
    D6R_REQUIRE_EQ(vertical, scroll.vertical);
    D6R_REQUIRE_EQ(64, scroll.horizontal);
    input.input = LocalInput::Wheel; input.wheelY = 1;
    D6R_REQUIRE(!navigateLocal(scroll, plan, input));
    input.pointerX = plan.layout.body.x; input.pointerY = plan.layout.body.y;
    D6R_REQUIRE(navigateLocal(scroll, plan, input));
    D6R_REQUIRE_EQ(56, scroll.horizontal);
    input.shift = false;
    D6R_REQUIRE(navigateLocal(scroll, plan, input));
    D6R_REQUIRE(scroll.vertical < vertical);
    D6R_REQUIRE(vertical - scroll.vertical <= 18);
    input.input = LocalInput::Other;
    D6R_REQUIRE(!navigateLocal(scroll, plan, input));
    move(scroll, plan.bounds, INT_MAX, INT_MAX);
    D6R_REQUIRE_EQ(plan.bounds.vertical, scroll.vertical);
    D6R_REQUIRE_EQ(plan.bounds.horizontal, scroll.horizontal);
    move(scroll, plan.bounds, INT_MIN, INT_MIN);
    D6R_REQUIRE_EQ(0, scroll.vertical); D6R_REQUIRE_EQ(0, scroll.horizontal);
    const auto shortPlan = compose(ordinary(), 1280, 900);
    move(scroll, shortPlan.bounds, 8, 8);
    D6R_REQUIRE_EQ(0, scroll.vertical); D6R_REQUIRE_EQ(0, scroll.horizontal);
}

D6R_TEST_CASE("Final reference score tables center measured content and preserve supplied local life colors") {
    auto model = ordinary();
    model.cumulative.rows[0].identityColor = Color::RED; // Leader is not the surviving winner.
    model.cumulative.rows[1].identityColor = Color::YELLOW;
    for (const auto size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1280, 900},
                          std::pair{1920, 1080}}) {
        const auto plan = compose(model, size.first, size.second);
        const auto &leader = findText(plan, "1 Cumulative leader");
        const auto &winner = findText(plan, "2 Final winner");
        D6R_REQUIRE_EQ(32, leader.size);
        D6R_REQUIRE_EQ(32, winner.bounds.y - leader.bounds.y);
        D6R_REQUIRE_EQ(Color::RED, leader.color);
        D6R_REQUIRE_EQ(Color::YELLOW, winner.color);
        D6R_REQUIRE(!hasText(plan, "Cumulative ranking"));
        const auto &strip = findText(plan, "---SCORE---");
        D6R_REQUIRE_EQ(32, strip.size);
        D6R_REQUIRE_EQ(plan.layout.panel.y + 32, strip.bounds.y);
        D6R_REQUIRE_EQ(plan.layout.body.y, findText(plan, "PTS").bounds.y);
        D6R_REQUIRE_EQ(plan.layout.body.y + 32, leader.bounds.y);
        const auto surface = std::find_if(plan.commands.begin(), plan.commands.end(), [&](const Command &command) {
            return command.kind == Command::Kind::Fill && command.bounds.y == leader.bounds.y - 1
                    && command.color == Color(0, 0, 255, 178);
        });
        D6R_REQUIRE(surface != plan.commands.end());
        D6R_REQUIRE_EQ(surface->bounds.width, plan.layout.rows.width);
        D6R_REQUIRE_EQ(plan.layout.rows.x + (plan.layout.rows.width - surface->bounds.width) / 2, surface->bounds.x);
        D6R_REQUIRE_EQ(surface->bounds.x + (surface->bounds.width - strip.bounds.width) / 2, strip.bounds.x);
        D6R_REQUIRE_EQ(32, surface->bounds.height);
        D6R_REQUIRE_EQ(Color::YELLOW, findText(plan, "19").color);
        D6R_REQUIRE_EQ(Color::WHITE, findText(plan, "PTS").color);
        std::size_t pipes = 0;
        for (const auto &command: plan.commands) if (command.text == "|") {
            ++pipes;
            D6R_REQUIRE_EQ(32, command.size);
            D6R_REQUIRE_EQ(Color::YELLOW, command.color);
        }
        D6R_REQUIRE_EQ(std::size_t(10), pipes);
        D6R_REQUIRE_EQ(0, plan.bounds.horizontal);
    }
}

D6R_TEST_CASE("Final Team score rows use complete named fills subdued children and no color swatches") {
    const auto plan = compose(teams(), 1280, 900);
    const auto &team = findText(plan, "1 Alpha");
    const auto &child = findText(plan, "Profile 1");
    D6R_REQUIRE_EQ(Color::BLACK, team.color);
    D6R_REQUIRE_EQ(Color::WHITE, child.color);
    bool parentSurface = false, childSurface = false;
    for (const auto &command: plan.commands) {
        if (command.kind != Command::Kind::Fill) continue;
        D6R_REQUIRE(!(command.bounds.width == 12 && command.bounds.height == 10));
        if (command.bounds.y == team.bounds.y - 1 && command.bounds.height >= 31) {
            parentSurface = command.color == Color::RED.withAlpha(178);
        }
        if (command.bounds.y == child.bounds.y - 1 && command.bounds.height == 32) {
            childSurface = command.color == Color::RED.withAlpha(178).scale(0.2f);
        }
    }
    D6R_REQUIRE(parentSurface); D6R_REQUIRE(childSurface);
}

D6R_TEST_CASE("Network score navigation exposes furniture only for the overflowing axis") {
    auto wide = ordinary(Scope::NetworkGuest);
    wide.cumulative.rows.front().cells.front() = std::string(64, 'x');
    const auto horizontal = compose(wide, 850, 700);
    D6R_REQUIRE_EQ(0, horizontal.bounds.vertical);
    D6R_REQUIRE(horizontal.bounds.horizontal > 0);
    D6R_REQUIRE(hasText(horizontal, "<") && hasText(horizontal, ">"));
    D6R_REQUIRE(std::any_of(horizontal.commands.begin(), horizontal.commands.end(), [](const auto &c) {
        return c.text.find("Position ") == 0;
    }));
    D6R_REQUIRE(std::none_of(horizontal.commands.begin(), horizontal.commands.end(), [](const auto &c) {
        return c.text.find("Rows ") == 0 || (c.kind == Command::Kind::Fill && c.bounds.width == 8);
    }));
    auto tall = teams();
    tall.scope = Scope::NetworkGuest;
    const auto vertical = compose(tall, 850, 700);
    D6R_REQUIRE(vertical.bounds.vertical > 0);
    D6R_REQUIRE_EQ(0, vertical.bounds.horizontal);
    D6R_REQUIRE_EQ(0, vertical.layout.horizontalBack.width);
    D6R_REQUIRE_EQ(0, vertical.layout.horizontalForward.width);
    D6R_REQUIRE(!hasText(vertical, "<") && !hasText(vertical, ">"));
    D6R_REQUIRE(std::any_of(vertical.commands.begin(), vertical.commands.end(), [](const auto &c) {
        return c.text.find("Rows ") == 0;
    }));
    D6R_REQUIRE(std::none_of(vertical.commands.begin(), vertical.commands.end(), [](const auto &c) {
        return c.text.find("Position ") != std::string::npos;
    }));
    tall.scope = Scope::NetworkHost;
    const auto host = compose(tall, 850, 700);
    D6R_REQUIRE(host.bounds.vertical > 0);
    sameRect({}, host.layout.status);
    D6R_REQUIRE_EQ(16, host.layout.panel.y);
    D6R_REQUIRE_EQ(16, host.layout.footer.y - host.layout.panel.y - host.layout.panel.height);

    wide.cumulative.rows.front().cells.front() += " • Departed";
    const Rect lobbyViewport{50, 401, 492, 152};
    const auto lobbyWide = composeLobbyTable(wide.cumulative, lobbyViewport, {});
    D6R_REQUIRE_EQ(0, lobbyWide.bounds.vertical);
    D6R_REQUIRE(lobbyWide.bounds.horizontal > 0);
    D6R_REQUIRE(lobbyWide.layout.horizontalBack.width > 0 && lobbyWide.layout.horizontalForward.width > 0);
    D6R_REQUIRE(hasText(lobbyWide, "Position 1-61/121 • ←/→"));
    const auto clamped = composeLobbyTable(wide.cumulative, lobbyViewport, {0, INT_MAX});
    D6R_REQUIRE_EQ(476, clamped.scroll.horizontal); // 59 whole glyphs plus half a glyph.
    D6R_REQUIRE(hasText(clamped, "Position 61-121/121 • ←/→"));
    const auto lobbyTall = composeLobbyTable(tall.cumulative, lobbyViewport, {});
    D6R_REQUIRE(lobbyTall.bounds.vertical > 0);
    D6R_REQUIRE_EQ(0, lobbyTall.bounds.horizontal);
    sameRect({}, lobbyTall.layout.horizontalBack);
    sameRect({}, lobbyTall.layout.horizontalForward);
    D6R_REQUIRE(std::any_of(lobbyTall.commands.begin(), lobbyTall.commands.end(), [](const auto &c) {
        return c.text.find("Rows ") == 0 && c.text.find("Position ") == std::string::npos;
    }));
}

D6R_TEST_CASE("Fitting compact local table has actual interim width no navigation and no reserved network rows") {
    auto model = ordinary();
    model.completedRounds = model.roundLimit = 1;
    model.cumulative.rows = {{{"Ada", "0", "0", "0", " 0.00", "1"}},
                             {{"Bea", "0", "0", "1", " 0.00", "-1"}},
                             {{"Cora", "0", "0", "1", " 0.00", "-1"}}};
    const auto plan = compose(model, 1280, 900);
    D6R_REQUIRE_EQ(512, plan.layout.panel.width); // OVER-02:(longest4+26)*16+32.
    D6R_REQUIRE_EQ(256, plan.layout.panel.height);
    D6R_REQUIRE_EQ(384, plan.layout.panel.x);
    D6R_REQUIRE_EQ(322, plan.layout.panel.y);
    D6R_REQUIRE_EQ(0, plan.bounds.vertical); D6R_REQUIRE_EQ(0, plan.bounds.horizontal);
    D6R_REQUIRE_EQ(0, plan.layout.navigation.height);
    D6R_REQUIRE_EQ(0, plan.layout.footer.height); D6R_REQUIRE_EQ(0, plan.layout.status.height);
    D6R_REQUIRE_EQ(0, plan.layout.horizontalBack.width);
    D6R_REQUIRE(!hasText(plan, "<")); D6R_REQUIRE(!hasText(plan, ">"));
    D6R_REQUIRE_EQ(plan.layout.panel.x + 21, findText(plan, "Ada").bounds.x);
    D6R_REQUIRE_EQ(plan.layout.panel.y + 96, findText(plan, "Ada").bounds.y);
    D6R_REQUIRE_EQ(32, findText(plan, "Bea").bounds.y - findText(plan, "Ada").bounds.y);
    model.completedRounds = model.roundLimit = 9999;
    const auto multiDigit = compose(model, 1280, 900);
    sameRect(plan.layout.panel, multiDigit.layout.panel);
    sameRect(plan.layout.roundStatus, multiDigit.layout.roundStatus);
    D6R_REQUIRE_EQ(192, findText(multiDigit, "Rounds: 9999").bounds.width);
    const auto constrained = compose(model, 600, 700);
    model.completedRounds = model.roundLimit = 2147483647;
    const auto limited = compose(model, 600, 700);
    sameRect(constrained.layout.body, limited.layout.body);
    sameRect(findText(constrained, "PTS").bounds, findText(limited, "PTS").bounds);
    sameRect(findText(constrained, "Ada").bounds, findText(limited, "Ada").bounds);
    D6R_REQUIRE_EQ(16, limited.layout.title.x);
    D6R_REQUIRE_EQ(568, limited.layout.title.width);
    D6R_REQUIRE_EQ(limited.layout.title.x, limited.layout.roundStatus.x);
    D6R_REQUIRE_EQ(limited.layout.title.width, limited.layout.roundStatus.width);
    D6R_REQUIRE_EQ(36, limited.layout.roundStatus.height);
    D6R_REQUIRE_EQ(12, limited.layout.panel.y + limited.layout.panel.height -
                       limited.layout.roundStatus.y - limited.layout.roundStatus.height);
    D6R_REQUIRE_EQ(29, findText(limited, "Rounds: 2147483647").size);
    D6R_REQUIRE_EQ(32, findText(limited, "End of Game").size);
    const auto roomy = compose(model, 1280, 900);
    D6R_REQUIRE_EQ(608, roomy.layout.roundStatus.width);
    D6R_REQUIRE_EQ(32, findText(roomy, "Rounds: 2147483647").size);
    sameRect(plan.layout.body, roomy.layout.body);
    sameRect(findText(plan, "PTS").bounds, findText(roomy, "PTS").bounds);
    D6R_REQUIRE_EQ(64, findText(plan, "A").bounds.x - findText(plan, "K").bounds.x - 16);
    // Captions are not stripped from real data by a text-based filter.
    model.cumulative.rows.front().cells[0] = "Match outcome";
    D6R_REQUIRE(hasText(compose(model, 1280, 900), "Match outcome"));
}
