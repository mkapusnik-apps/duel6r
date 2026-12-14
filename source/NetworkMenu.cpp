#include "NetworkMenu.h"
#include "ArenaRoundCounter.h"
#include "GameSettingsPresentation.h"
#include "NetworkRoundSummary.h"
#include "RoundSummaryCounter.h"

#include <SDL2/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <sstream>

#include "Defines.h"
#include "DataException.h"
#include "json/JsonParser.h"
#include "network/NetworkTrustPolicy.h"
#include "network/SecureSession.h"
#ifdef D6_MACOS_PLATFORM
#include "platform/MacLocal.h"
#endif
#ifdef __APPLE__
#include "platform/DarwinChild.h"
#endif

namespace Duel6 {
    namespace {
        std::string networkResources() {
#ifdef D6_MACOS_PLATFORM
            return MacLocal::resourceDirectory();
#else
            return ".";
#endif
        }
        constexpr Int32 CanvasWidth = 850, CanvasHeight = 700;
        constexpr int SetupVisibleRows = 8, SetupFirstRow = 364, SetupHeading = 386;
        constexpr Int32 EndpointFirstBottom = 494, EndpointPitch = 32, EndpointHeight = 24;
        constexpr Int32 EndpointLeft = 224, EndpointWidth = 586;
        constexpr Int32 EndpointSecondBottom = EndpointFirstBottom - EndpointPitch;
        constexpr Int32 HostNameWidth = 292;
        constexpr Int32 HostPortLeft = 584, HostPortWidth = 72;
        constexpr std::size_t MaxHostPortDigits = 5;
        bool hostPortDraftFormat(std::string_view value) {
            return value.size() <= MaxHostPortDigits && value.find_first_not_of("0123456789") == std::string_view::npos;
        }
        constexpr Int32 PasswordBottom = EndpointSecondBottom - EndpointPitch;
        constexpr Int32 HostPasswordRemoveWidth = 104, HostPasswordGap = EndpointPitch - EndpointHeight;
        constexpr Int32 HostPasswordRemoveLeft = EndpointLeft + EndpointWidth - HostPasswordRemoveWidth;
        constexpr Int32 HostPasswordEditorWidth = HostPasswordRemoveLeft - HostPasswordGap - EndpointLeft;
        // The popup shares the Interface field's side edges and starts at its bottom.
        constexpr Int32 InterfacePopupBottom = 202;
        constexpr Int32 InterfaceRowLeft = EndpointLeft + 10, InterfaceRowWidth = EndpointWidth - 20;
        constexpr Int32 InterfaceRowHeight = 24, InterfaceModeBottom = EndpointSecondBottom - 58;
        constexpr std::size_t InterfaceVisibleRows = 5;
        constexpr Int32 InterfaceListInset = 4;
        constexpr Int32 InterfaceListHeight = InterfaceVisibleRows * InterfaceRowHeight + 2 * InterfaceListInset;
        constexpr Int32 InterfaceListTop = InterfaceModeBottom - 20;
        constexpr Int32 InterfaceListBottom = InterfaceListTop - InterfaceListHeight;
        constexpr Int32 InterfaceCloseWidth = 108, InterfaceCloseHeight = 28;
        constexpr Int32 InterfaceCloseLeft = EndpointLeft + EndpointWidth - 12 - InterfaceCloseWidth;
        constexpr Int32 InterfaceCloseBottom = InterfaceListBottom - 7 - InterfaceCloseHeight;
        constexpr Int32 InterfaceRetainedFeedbackY = 220, InterfaceEmptyFeedbackY = 336;

        constexpr Int32 interfaceOptionBottom(std::size_t row) {
            return InterfaceListTop - InterfaceListInset - (static_cast<Int32>(row) + 1) * InterfaceRowHeight;
        }

        constexpr Int32 LobbyReadyLeft = 40;
        constexpr Int32 LobbyStartLeft = 408, LobbyActionBottom = 54, LobbyActionHeight = 24;
        constexpr char LobbyReadinessReasonSuffix[] = " to be ready.";
        constexpr Int32 LobbyResultLeft = 32, LobbyResultBottom = 135;
        constexpr Int32 LobbyResultWidth = 534, LobbyResultHeight = 215;
        constexpr Int32 LobbyResultWheelRight = 818;
        constexpr FinalSummaryPresentation::Rect LobbyTableViewport{50, 401, LobbyResultWidth - 42, 152};
        constexpr Int32 LobbySettingsLeft = 578, LobbySettingsRight = 816;
        constexpr Int32 LobbySettingsTop = 482, LobbyRetainedSettingsBottom = 196;

        const char *lobbyTitle(bool host) {
            return host ? "Network Lobby (Host)" : "NETWORK LOBBY";
        }

        constexpr Int32 lobbyReadyWidth(bool host) {
            return host ? 88 : 220;
        }
        constexpr Float32 CanvasMaximumScale = 1.35f;
        constexpr int BrowserVisibleRows = 10;
        constexpr int BrowserDetailFocus = 7, BrowserRosterFocus = 8;
        constexpr int BrowserDetailX = 40, BrowserRosterX = 429, BrowserDetailWidth = 381;
        constexpr int BrowserDetailBottom = 116, BrowserDetailTop = 228, BrowserLinePitch = 18;
        constexpr int BrowserRosterBottom = 134, BrowserRosterTop = BrowserDetailTop;
        constexpr int BrowserDetailLines = 6, BrowserDetailColumns = 47, BrowserRosterRows = 5, BrowserRosterColumns = 44;
        constexpr int BrowserFocusOrder[] = {0, BrowserDetailFocus, BrowserRosterFocus, 4, 5, 1, 3, 6, 2};
        struct SetupFooterBounds {
            Int32 primaryX, primaryY, backX, backY;
        };
        constexpr SetupFooterBounds HostSetupFooter{117, 38, 433, 38};
        constexpr SetupFooterBounds JoinSetupFooter{275, 82, 275, 38};
        struct BrowserAction {
            int focus;
            Int32 x, y, width, height;
            const char *caption;
        };
        // Shared visual and pointer bounds for browser actions.
        constexpr BrowserAction BrowserActions[] = {
            {4, 32, 72, 250, 24, "Previous page"},
            {5, 568, 72, 250, 24, "Next page"},
            {1, 32, 32, 250, 32, "Join selected"},
            {3, 300, 32, 250, 32, "Direct connect"},
            {6, 568, 32, 250, 32, "Back"},
            {2, 706, 518, 112, 24, "Refresh"}
        };

        Float32 canvasScale(Int32 width, Int32 height) {
            return std::min(CanvasMaximumScale,
                    std::min(Float32(width) / CanvasWidth, Float32(height) / CanvasHeight));
        }

        std::string onOff(bool value) { return value ? "On" : "Off"; }

        std::string directoryPhase(const Client::DirectoryListing &row) {
            return row.phase == "idle" ? "Idle" : row.phase == "lobby" ? "Lobby"
                : row.phase == "first-round" ? "Round 1" : row.phase == "reserved" ? "Reserved"
                : row.phase == "cleanup" ? "Cleanup" : "Started";
        }

        const char *directoryMode(const Client::DirectoryListing &row) {
            const auto *mode = row.mode == "deathmatch" ? "Deathmatch" : row.mode == "predator" ? "Predator"
                : row.mode == "teams" ? "Team deathmatch" : nullptr;
            if (!mode) return ""; // The directory decoder rejects unrecognized modes.
            return row.dedicated() && row.phase == "idle" ? "Not set" : mode;
        }

        const char *directoryAccess(const Client::DirectoryListing &row, bool unconfirmed) {
            if (unconfirmed) return "Unconfirmed";
            const auto admission = row.admissionState();
            if (admission == "busy") return "Busy";
            if (admission == "closed") return "Closed";
            if (admission == "full") return "Full";
            if (admission == "open") return row.passwordRequired ? "Restricted" : "Open";
            return "";
        }

        std::size_t utf8Length(std::string_view value);
        std::string utf8Slice(const std::string &value, std::size_t first, std::size_t characters);
        void appendWrapped(std::vector<std::string> &lines, const std::string &text, std::size_t width) {
            for (std::size_t offset = 0; offset < utf8Length(text); offset += width)
                lines.push_back(utf8Slice(text, offset, width));
        }

        bool publicSecurityFailure(const Client::NetworkRuntimeSnapshot &snapshot) {
            return snapshot.securityFailure
                || snapshot.failure == Network::PublicSession::SecurityFailure
                || snapshot.failure == "Connection not authorized.";
        }

        bool publicSessionEnded(const Client::NetworkRuntimeSnapshot &snapshot) {
            return snapshot.publicSession && (snapshot.failure == Network::PublicSession::Maintenance
                || snapshot.failure == Network::PublicSession::ControllerExpired);
        }

        std::string listeningAddressLabel(const std::string &address) {
            if (address.empty()) return "Select an eligible interface";
            const auto scope = Network::Trust::classifyIpv4Literal(address);
            return address + (scope == Network::Trust::EndpointScope::Loopback ? " (Same machine)"
                    : scope == Network::Trust::EndpointScope::PrivateLan ? " (Private LAN)" : " (Public IPv4)");
        }

        std::string levelDisplayName(std::string value) {
            const auto slash = value.find_last_of("/\\");
            if (slash != std::string::npos) value.erase(0, slash + 1);
            const auto extension = value.rfind('.');
            if (extension != std::string::npos) value.erase(extension);
            bool capitalize = true;
            for (char &character: value) {
                if (character == '_' || character == '-') {
                    character = ' ';
                    capitalize = true;
                } else if (capitalize && std::isalpha(static_cast<unsigned char>(character))) {
                    character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
                    capitalize = false;
                } else capitalize = character == ' ';
            }
            return value.empty() ? "Unknown level" : value;
        }

        std::size_t utf8CharacterBytes(unsigned char lead) {
            return lead < 0x80 ? 1 : (lead & 0xe0) == 0xc0 ? 2 : (lead & 0xf0) == 0xe0 ? 3 : 4;
        }

        std::size_t utf8Length(std::string_view value) {
            std::size_t result = 0;
            for (std::size_t offset = 0; offset < value.size(); ++result) {
                const std::size_t bytes = utf8CharacterBytes(static_cast<unsigned char>(value[offset]));
                offset += std::min(bytes, value.size() - offset);
            }
            return result;
        }

        std::size_t utf8ByteOffset(std::string_view value, std::size_t characters) {
            std::size_t offset = 0;
            while (offset < value.size() && characters-- > 0) {
                const std::size_t bytes = utf8CharacterBytes(static_cast<unsigned char>(value[offset]));
                offset += std::min(bytes, value.size() - offset);
            }
            return offset;
        }

        std::string utf8Clipped(const std::string &value, std::size_t characters) {
            if (utf8Length(value) <= characters) return value;
            if (characters <= 1) return value.substr(0, utf8ByteOffset(value, characters));
            return value.substr(0, utf8ByteOffset(value, characters - 1)) + "…";
        }

        std::string utf8Slice(const std::string &value, std::size_t first, std::size_t characters) {
            const std::size_t begin = utf8ByteOffset(value, first);
            const std::string_view remainder(value.data() + begin, value.size() - begin);
            return value.substr(begin, utf8ByteOffset(remainder, characters));
        }

        std::vector<std::string> wrappedLines(const std::string &text, std::size_t columns) {
            std::vector<std::string> lines;
            for (std::size_t offset = 0; offset < text.size();) {
                const auto candidate = offset + utf8ByteOffset(std::string_view(text).substr(offset), columns);
                auto end = candidate;
                if (candidate < text.size()) {
                    const auto space = text.rfind(' ', candidate);
                    if (space != std::string::npos && space > offset) end = space;
                }
                lines.push_back(text.substr(offset, end - offset));
                offset = end;
                while (offset < text.size() && text[offset] == ' ') ++offset;
            }
            return lines;
        }

        bool directoryExpired(const Client::DirectoryListing &row) {
            return row.expiresAt <= std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
        }

        struct BrowserDetails {
            std::vector<std::string> fields, reason;
            int visibleFields() const { return BrowserDetailLines - static_cast<int>(reason.size()); }
            int maximumScroll() const { return std::max(0, static_cast<int>(fields.size()) - visibleFields()); }
        };

        BrowserDetails browserDetails(const Client::DirectoryListing *selected, bool available, bool unconfirmed,
                                      bool missingSelection) {
            BrowserDetails result;
            std::string reason;
            if (selected) {
                if (selected->sessionName)
                    appendWrapped(result.fields, "Session name: " + *selected->sessionName, BrowserDetailColumns);
                appendWrapped(result.fields, "Session: " + selected->sessionId, BrowserDetailColumns);
                appendWrapped(result.fields, std::string("Mode: ") + directoryMode(*selected), BrowserDetailColumns);
                appendWrapped(result.fields, "Endpoint: " + selected->endpoint.host + ":" + std::to_string(selected->endpoint.port),
                              BrowserDetailColumns);
                appendWrapped(result.fields, selected->passwordRequired ? "Protection: Password" : "Protection: No password",
                              BrowserDetailColumns);
                if (Network::Trust::classifyIpv4Literal(selected->endpoint.host) == Network::Trust::EndpointScope::Loopback) {
                    for (const auto *note: {"Same-machine endpoint. Only clients on the host machine can connect.",
                                           "Loopback address; not verified as the advertised host on this machine."}) {
                        const auto lines = wrappedLines(note, BrowserDetailColumns);
                        result.fields.insert(result.fields.end(), lines.begin(), lines.end());
                    }
                }
                if (selected->joinable() && selected->phase == "started")
                    reason = "Match in progress. Your players join next round if admitted.";
                if (selected->joinable() && selected->phase == "final-round")
                    reason = "Final round in progress. You may not play in this match if admitted.";
                if (!selected->joinable()) reason = (selected->players >= selected->capacity ? "Session is full. " : "")
                    + std::string(selected->admissionState() == "busy" ? "Cleanup in progress. Admission is temporarily unavailable."
                        : selected->admissionState() == "closed" ? "Admission is closed." : "");
                if (directoryExpired(*selected)) reason = "Session listing expired. Refresh before joining.";
            } else if (available && missingSelection) {
                reason = "Session is no longer listed. Refresh and reselect.";
            }
            if (unconfirmed || !available) reason = "Refresh successfully before joining. Availability unconfirmed.";
            result.reason = wrappedLines(reason, selected ? BrowserDetailColumns : 96);
            return result;
        }

        int rosterMaximumLine(const std::vector<std::string> &names) {
            return std::max(0, static_cast<int>(names.size()) - BrowserRosterRows);
        }

        int rosterMaximumColumn(const std::vector<std::string> &names) {
            int width = 0;
            for (const auto &name: names) width = std::max(width, static_cast<int>(utf8Length(name)));
            return std::max(0, width - BrowserRosterColumns);
        }

        bool pointerInside(Int32 x, Int32 y, Int32 left, Int32 bottom, Int32 width, Int32 height) {
            return x >= left && x < left + width && y >= bottom && y < bottom + height;
        }

        std::string outcome(const Network::Replication::CanonicalState &state,
                            const Network::Replication::RoundOutcomeState &value, bool namedTeam = false) {
            if (value.noWinner) return "No winner";
            if (value.winningTeam) return "Team " + (namedTeam ? NetworkRoundSummary::teamName(value.winningTeam)
                                                              : std::to_string(value.winningTeam));
            std::string result;
            for (const auto id: value.winnerPlayerIds) {
                const auto player = std::find_if(state.players.begin(), state.players.end(),
                        [id](const auto &entry) { return entry.playerId == id; });
                if (!result.empty()) result += ", ";
                result += player == state.players.end() ? "Player " + std::to_string(id)
                                                        : player->displayName;
            }
            return result.empty() ? "Pending" : result;
        }

        std::string nonFinalRoundOutcome(const Network::Replication::CanonicalState &state) {
            return "Round outcome: " + outcome(state, state.score.winner, true);
        }

        bool tabScoreVisible(bool enabled, const Client::NetworkRuntimeSnapshot &snap) {
            // Automatic round summaries own the surface and ranking input; keep
            // the toggle itself unchanged so it can return with live play.
            return enabled && (!snap.canonical || snap.canonical->phase != Network::Replication::Phase::RoundSummary);
        }

        bool showPracticeCue(const Network::Replication::CanonicalState &state,
                             Network::Replication::Identity localParticipantId, bool confirmedPredatorDeparted) {
            namespace R = Network::Replication;
            if (!state.round || localParticipantId == 0) return false;

            std::size_t members = 0;
            bool locallyPlayable = false, opposingTeams = false;
            std::uint8_t firstTeam = 0;
            for (const auto &player: state.players) {
                if (player.lifeState == R::LifeState::Alive || player.lifeState == R::LifeState::Dead) {
                    if (members++ == 0) firstTeam = player.team;
                    opposingTeams |= player.team != firstTeam;
                    locallyPlayable |= player.lifeState == R::LifeState::Alive
                        && player.ownerParticipantId == localParticipantId;
                }
            }
            if (!locallyPlayable) return false;

            // NET-SOLO-002 counts spawned membership, including dead and reserved
            // actors. Local playability gates only the cue, not the opposition rule.
            if (state.settings.mode == "Deathmatch") return members < 2;
            if (state.settings.mode == "Team deathmatch") return !opposingTeams;
            if (state.settings.mode == "Predator") return members < 2 || confirmedPredatorDeparted;
            return false;
        }

        struct MatchFocus {
            bool advance;
            bool roundSummary;
            int session() const { return advance ? 1 : 0; }
            int ranking() const { return session() + 1; }
            int count() const { return ranking() + roundSummary; }
        };

        MatchFocus matchFocus(const Client::NetworkRuntimeSnapshot &snap) {
            return {snap.host && snap.canonical && NetworkRoundSummary::applies(*snap.canonical),
                    snap.canonical && snap.canonical->phase == Network::Replication::Phase::RoundSummary};
        }

        std::uint64_t roundEndSeconds(std::uint64_t ticks) {
            return std::max<std::uint64_t>(1, ticks / 60 + (ticks % 60 != 0));
        }

        std::string outcomeHeading(const Network::Replication::RoundOutcomeState &value) {
            if (value.noWinner) return "No winner";
            if (value.winnerPlayerIds.empty()) return "Pending";
            const auto count = value.winnerPlayerIds.size();
            return (value.winningTeam ? "Team " + std::to_string(value.winningTeam) + " • " : "")
                    + std::to_string(count) + (count == 1 ? " winner" : " winners") + " • See outcome rows";
        }

        std::string participantLabel(const Network::Replication::CanonicalState &state,
                                     Network::Replication::Identity id) {
            const auto found = std::find_if(state.participants.begin(), state.participants.end(),
                    [id](const auto &value) { return value.participantId == id; });
            if (found == state.participants.end()) return "Departed participant";
            return found->host ? "Host" : "Guest " + std::to_string(
                    static_cast<unsigned>(std::distance(state.participants.begin(), found)) + 1);
        }

        bool confirmedLocalReady(const Client::NetworkRuntimeSnapshot &snap) {
            if (!snap.canonical) return false;
            const auto &participants = snap.canonical->participants;
            const auto participant = std::find_if(participants.begin(), participants.end(),
                    [&snap](const auto &value) { return value.participantId == snap.localParticipantId; });
            return participant != participants.end() && participant->ready;
        }

        std::string playerLifecycleLabel(const Network::Replication::CanonicalState &state,
                                         const Network::Replication::PlayerState &player) {
            if (player.lifeState == Network::Replication::LifeState::Departed) return "Departed";
            if (player.lifeState == Network::Replication::LifeState::Dead) return "Dead";
            if (player.lifeState == Network::Replication::LifeState::Waiting) return "Waiting";
            const auto owner = std::find_if(state.participants.begin(), state.participants.end(), [&](const auto &value) {
                return value.participantId == player.ownerParticipantId;
            });
            return owner != state.participants.end()
                   && owner->connection == Network::Replication::ConnectionState::Reconnecting
                   ? "Reconnecting" : std::string();
        }

        struct RankingLine {
            std::string text;
            Color color;
        };

        std::vector<RankingLine> rankingLines(const Network::Replication::CanonicalState &state) {
            std::vector<RankingLine> lines;
            static const char *teamNames[] = {"", "Alpha", "Bravo", "Charlie", "Delta"};
            if (!state.score.teamRanking.empty()) {
                for (const auto team: state.score.teamRanking) {
                    if (team == 0 || team >= 5) continue;
                    const auto total = team <= state.score.teamTotals.size() ? state.score.teamTotals[team - 1] : 0;
                    const Color color = team == 1 ? Color::RED : team == 2 ? Color::GREEN
                            : team == 3 ? Color::YELLOW : Color::MAGENTA;
                    lines.push_back({std::string(teamNames[team]) + "  " + std::to_string(total), color});
                    for (const auto id: state.score.ranking) {
                        const auto player = std::find_if(state.players.begin(), state.players.end(),
                                [id, team](const auto &entry) { return entry.playerId == id && entry.team == team; });
                        if (player == state.players.end()) continue;
                        const auto score = std::find_if(state.score.players.begin(), state.score.players.end(),
                                [id](const auto &entry) { return entry.playerId == id; });
                        const std::string lifecycle = playerLifecycleLabel(state, *player);
                        lines.push_back({"  " + utf8Clipped(player->displayName, lifecycle.empty() ? 18 : 12) + "  "
                                + (score == state.score.players.end() ? "0" : std::to_string(score->cumulativePoints))
                                + (lifecycle.empty() ? std::string() : " • " + lifecycle),
                                player->lifeState == Network::Replication::LifeState::Waiting ? Color::WHITE
                                    : player->lifeState == Network::Replication::LifeState::Alive ? Color::YELLOW : Color::RED});
                    }
                }
            } else {
                for (std::size_t rank = 0; rank < state.score.ranking.size(); ++rank) {
                    const auto id = state.score.ranking[rank];
                    const auto player = std::find_if(state.players.begin(), state.players.end(),
                            [id](const auto &entry) { return entry.playerId == id; });
                    if (player == state.players.end()) continue;
                    const auto score = std::find_if(state.score.players.begin(), state.score.players.end(),
                            [id](const auto &entry) { return entry.playerId == id; });
                    const std::string lifecycle = playerLifecycleLabel(state, *player);
                    lines.push_back({std::to_string(rank + 1) + ". "
                            + utf8Clipped(player->displayName, lifecycle.empty() ? 24 : 16) + "  "
                            + (score == state.score.players.end() ? "0" : std::to_string(score->cumulativePoints))
                            + (lifecycle.empty() ? std::string() : " • " + lifecycle),
                            player->lifeState == Network::Replication::LifeState::Waiting ? Color::WHITE
                                : player->lifeState == Network::Replication::LifeState::Alive ? Color::YELLOW : Color::RED});
                }
            }
            return lines;
        }

        // Display-only sums retain replicated counters without narrowing them to
        // Person's Int32 storage, including teams whose totals exceed UInt64.
        struct ResultScoreTotal {
            static constexpr std::uint64_t Base = 1000000000;
            std::array<std::uint32_t, 3> digits{};
            void add(std::uint64_t value) {
                for (auto &digit: digits) {
                    const auto sum = digit + value % Base;
                    value = value / Base + sum / Base;
                    digit = static_cast<std::uint32_t>(sum % Base);
                }
            }
            std::string text() const {
                std::ostringstream out;
                bool started = false;
                for (auto i = digits.size(); i-- > 0;) {
                    if (!started && !digits[i] && i) continue;
                    if (started) out << std::setw(9) << std::setfill('0');
                    out << digits[i]; started = true;
                }
                return out.str();
            }
            float asFloat() const {
                long double value = 0;
                for (auto i = digits.size(); i-- > 0;) value = value * Base + digits[i];
                return static_cast<float>(value);
            }
        };

        std::string resultPoints(ResultScoreTotal positive, ResultScoreTotal negative) {
            const bool below = std::lexicographical_compare(positive.digits.rbegin(), positive.digits.rend(),
                                                            negative.digits.rbegin(), negative.digits.rend());
            if (below) std::swap(positive, negative);
            std::int64_t borrow = 0;
            for (std::size_t i = 0; i < positive.digits.size(); ++i) {
                auto digit = std::int64_t(positive.digits[i]) - negative.digits[i] - borrow;
                borrow = digit < 0 ? 1 : 0;
                if (borrow) digit += static_cast<std::int64_t>(ResultScoreTotal::Base);
                positive.digits[i] = static_cast<std::uint32_t>(digit);
            }
            return (below ? "-" : "") + positive.text();
        }

        std::string resultRatio(float kills, float deaths) {
            // Same float division/truncated hundredths and zero-death convention
            // as Person and the existing non-final network score presentation.
            const float ratio = deaths ? kills / deaths : kills;
            const auto whole = std::floor(static_cast<long double>(ratio));
            std::ostringstream out;
            out << std::fixed << std::setprecision(0) << std::setw(2) << whole << '.' << std::setw(2) << std::setfill('0')
                << static_cast<int>((ratio - static_cast<float>(whole)) * 100);
            return out.str();
        }

        std::string resultTeamName(unsigned team) {
            static const char *teams[] = {"", "Alpha", "Bravo", "Charlie", "Delta"};
            return team <= 4 ? teams[team] : "";
        }

        const Network::Replication::RetainedResultPlayer *resultPlayer(
                const Network::Replication::RetainedResultView &result, Network::Replication::Identity id) {
            const auto found = std::find_if(result.players.begin(), result.players.end(),
                    [id](const auto &p) { return p.playerId == id; });
            return found == result.players.end() ? nullptr : &*found;
        }

        FinalSummaryPresentation::Table resultScoreTable(
                const Network::Replication::RetainedResultView &result, bool showDepartures = false) {
            namespace F = FinalSummaryPresentation;
            namespace R = Network::Replication;
            auto table = F::scoreTable();
            if (!result.completedRounds) return table;
            const auto playerRow = [showDepartures](const R::RetainedResultPlayer &player, bool nested) {
                const auto &s = player.cumulative;
                return F::Row{{player.displayName + (showDepartures && player.departed ? " • Departed" : ""),
                    std::to_string(s.kills), std::to_string(s.assists),
                    std::to_string(s.deaths), resultRatio(float(s.kills), float(s.deaths)), std::to_string(s.totalPoints)}, nested};
            };
            if (result.teams.empty()) {
                for (const auto &player: result.players)
                    if (player.cumulative.roundsPlayed) table.rows.push_back(playerRow(player, false));
                return table;
            }
            static const Color colors[] = {Color::WHITE, Color(255,0,0), Color(0,255,0), Color(255,255,0), Color(255,0,255)};
            for (const auto &team: result.teams) {
                std::vector<F::Row> children;
                ResultScoreTotal kills, assists, deaths, positive, negative;
                for (const auto id: team.rankedPlayerIds) if (const auto *player = resultPlayer(result, id))
                    if (const auto &s = player->cumulative; s.roundsPlayed) {
                        children.push_back(playerRow(*player, true));
                        kills.add(s.kills); assists.add(s.assists); deaths.add(s.deaths);
                        if (s.totalPoints >= 0) positive.add(static_cast<std::uint64_t>(s.totalPoints));
                        else negative.add(static_cast<std::uint64_t>(-(s.totalPoints + 1)) + 1);
                    }
                F::Row row{{resultTeamName(team.team), kills.text(), assists.text(), deaths.text(),
                        resultRatio(kills.asFloat(), deaths.asFloat()), resultPoints(positive, negative)}};
                row.teamColor = colors[team.team]; row.teamSeparatorBefore = !table.rows.empty();
                table.rows.push_back(std::move(row));
                table.rows.insert(table.rows.end(), children.begin(), children.end());
            }
            return table;
        }

        struct VisibleWindow {
            std::size_t first = 0;
            std::size_t count = 0;
        };

        struct LobbyControlRectangles {
            Int32 bottom = 0;
        };

        constexpr Int32 LobbyPersonLeft = 48;
        constexpr Int32 LobbyPersonWidth = 176;
        constexpr Int32 LobbyControlLeft = 228;
        constexpr Int32 LobbyControlWidth = 170;
        constexpr Int32 LobbyControlRowHeight = 18;
        constexpr Int32 LobbyRetainedReorderBottom = 372, LobbyRetainedReorderHeight = 18;

        struct LobbySettingRectangle {
            Int32 left = 0;
            Int32 bottom = 0;
            Int32 width = 0;
            Int32 height = 0;
        };

        using SettingRow = GameSettingsPresentation::Row;
        // Focus IDs stay in activation order, independently of screen position.
        constexpr std::array LobbySettingFocusOrder{
                SettingRow::Mode, SettingRow::Teams, SettingRow::FriendlyFire, SettingRow::LevelPlan,
                SettingRow::Level, SettingRow::Rounds, SettingRow::Assistance, SettingRow::QuickLiquid,
                SettingRow::BurnableTrees};

        std::optional<LobbySettingRectangle> lobbySettingRectangle(SettingRow row, bool team) {
            using namespace GameSettingsPresentation;
            if (!visible(row, team)) return std::nullopt;
            return LobbySettingRectangle{LobbySettingsLeft + 6, stackY(row, team, 427), 226, 19};
        }

        std::optional<int> lobbySettingHit(Int32 x, Int32 y, bool team) {
            for (std::size_t index = 0; index < LobbySettingFocusOrder.size(); ++index) {
                const auto rect = lobbySettingRectangle(LobbySettingFocusOrder[index], team);
                if (rect && pointerInside(x, y, rect->left, rect->bottom, rect->width, rect->height))
                    return static_cast<int>(index);
            }
            return std::nullopt;
        }

        LobbyControlRectangles lobbyControlRectangles(std::size_t offset, bool retained) {
            return {(retained ? 352 : 243) - static_cast<Int32>(offset) * LobbyControlRowHeight};
        }

        VisibleWindow localControlWindow(int focus, std::size_t playerCount, bool retained) {
            if (playerCount == 0) return {};
            const bool focused = focus >= 0 && focus < static_cast<int>(playerCount) * 2;
            const std::size_t selected = focused ? static_cast<std::size_t>(focus / 2) : 0;
            if (retained) return {selected, 1};
            const std::size_t first = selected > 7 ? selected - 7 : 0;
            return {first, std::min<std::size_t>(8, playerCount - first)};
        }

        VisibleWindow retainedReorderWindow(int focus, std::size_t rosterCount, int focusBase) {
            return focus >= focusBase && focus < focusBase + static_cast<int>(rosterCount)
                    ? VisibleWindow{static_cast<std::size_t>(focus - focusBase), 1} : VisibleWindow{};
        }

        bool retainedResult(const Client::NetworkRuntimeSnapshot &snapshot) {
            return snapshot.journey == Client::NetworkJourney::Lobby && snapshot.canonical
                    && snapshot.canonical->result.available;
        }

        int resultFocusIndex(const Client::NetworkRuntimeSnapshot &snapshot, std::size_t localPlayerCount) {
            if (snapshot.journey == Client::NetworkJourney::Summary) return snapshot.host ? 2 : 1;
            if (retainedResult(snapshot)) {
                const std::size_t roster = snapshot.host && snapshot.canonical
                        ? snapshot.canonical->players.size() : 0;
                return static_cast<int>(localPlayerCount) * 2
                        + (snapshot.host ? 12 + static_cast<int>(roster) : 2);
            }
            return -1;
        }

        int publicationFocusIndex(const Client::NetworkRuntimeSnapshot &snapshot, std::size_t localPlayerCount) {
            if (!snapshot.host || snapshot.publicSession || snapshot.journey != Client::NetworkJourney::Lobby) return -1;
            const int result = resultFocusIndex(snapshot, localPlayerCount);
            return result >= 0 ? result + 1 : static_cast<int>(localPlayerCount * 2 + 12
                + (snapshot.canonical ? snapshot.canonical->players.size() : 0));
        }

        struct RoundPanelLayout {
            Int32 width, height, footerHeight;
            std::size_t visibleRows;
            std::vector<std::string> outcomeRows;
        };

        RoundPanelLayout roundPanelLayout(const Network::Replication::CanonicalState &state, Int32 width, Int32 height) {
            RoundPanelLayout layout{};
            layout.width = std::min<Int32>(786, width - 64);
            layout.outcomeRows = wrappedLines("Round outcome: " + outcome(state, state.score.winner),
                                             static_cast<std::size_t>((layout.width - 64) / 8));
            layout.footerHeight = 52 + static_cast<Int32>(layout.outcomeRows.size()) * 18;
            layout.height = std::min<Int32>(108 + layout.footerHeight
                    + static_cast<Int32>(rankingLines(state).size()) * 18, height - 200);
            layout.visibleRows = static_cast<std::size_t>(std::max<Int32>(1,
                    (layout.height - 88 - layout.footerHeight) / 18 + 1));
            return layout;
        }

        std::size_t rankingMaximumScroll(
                const Network::Replication::CanonicalState &state, Int32 width, Int32 height, bool roundSummary,
                int statusRows) {
            if (roundSummary && NetworkRoundSummary::applies(state)) {
                return NetworkRoundSummary::layout(NetworkRoundSummary::rows(state),
                        nonFinalRoundOutcome(state), width, height, 0, statusRows).maximumFirst;
            }
            const auto count = rankingLines(state).size();
            std::size_t visible = static_cast<std::size_t>(std::max<Int32>(1, (height - 160) / 16));
            if (roundSummary) {
                visible = roundPanelLayout(state, width, height).visibleRows;
            }
            return count > visible ? count - visible : 0;
        }

        struct LobbyParticipantLayout {
            Int32 top, bottom, width, firstRowY;
            std::size_t rows;
        };

        bool liveOrdinaryLobby(const Client::NetworkRuntimeSnapshot &snap) {
            return snap.journey == Client::NetworkJourney::Lobby && snap.canonical && !snap.canonical->result.available;
        }

        constexpr Int32 LobbyRetryLeft = 40, LobbyRetryWidth = 650;
        constexpr Int32 lobbyRetryBottom(bool live) { return live ? 524 : 500; }
        constexpr Int32 lobbyRetryHeight(bool live) { return live ? 20 : 24; }

        std::optional<Int32> lobbyRetryTarget(const Client::NetworkRuntimeSnapshot &snap) {
            if (snap.journey != Client::NetworkJourney::Lobby || !snap.host || snap.publicSession
                || snap.directoryAvailable || snap.directoryRegistering) return std::nullopt;
            return lobbyRetryBottom(liveOrdinaryLobby(snap));
        }

        constexpr LobbyParticipantLayout lobbyParticipantLayout(bool live, bool retained, bool host, bool dedicated) {
            if (live) {
                const Int32 top = host ? (dedicated ? 540 : 520) : 512;
                const Int32 bottom = host ? 380 : 392;
                const Int32 first = top - 56;
                return {top, bottom, 526, first, static_cast<std::size_t>(1 + (first - bottom - 4) / 18)};
            }
            if (retained) return host || dedicated ? LobbyParticipantLayout{476, 410, 358, 416, 1}
                                                  : LobbyParticipantLayout{500, 410, 358, 440, 2};
            if (host) return {dedicated ? 488 : 482, 380, 526, 422, 3};
            return {dedicated ? 476 : 482, 392, 526, 416, 2};
        }

        struct OrdinaryLobbyRosterLayout {
            Int32 top, bottom;
            std::size_t rows;

            Int32 rowBottom(std::size_t offset) const { return top - 65 - static_cast<Int32>(offset) * 24; }
        };

        constexpr OrdinaryLobbyRosterLayout ordinaryLobbyRosterLayout(bool host) {
            return host ? OrdinaryLobbyRosterLayout{372, 160, 7} : OrdinaryLobbyRosterLayout{384, 196, 6};
        }

        std::size_t lobbyListMaximumScroll(std::size_t count, std::size_t rows) {
            return count > rows ? count - rows : 0;
        }

        VisibleWindow lobbyListWindow(std::size_t scroll, std::size_t count, std::size_t rows) {
            return {std::min(scroll, lobbyListMaximumScroll(count, rows)), std::min(count, rows)};
        }

        std::size_t lobbyMaximumScroll(const Network::Replication::CanonicalState &state, bool host, bool dedicated) {
            return std::max(lobbyListMaximumScroll(state.participants.size(), lobbyParticipantLayout(true, false, host, dedicated).rows),
                            lobbyListMaximumScroll(state.players.size(), ordinaryLobbyRosterLayout(host).rows));
        }
    }

    NetworkMenu::NetworkMenu(AppService &value, GameResources &resources,
                             Texture bannerTexture, std::function<void()> backgroundRenderer,
                             std::function<void()> mainMenuRenderer)
            : service(value), renderer(value.getVideo().getRenderer()), font(value.getFont()),
              controlsManager(value.getControlsManager()), worldPresenter(value, resources),
              menuBannerTexture(bannerTexture), renderMenuBackground(std::move(backgroundRenderer)),
              renderMainMenu(std::move(mainMenuRenderer)), entryRuntimeAvailable(Network::SecureSession::supported()) {}

    void NetworkMenu::open(std::vector<Client::NetworkLocalPlayer> players,
                           Network::HostComposition::Setup setup,
                           std::vector<std::string> persons,
                           std::vector<std::string> levels,
                           std::function<PlayerAppearance(const std::string &)> resolver) {
        runtime.reset(); localPlayers = std::move(players); hostSetup = std::move(setup);
        resolveAppearance = std::move(resolver);
        if (resolveAppearance)
            for (auto &player: localPlayers) player.appearance = resolveAppearance(player.name);
        preferredTeamCount = hostSetup.teamCount >= 2 ? hostSetup.teamCount : 2;
        preferredFriendlyFire = hostSetup.friendlyFire;
        if (hostSetup.mode != "Team deathmatch") {
            hostSetup.teamCount = 0; hostSetup.friendlyFire = false;
        }
        availablePersons = std::move(persons); availableLevels = std::move(levels);
        worldPresenter.setCanonicalLevels(availableLevels);
        listening = {}; hostAddressSelectorOpen = false;
        hostAddressHighlight = 0; hostAddressScroll = 0;
        (void) refreshHostAddresses(true);
        for (auto &player: localPlayers)
            if (player.controlDescription.empty() && player.controls)
                player.controlDescription = player.controls->getDescription();
        setupScreen = SetupScreen::Entry; focus = 0; setupScroll = 0; retainedScroll = {};
        setupPersonsScroll = setupPlayersScroll = 0;
        finalScroll = {}; finalSession = 0; finalMatch = 0;
        rankingScroll = 0;
        confirmation = departure = Confirmation::None; scoreOverlay = false;
        consumedKeyboardActions = 0; previousRoundSummary = false;
        sampleNavigationOnOpen = true;
        failureBackPress = {}; failureSessionBackPress = {}; failureConfirmPress = {};
        renderedLobbySettings.reset();
        renderedFinalActions.reset();
        renderingJourney = Client::NetworkJourney::Inactive;
        controllerConfirmPress = {}; keyboardConfirmPress = {};
        lastJourney = Client::NetworkJourney::Inactive;
        lastStableJourney = Client::NetworkJourney::Inactive;
        Context::push(*this);
    }

    bool NetworkMenu::refreshHostAddresses(bool initialSelection) {
        (void) initialSelection;
        const bool closeFocused = hostAddressSelectorOpen && hostAddressHighlight == hostAddresses.size() + 1;
        const auto retained = hostAddressHighlight > 0 && hostAddressHighlight <= hostAddresses.size()
                ? hostAddresses[hostAddressHighlight - 1] : std::string();
        listening.available = Network::Trust::localListenerAddresses();
        hostAddresses = listening.rows();
        if (closeFocused) hostAddressHighlight = hostAddresses.size() + 1;
        if (!retained.empty()) {
            const auto found = std::find(hostAddresses.begin(), hostAddresses.end(), retained);
            hostAddressHighlight = found == hostAddresses.end() ? 0 : static_cast<std::size_t>(found - hostAddresses.begin()) + 1;
        }
        hostAddressScroll = std::min(hostAddressScroll, hostAddresses.size() > InterfaceVisibleRows
                ? hostAddresses.size() - InterfaceVisibleRows : 0);
        return listening.validation().empty();
    }

    std::vector<std::string> NetworkMenu::additionalListenHosts() const {
        if (listening.all || listening.selected.empty()) return {};
        return {listening.selected.begin() + 1, listening.selected.end()};
    }

    std::string NetworkMenu::listeningSummary() const {
        if (listening.all) return "Listen on all (0.0.0.0)";
        if (listening.selected.empty()) return "Explicit: no addresses selected";
        if (!listening.validation().empty()) return "Explicit: selection unavailable";
        if (listening.selected.size() == 1) return listeningAddressLabel(listening.selected.front());
        return "Explicit: " + std::to_string(listening.selected.size()) + " addresses";
    }

    void NetworkMenu::moveListeningFocus(int direction) {
        const auto count = hostAddresses.size() + 2;
        do {
            hostAddressHighlight = static_cast<std::size_t>((static_cast<int>(hostAddressHighlight)
                    + direction + static_cast<int>(count)) % static_cast<int>(count));
        } while (listening.all && hostAddressHighlight > 0 && hostAddressHighlight <= hostAddresses.size());
        if (hostAddressHighlight > 0 && hostAddressHighlight <= hostAddresses.size()) {
            const auto row = hostAddressHighlight - 1;
            if (row < hostAddressScroll) hostAddressScroll = row;
            if (row >= hostAddressScroll + InterfaceVisibleRows) hostAddressScroll = row - InterfaceVisibleRows + 1;
        }
    }

    void NetworkMenu::activateListeningChoice() {
        const bool previousAll = listening.all;
        const auto previousSelected = listening.selected;
        if (hostAddressHighlight == 0) {
            listening.setAll(!listening.all);
            hostAddresses = listening.rows(); hostAddressScroll = 0;
        } else if (hostAddressHighlight <= hostAddresses.size()) {
            listening.toggle(hostAddresses[hostAddressHighlight - 1]);
        } else { hostAddressSelectorOpen = false; focus = 1; }
        if (previousAll != listening.all || previousSelected != listening.selected) clearPassword();
    }

    void NetworkMenu::beforeStart(Context *) { SDL_ShowCursor(SDL_ENABLE); SDL_StartTextInput(); }
    void NetworkMenu::beforeClose(Context *) {
        // A close-on-press transfers the queued release to the parent context.
        // Do not retain that press as presentation state when this menu reopens.
        pointerHeld = false; pointerX = pointerY = 0;
        SDL_StopTextInput(); runtime.reset();
        clearPassword();
        clearSessionName();
        clearBrowserBinding();
        selectedListing.clear(); selectedSessionIdentity.clear();
        browserScroll = browserDetailScroll = browserRosterScroll = browserRosterColumn = 0;
        hostPortRejected = false;
    }

    void NetworkMenu::clearSessionName() {
        sessionName.clear();
        sessionNameRejected = false;
    }

    void NetworkMenu::clearPassword() {
        Network::Trust::secureEraseMemory(password.data(), password.size()); password.clear();
        hostSetup.password.reset(); passwordFeedback.clear();
        hostPasswordEditorOpen = false;
        hostPasswordActivationKey = SDLK_UNKNOWN;
        hostPasswordActivationTextPending = false;
    }

    void NetworkMenu::clearConfirmedPassword() {
        if (runtime.takeConfirmedAdmission()) clearPassword();
    }

    NetworkMenu::~NetworkMenu() {
        // Disposal may bypass beforeClose and the last GUI update. Do not leave
        // editable ordinary-string storage to an un-erased default destructor.
        clearPassword();
    }

    std::vector<std::string> NetworkMenu::boundContextLines() const {
        std::vector<std::string> lines;
        if (!boundDedicated()) return lines;
        const auto &row = *browserSelection;
        if (utf8Length(row.endpoint.host) > 72)
            appendWrapped(lines, "Endpoint: " + row.endpoint.host + ":" + std::to_string(row.endpoint.port), 94);
        appendWrapped(lines, "Session: " + row.sessionId, 94);
        appendWrapped(lines, "Listed " + directoryPhase(row) + " session • " + std::to_string(row.players)
            + " / " + std::to_string(row.capacity) + " players", 94);
        appendWrapped(lines, "The service confirms availability and your role when you connect.", 94);
        return lines;
    }

    int NetworkMenu::setupFirstRow() const {
        if (boundDedicated()) return 292 - std::max(0, static_cast<int>(boundContextLines().size()) - 3) * 20;
        return 364;
    }

    int NetworkMenu::setupVisibleRows() const {
        // Control/pointer bottom is baseline - 2; its outer focus extends another
        // two pixels. Count only rows whose complete extent stays in the inset.
        if (boundDedicated()) return std::max(1, (setupFirstRow() - 206 - 4) / 22 + 1);
        return setupScreen == SetupScreen::Host ? 10 : 8;
    }

    void NetworkMenu::clearBrowserBinding() {
        browserSelection.reset();
        if (joinFromBrowser) {
            address = playerHostedAddress; port = playerHostedPort;
        }
        joinFromBrowser = false;
    }

    void NetworkMenu::enterDirectSetup() {
        clearPassword();
        clearBrowserBinding();
        if (hostPortDraftFormat(port)) hostCompatiblePort = port;
        if (suspendedDirectPort) {
            port = std::move(*suspendedDirectPort);
            suspendedDirectPort.reset();
        }
        setupScreen = SetupScreen::Join; focus = 0;
    }

    void NetworkMenu::joinEndpoint(const Network::Endpoint &target) {
        (void) runtime.join(target, networkResources(), localPlayers,
                std::make_shared<Network::SessionPassword>(password),
                 browserSelection ? browserSelection->sessionId : "",
                 browserSelection ? std::optional<bool>(browserSelection->dedicated()) : std::nullopt);
    }

    bool NetworkMenu::endpoint(Network::Endpoint &result) const {
        if (boundSelection()) { result = browserSelection->endpoint; return true; }
        const std::string host = setupScreen == SetupScreen::Host
                ? (listening.all ? "0.0.0.0" : listening.selected.empty() ? "" : listening.selected.front()) : address;
        if (host.empty() || host.size() > 253 || port.empty() || port.size() > 5
            || !std::all_of(port.begin(), port.end(), [](unsigned char c) { return c >= '0' && c <= '9'; })) return false;
        try {
            std::size_t used = 0; const auto parsed = std::stoul(port, &used);
            if (used != port.size() || parsed == 0 || parsed > 65535) return false;
            result.host = host; result.port = static_cast<std::uint16_t>(parsed); return true;
        } catch (...) { return false; }
    }

    std::string NetworkMenu::serverExecutable() const {
#ifdef __APPLE__
        // SDL_GetBasePath points at Resources in this bundle, not MacOS.
        return Platform::Darwin::siblingExecutable("Duel 6 Reloaded");
#else
        char *base = SDL_GetBasePath();
        std::filesystem::path path = base ? std::filesystem::path(base) : std::filesystem::current_path();
        if (base) SDL_free(base);
#ifdef D6R_TRANSPORT_WINDOWS
        return (path / "duel6r.exe").lexically_normal().string();
#else
        return (path / "duel6r").lexically_normal().string();
#endif
#endif
    }

    bool NetworkMenu::setupValid(std::string &reason) const {
        if (!Network::SecureSession::supported()) { reason = Network::SecureNetworkingUnavailableCopy; return false; }
        Network::Endpoint ignored;
        if (setupScreen == SetupScreen::Host) {
            reason = listening.validation();
            if (!reason.empty()) return false;
        }
        if (!endpoint(ignored)) {
            reason = setupScreen == SetupScreen::Host ? "Enter a valid port (1–65535)."
                                                       : "Enter a valid address and port (1–65535).";
            return false;
        }
        if (setupScreen == SetupScreen::Join && !Network::PublicSession::validEndpoint(address)) {
            reason = "Enter a valid address and port (1–65535)."; return false;
        }
        if (!Network::SessionPassword::valid(password)) {
            reason = "Use valid UTF-8, no control characters and at most 128 bytes.";
            return false;
        }
        if (setupScreen == SetupScreen::Join && browserSelection && browserSelection->passwordRequired && password.empty()) {
            reason = "Enter a password"; return false;
        }
        if (localPlayers.empty()) { reason = "Add at least one local player."; return false; }
        const auto invalidName = std::find_if(localPlayers.begin(), localPlayers.end(),
                [](const auto &player) { return !Network::Trust::validParticipantName(player.name); });
        if (invalidName != localPlayers.end()) {
            reason = "Choose a valid local person for every player."; return false;
        }
        const auto invalid = std::find_if(localPlayers.begin(), localPlayers.end(),
                [](const auto &player) { return player.controls == nullptr; });
        if (invalid != localPlayers.end()) {
            reason = "Assign a valid control to every local player."; return false;
        }
        reason = setupScreen == SetupScreen::Host ? ""
            : boundSelection() && !browserSelection->passwordRequired && password.empty()
                ? "The host confirms availability when you connect." : "Ready to connect.";
        return true;
    }

    bool NetworkMenu::localReadyEligible(std::string &reason) const {
        const auto invalid = std::find_if(localPlayers.begin(), localPlayers.end(),
                [](const auto &player) { return player.controls == nullptr; });
        if (invalid != localPlayers.end()) {
            reason = "Assign a control to " + invalid->name + "."; return false;
        }
        return true;
    }

    bool NetworkMenu::retryEligible(
            const Client::NetworkRuntimeSnapshot &snapshot, std::string &reason) const {
        if (snapshot.selectedSessionChanged) { reason = "Return to the browser and refresh."; return false; }
        if (publicSecurityFailure(snapshot)) {
            reason = "Edit setup before you retry.";
            return false;
        }
        if (!snapshot.retryAllowed) {
            reason = "Edit setup before you retry.";
            if (snapshot.retryBlockReason == Client::NetworkRetryBlockReason::CleanupInProgress)
                reason = "Cleanup in progress.";
            else if (snapshot.retryBlockReason == Client::NetworkRetryBlockReason::RestartRequired)
                reason = "Restart the application to try again.";
            else if (snapshot.retryBlockReason == Client::NetworkRetryBlockReason::EndedSession)
                reason = "This ended session cannot be restored. Edit setup to start a new session.";
            else if (snapshot.retryBlockReason == Client::NetworkRetryBlockReason::TerminalReconnect)
                reason = "This session cannot be restored.";
            return false;
        }
        std::string setupReason;
        if (!setupValid(setupReason)) {
            reason = "Edit setup before you retry.";
            return false;
        }
        reason.clear();
        return true;
    }

    bool NetworkMenu::startEligible(const Client::NetworkRuntimeSnapshot &snap, std::string &reason) const {
        if (!snap.canonical) { reason = "Waiting for authoritative lobby state."; return false; }
        const auto &state = *snap.canonical;
        if (state.messages.status == "Match settings are invalid. Correct the settings and try again.") {
            reason = state.messages.status; return false;
        }
        if (state.messages.status == "The match cannot start with the supported gameplay content. Restore the supported gameplay content and restart the application.") {
            reason = state.messages.status; return false;
        }
        const auto connected = std::count_if(state.participants.begin(), state.participants.end(), [](const auto &p) {
            return p.connection == Network::Replication::ConnectionState::Connected;
        });
        if (connected < 1 || state.players.empty()) {
            reason = "Waiting for a connected participant and player."; return false;
        }
        const auto emptyOwner = std::find_if(state.participants.begin(), state.participants.end(), [](const auto &p) {
            return p.ownedPlayerIds.empty();
        });
        if (emptyOwner != state.participants.end()) {
            reason = "Waiting for every participant to own at least one player."; return false;
        }
        const auto reconnecting = std::find_if(state.participants.begin(), state.participants.end(), [](const auto &p) {
            return p.connection == Network::Replication::ConnectionState::Reconnecting;
        });
        if (reconnecting != state.participants.end()) {
            reason = "Waiting for " + participantLabel(state, reconnecting->participantId) + " to reconnect."; return false;
        }
        const auto unready = std::find_if(state.participants.begin(), state.participants.end(), [](const auto &p) {
            return !p.ready;
        });
        if (unready != state.participants.end()) {
            reason = "Waiting for " + participantLabel(state, unready->participantId)
                    + LobbyReadinessReasonSuffix;
            return false;
        }
        return true;
    }

    void NetworkMenu::cycleControl(std::size_t playerIndex, int direction) {
        reconcileRestoredLocalPlayers();
        if (playerIndex >= localPlayers.size()) return;
        const Size count = controlsManager.getNumAvailable();
        if (!count) { localPlayers[playerIndex].controls = nullptr; localPlayers[playerIndex].controlDescription.clear(); return; }
        Size current = 0;
        for (Size index = 0; index < count; ++index)
            if (controlsManager.get(index).getDescription() == localPlayers[playerIndex].controlDescription) current = index;
        current = static_cast<Size>((static_cast<int>(current) + direction + static_cast<int>(count)) % static_cast<int>(count));
        localPlayers[playerIndex].controls = &controlsManager.get(current);
        localPlayers[playerIndex].controlDescription = localPlayers[playerIndex].controls->getDescription();
        if (runtime.snapshot().journey == Client::NetworkJourney::Lobby) {
            runtime.rebindLocalPlayers(localPlayers);
            runtime.localConfigurationChanged();
        }
    }

    void NetworkMenu::cyclePerson(std::size_t playerIndex, int direction) {
        reconcileRestoredLocalPlayers();
        if (playerIndex >= localPlayers.size() || availablePersons.empty()) return;
        const auto current = std::find(availablePersons.begin(), availablePersons.end(), localPlayers[playerIndex].name);
        std::size_t index = current == availablePersons.end() ? 0
                : static_cast<std::size_t>(std::distance(availablePersons.begin(), current));
        for (std::size_t attempt = 0; attempt < availablePersons.size(); ++attempt) {
            index = static_cast<std::size_t>((static_cast<int>(index) + direction
                    + static_cast<int>(availablePersons.size())) % static_cast<int>(availablePersons.size()));
            const bool alreadySelected = !Network::Trust::validParticipantName(availablePersons[index])
                    || std::any_of(localPlayers.begin(), localPlayers.end(), [&](const auto &player) {
                return &player != &localPlayers[playerIndex] && player.name == availablePersons[index];
            });
            if (!alreadySelected) {
                if (localPlayers[playerIndex].name == availablePersons[index]) return;
                if (!resolveAppearance) D6_THROW(DataException, "Local appearance resolver is unavailable");
                const auto appearance = resolveAppearance(availablePersons[index]);
                localPlayers[playerIndex].name = availablePersons[index];
                localPlayers[playerIndex].appearance = appearance;
                hostSetup.localPlayerNames.clear();
                hostSetup.localPlayerAppearances.clear();
                for (const auto &player: localPlayers) {
                    hostSetup.localPlayerNames.push_back(player.name);
                    hostSetup.localPlayerAppearances.push_back(player.appearance);
                }
                runtime.rebindLocalPlayers(localPlayers);
                runtime.ownedPersonsChanged();
                return;
            }
        }
    }

    void NetworkMenu::reconcileRestoredLocalPlayers() {
        const auto restored = runtime.takeRestoredLocalPlayers();
        if (!restored || restored->size() != localPlayers.size()) return;
        hostSetup.localPlayerNames.clear();
        hostSetup.localPlayerAppearances.clear();
        for (std::size_t index = 0; index < localPlayers.size(); ++index) {
            // Keep input-thread control assignments; restore only service-owned
            // person/appearance values, without resolving profiles or rerolling.
            localPlayers[index].name = (*restored)[index].name;
            localPlayers[index].appearance = (*restored)[index].appearance;
            hostSetup.localPlayerNames.push_back(localPlayers[index].name);
            hostSetup.localPlayerAppearances.push_back(localPlayers[index].appearance);
        }
    }

    void NetworkMenu::rescanControls() {
        reconcileRestoredLocalPlayers();
        std::vector<std::string> retained;
        for (const auto &player: localPlayers) retained.push_back(player.controlDescription);
        controlsManager.detectJoypads();
        const Size count = controlsManager.getNumAvailable();
        for (std::size_t player = 0; player < localPlayers.size(); ++player) {
            localPlayers[player].controls = nullptr;
            for (Size control = 0; control < count; ++control)
                if (controlsManager.get(control).getDescription() == retained[player]) {
                    localPlayers[player].controls = &controlsManager.get(control); break;
                }
        }
        const auto journey = runtime.snapshot().journey;
        if (journey == Client::NetworkJourney::Lobby || journey == Client::NetworkJourney::Match
            || journey == Client::NetworkJourney::Summary)
            runtime.rebindLocalPlayers(localPlayers);
    }

    void NetworkMenu::joyDeviceAddedEvent(const JoyDeviceAddedEvent &) {
        if (departure == Confirmation::None) rescanControls();
    }
    void NetworkMenu::joyDeviceRemovedEvent(const JoyDeviceRemovedEvent &) {
        if (departure == Confirmation::None) rescanControls();
    }
    void NetworkMenu::mouseButtonEvent(const MouseButtonEvent &event) {
        if (departure != Confirmation::None) return;
        if (event.getButton() == SysEvent::MouseButton::LEFT) {
            pointerHeld = event.isPressed();
            pointerX = event.getX(); pointerY = event.getY();
            pointerScreen = setupScreen; pointerConfirmation = confirmation;
            pointerJourney = runtime.snapshot().journey;
        }
        if (!event.isPressed() || event.getButton() != SysEvent::MouseButton::LEFT) return;
        const auto snap = runtime.snapshot();
        if (!actionsWereRendered(snap)) return;
        const Int32 width = service.getVideo().getScreen().getClientWidth();
        const Int32 height = service.getVideo().getScreen().getClientHeight();
        if (snap.journey == Client::NetworkJourney::HostEnded) {
            const Int32 panelWidth = std::min<Int32>(640, width - 32);
            const Int32 panelHeight = std::min<Int32>(260, height - 32);
            const Int32 x = (width - panelWidth) / 2, y = (height - panelHeight) / 2;
            if (pointerInside(event.getX(), event.getY(), x + panelWidth / 2 - 110, y + 24, 220, 34))
                activate();
            return;
        }
        if (confirmation != Confirmation::None && snap.journey != Client::NetworkJourney::Failure) {
            const Int32 panelWidth = std::min<Int32>(640, width - 32);
            const Int32 panelHeight = std::min<Int32>(260, height - 32);
            const Int32 left = (width - panelWidth) / 2, bottom = (height - panelHeight) / 2;
            const Int32 buttonWidth = std::min<Int32>(230, (panelWidth - 80) / 2);
            if (pointerInside(event.getX(), event.getY(), left + 36, bottom + 32, buttonWidth, 40)) {
                focus = 0; activate(SDLK_UNKNOWN, &snap);
            } else if (pointerInside(event.getX(), event.getY(), left + panelWidth - 36 - buttonWidth,
                                     bottom + 32, buttonWidth, 40)) {
                focus = 1; activate(SDLK_UNKNOWN, &snap);
            }
            return;
        }
        if (snap.journey == Client::NetworkJourney::Reconnecting) {
            const Int32 panelWidth = std::min<Int32>(640, width - 32);
            const Int32 panelHeight = std::min<Int32>(340, height - 32);
            const Int32 x = (width - panelWidth) / 2, y = (height - panelHeight) / 2;
            if (pointerInside(event.getX(), event.getY(), x + panelWidth / 2 - 100, y + 24, 200, 34)) {
                focus = 0; activate();
            }
            return;
        }
        if (snap.journey == Client::NetworkJourney::Match && snap.canonical) {
            const auto status = matchStatus(snap, width);
            const auto footer = NetworkRoundSummary::footer(static_cast<int>(status.rows.size()));
            const bool nonFinal = NetworkRoundSummary::applies(*snap.canonical);
            const int actionY = nonFinal ? footer.actionY : 84;
            const auto actions = matchFocus(snap);
            if (actions.advance
                && pointerInside(event.getX(), event.getY(), width - 368, actionY, 168, 34)) {
                focus = 0; activate(SDLK_UNKNOWN, &snap); return;
            }
            if (pointerInside(event.getX(), event.getY(), width - 184, actionY, 168, 34)) {
                focus = actions.session(); activate(SDLK_UNKNOWN, &snap); return;
            }
            return;
        }
        if (snap.journey == Client::NetworkJourney::Summary && snap.canonical) {
            const auto plan = finalSummaryPlan(snap);
            const int x = event.getX(), y = height - event.getY();
            if (const auto action = FinalSummaryPresentation::hitAction(plan, x, y)) {
                focus = *action == FinalSummaryPresentation::Action::EndSession ? 1 : 0;
                activate(SDLK_UNKNOWN, &snap); return;
            }
            if (plan.layout.horizontalBack.contains(x, y)) moveFinalSummary(snap, 0, -8);
            else if (plan.layout.horizontalForward.contains(x, y)) moveFinalSummary(snap, 0, 8);
            if (plan.layout.navigation.height && plan.layout.body.contains(x, y))
                focus = snap.host ? 2 : 1;
            return;
        }
        const Float32 scale = canvasScale(width, height);
        const Int32 tx = (width - Int32(CanvasWidth * scale)) / 2;
        const Int32 ty = (height - Int32(CanvasHeight * scale)) / 2;
        const Int32 x = Int32((event.getX() - tx) / scale), y = Int32((event.getY() - ty) / scale);
        if (x < 0 || x >= CanvasWidth || y < 0 || y >= CanvasHeight) return;
        const auto retryBottom = lobbyRetryTarget(snap);
        if (retryBottom && retryBottom == renderedLobbyRetryBottom
            && pointerInside(x, y, LobbyRetryLeft, *retryBottom, LobbyRetryWidth, lobbyRetryHeight(liveOrdinaryLobby(snap)))) {
            focus = publicationFocusIndex(snap, localPlayers.size()); runtime.retryPublication(); return;
        }
        if (snap.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Entry) {
            for (int index = 0; index < 3; ++index)
                if (pointerInside(x, y, 275, 381 - index * 45, 300, 32)) {
                    focus = index; activate(); return;
                }
        } else if (snap.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Browser) {
            const auto &rows = browser.result().listings;
            for (int row = 0; browser.available() && row < BrowserVisibleRows && browserScroll + row < static_cast<int>(rows.size()); ++row)
                if (pointerInside(x, y, 34, 466 - row * 22, 782, 22)) {
                    setBrowserSelection(rows[browserScroll + row]); focus = 0; return;
                }
            if (const int target = browserViewportAt(x, y)) {
                if (browserFocusEnabled(target)) {
                    followInitialBrowserFocus = false;
                    focus = target;
                }
                return;
            }
            for (const auto &action: BrowserActions)
                if (pointerInside(x, y, action.x, action.y, action.width, action.height)) {
                    if (browserFocusEnabled(action.focus)) { focus = action.focus; activate(); }
                    return;
                }
        } else if (snap.journey == Client::NetworkJourney::Inactive) {
            const int fields = setupFields();
            if (setupScreen == SetupScreen::Host && hostAddressSelectorOpen) {
                if (pointerInside(x, y, InterfaceRowLeft, InterfaceModeBottom, InterfaceRowWidth, InterfaceRowHeight)) {
                    hostAddressHighlight = 0; activateListeningChoice(); return;
                }
                if (pointerInside(x, y, InterfaceCloseLeft, InterfaceCloseBottom, InterfaceCloseWidth, InterfaceCloseHeight)) {
                    hostAddressSelectorOpen = false; focus = 1; return;
                }
                const std::size_t visible = std::min(InterfaceVisibleRows, hostAddresses.size());
                const std::size_t maximumFirst = hostAddresses.size() > visible ? hostAddresses.size() - visible : 0;
                const std::size_t first = std::min(hostAddressScroll, maximumFirst);
                for (std::size_t row = 0; row < visible; ++row) {
                    if (!listening.all && pointerInside(x, y, InterfaceRowLeft, interfaceOptionBottom(row),
                                                        InterfaceRowWidth, InterfaceRowHeight)) {
                        hostAddressHighlight = first + row + 1;
                        activateListeningChoice();
                        return;
                    }
                }
                return;
            }
            const bool host = setupScreen == SetupScreen::Host;
            const auto selectSetup = [&](int target) {
                if (host && target != 0) hostPortRejected = false;
                focus = target;
            };
            if (host) {
                if (pointerInside(x, y, EndpointLeft, EndpointFirstBottom, HostNameWidth, EndpointHeight)) {
                    selectSetup(HostSessionNameFocus); return;
                }
                if (pointerInside(x, y, HostPortLeft, EndpointFirstBottom, HostPortWidth, EndpointHeight)) {
                    selectSetup(0); return;
                }
            } else if (!boundSelection() && pointerInside(x, y, EndpointLeft, EndpointFirstBottom, EndpointWidth, EndpointHeight)) {
                focus = 0; return;
            }
            const auto passwordWidth = host && hostPasswordEditorOpen ? HostPasswordEditorWidth : EndpointWidth;
            if (pointerInside(x, y, EndpointLeft, PasswordBottom, passwordWidth, EndpointHeight)) {
                selectSetup(PasswordFocus);
                if (host && !hostPasswordEditorOpen) activate();
                return;
            }
            if (host && hostPasswordEditorOpen
                && pointerInside(x, y, HostPasswordRemoveLeft, PasswordBottom, HostPasswordRemoveWidth, EndpointHeight)) {
                selectSetup(HostPasswordRemoveFocus); activate(); return;
            }
            if (!boundSelection() && pointerInside(x, y, EndpointLeft, EndpointSecondBottom, EndpointWidth, EndpointHeight)) {
                selectSetup(1);
                if (host) activate();
                return;
            }
            const std::size_t firstPerson = static_cast<std::size_t>(setupPersonsScroll);
            for (std::size_t index = firstPerson; index < availablePersons.size() && index < firstPerson + setupVisibleRows(); ++index)
                if (pointerInside(x, y, 50, setupFirstRow() - 1 - static_cast<Int32>(index - firstPerson) * 18, 350, 18)) {
                    selectSetup(fields + static_cast<int>(index)); activate(); return;
                }
            const int playerBase = fields + static_cast<int>(availablePersons.size());
            const std::size_t firstPlayer = static_cast<std::size_t>(setupPlayersScroll);
            for (std::size_t index = firstPlayer; index < localPlayers.size() && index < firstPlayer + setupVisibleRows(); ++index) {
                const Int32 rowY = setupFirstRow() - 2 - static_cast<Int32>(index - firstPlayer) * 22;
                if (pointerInside(x, y, 430, rowY, 290, 18)) {
                    selectSetup(playerBase + static_cast<int>(index) * 2); activate(); return;
                }
                if (pointerInside(x, y, 724, rowY, 96, 18)) {
                    selectSetup(playerBase + static_cast<int>(index) * 2 + 1); activate(); return;
                }
            }
            const int footer = playerBase + static_cast<int>(localPlayers.size()) * 2;
            const auto &bounds = host ? HostSetupFooter : JoinSetupFooter;
            std::string reason;
            if (setupValid(reason) && pointerInside(x, y, bounds.primaryX, bounds.primaryY, 300, 32)) {
                selectSetup(footer); activate(); return;
            }
            if (pointerInside(x, y, bounds.backX, bounds.backY, 300, 32)) { selectSetup(footer + 1); activate(); return; }
        } else if (snap.journey == Client::NetworkJourney::Starting) {
            const Int32 cancelY = !snap.host && setupScreen == SetupScreen::Join ? 38 : 300;
            if (pointerInside(x, y, 275, cancelY, 300, 32)) { focus = 0; activate(); return; }
        } else if (snap.journey == Client::NetworkJourney::Lobby && snap.canonical) {
            const bool retained = snap.canonical->result.available;
            const auto rosterLayout = ordinaryLobbyRosterLayout(snap.host);
            const int readyIndex = static_cast<int>(localPlayers.size()) * 2;
            const auto view = lobbySettingsView(snap);
            const auto currentRow = view ? lobbySettingHit(x, y, view->team) : std::nullopt;
            const auto paintedRow = renderedLobbySettings && renderedLobbySettings->session == snap.canonical->sessionId
                    ? lobbySettingHit(x, y, renderedLobbySettings->team) : std::nullopt;
            // An update can move a different setting under the same point before the next paint.
            if (paintedRow != currentRow) return;
            if (currentRow) {
                focus = readyIndex + 1 + *currentRow; activate(SDLK_UNKNOWN, &snap); return;
            }
            if (retained && pointerInside(x, y, LobbyResultLeft, LobbyResultBottom, LobbyResultWidth, LobbyResultHeight)) {
                const auto plan = retainedResultPlan(*snap.canonical);
                if (!plan.layout.navigation.height) return;
                const int topY = CanvasHeight - y - 1;
                if (plan.layout.horizontalBack.contains(x, topY))
                    FinalSummaryPresentation::move(retainedScroll, plan.bounds, 0, -8);
                else if (plan.layout.horizontalForward.contains(x, topY))
                    FinalSummaryPresentation::move(retainedScroll, plan.bounds, 0, 8);
                focus = resultFocusIndex(snap, localPlayers.size());
                return;
            }
            if (!retained) {
                std::vector<Network::Replication::PlayerState> roster = snap.canonical->players;
                std::sort(roster.begin(), roster.end(), [](const auto &left, const auto &right) {
                    return left.rosterPosition < right.rosterPosition;
                });
                const auto visible = lobbyListWindow(setupScroll, roster.size(), rosterLayout.rows);
                const auto participant = std::find_if(snap.canonical->participants.begin(), snap.canonical->participants.end(),
                        [&snap](const auto &value) { return value.participantId == snap.localParticipantId; });
                for (std::size_t row = 0; row < visible.count; ++row) {
                    const auto &player = roster[visible.first + row];
                    if (participant == snap.canonical->participants.end()
                        || player.ownerParticipantId != snap.localParticipantId) continue;
                    const auto owned = std::find(participant->ownedPlayerIds.begin(), participant->ownedPlayerIds.end(), player.playerId);
                    if (owned == participant->ownedPlayerIds.end()) continue;
                    const auto index = static_cast<std::size_t>(std::distance(participant->ownedPlayerIds.begin(), owned));
                    const Int32 rowY = rosterLayout.rowBottom(row);
                    if (pointerInside(x, y, 166, rowY, 180, 20)) {
                        focus = static_cast<int>(index) * 2; activate(); return;
                    }
                    if (pointerInside(x, y, 350, rowY, 170, 20)) {
                        focus = static_cast<int>(index) * 2 + 1; activate(); return;
                    }
                }
            } else {
                const auto controls = localControlWindow(focus, localPlayers.size(), true);
                for (std::size_t offset = 0; offset < controls.count; ++offset) {
                    const std::size_t index = controls.first + offset;
                    const auto rectangles = lobbyControlRectangles(offset, true);
                    if (pointerInside(x, y, LobbyPersonLeft, rectangles.bottom,
                                      LobbyPersonWidth, LobbyControlRowHeight)) {
                        focus = static_cast<int>(index) * 2; activate(); return;
                    }
                    if (pointerInside(x, y, LobbyControlLeft, rectangles.bottom,
                                      LobbyControlWidth, LobbyControlRowHeight)) {
                        focus = static_cast<int>(index) * 2 + 1; activate(); return;
                    }
                }
            }
            if (pointerInside(x, y, LobbyReadyLeft, LobbyActionBottom, lobbyReadyWidth(snap.host), LobbyActionHeight)) {
                std::string reason; if (localReadyEligible(reason)) { focus = readyIndex; activate(); }
                return;
            }
            if (snap.host) {
                std::vector<Network::Replication::PlayerState> roster = snap.canonical->players;
                std::sort(roster.begin(), roster.end(), [](const auto &left, const auto &right) {
                    return left.rosterPosition < right.rosterPosition;
                });
                const int rosterBase = readyIndex + 10;
                const auto visibleRoster = retained ? retainedReorderWindow(focus, roster.size(), rosterBase)
                        : lobbyListWindow(setupScroll, roster.size(), rosterLayout.rows);
                for (std::size_t offset = 0; offset < visibleRoster.count; ++offset) {
                    const std::size_t index = visibleRoster.first + offset;
                    const Int32 rowY = retained ? LobbyRetainedReorderBottom : rosterLayout.rowBottom(offset);
                    if (pointerInside(x, y, retained ? 42 : 528, rowY,
                                      retained ? 356 : 34, retained ? LobbyRetainedReorderHeight : 20)) {
                        focus = readyIndex + 10 + static_cast<int>(index); activate(); return;
                    }
                }
                const int startIndex = readyIndex + 10 + static_cast<int>(roster.size());
                std::string reason;
                if (startEligible(snap, reason) && pointerInside(x, y, LobbyStartLeft, LobbyActionBottom, 210, LobbyActionHeight)) {
                    focus = startIndex; activate(); return;
                }
                if (pointerInside(x, y, 670, 54, 150, 24)) { focus = startIndex + 1; activate(); return; }
            } else if (pointerInside(x, y, 645, 54, 175, 24)) {
                focus = readyIndex + 1; activate(); return;
            }
        } else if (snap.journey == Client::NetworkJourney::Failure) {
            if (snap.selectedSessionChanged) {
                if (pointerInside(x, y, 576, 270, 220, 34)) { focus = 0; activate(); }
                return;
            }
            std::string reason; const bool canRetry = retryEligible(snap, reason);
            int selected = 0;
            if (canRetry && pointerInside(x, y, 54, 270, 220, 34)) { focus = selected; activate(); return; }
            if (canRetry) ++selected;
            if (pointerInside(x, y, 315, 270, 220, 34)) { focus = selected; activate(); return; }
            ++selected;
            if (pointerInside(x, y, 576, 270, 220, 34)) { focus = selected; activate(); return; }
        }
    }
    void NetworkMenu::mouseWheelEvent(const MouseWheelEvent &event) {
        if (departure != Confirmation::None) return;
        const auto snap = runtime.snapshot();
        if (hostAddressSelectorOpen) {
            const auto maximum = hostAddresses.size() > InterfaceVisibleRows ? hostAddresses.size() - InterfaceVisibleRows : 0;
            hostAddressScroll = static_cast<std::size_t>(std::clamp(static_cast<int>(hostAddressScroll) - event.getAmountY(),
                    0, static_cast<int>(maximum)));
            return;
        }
        if (snap.journey == Client::NetworkJourney::Inactive
            && (setupScreen == SetupScreen::Host || setupScreen == SetupScreen::Join) && !hostAddressSelectorOpen) {
            const auto &screen = service.getVideo().getScreen();
            const auto scale = canvasScale(screen.getClientWidth(), screen.getClientHeight());
            if (scale <= 0) return;
            const int x = static_cast<int>((event.getX() - (screen.getClientWidth() - CanvasWidth * scale) / 2) / scale);
            const int y = static_cast<int>((event.getY() - (screen.getClientHeight() - CanvasHeight * scale) / 2) / scale);
            if (y < setupPanelBottom() - 2 || y >= setupFirstRow() + 18) return;
            if (x >= 50 && x < 400) {
                setupPersonsScroll = std::clamp(setupPersonsScroll - event.getAmountY(), 0,
                    std::max(0, static_cast<int>(availablePersons.size()) - setupVisibleRows()));
                if (focus >= setupFields() && focus < setupFields() + static_cast<int>(availablePersons.size()))
                    focus = setupFields() + std::clamp(focus - setupFields(), setupPersonsScroll, setupPersonsScroll + setupVisibleRows() - 1);
            } else if (x >= 430 && x < 820) {
                setupPlayersScroll = std::clamp(setupPlayersScroll - event.getAmountY(), 0,
                    std::max(0, static_cast<int>(localPlayers.size()) - setupVisibleRows()));
                const int base = setupFields() + static_cast<int>(availablePersons.size());
                if (focus >= base && focus < base + static_cast<int>(localPlayers.size()) * 2)
                    focus = base + 2 * std::clamp((focus - base) / 2, setupPlayersScroll,
                        setupPlayersScroll + setupVisibleRows() - 1) + (focus - base) % 2;
            }
            return;
        }
        if (snap.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Browser) {
            if (!browser.available()) return;
            const auto &screen = service.getVideo().getScreen();
            const auto width = screen.getClientWidth(), height = screen.getClientHeight();
            const auto scale = canvasScale(width, height);
            if (scale <= 0) return;
            const int x = int((event.getX() - (width - Int32(CanvasWidth * scale)) / 2) / scale);
            const int y = int((event.getY() - (height - Int32(CanvasHeight * scale)) / 2) / scale);
            if (const int target = browserViewportAt(x, y)) {
                const bool horizontal = SDL_GetModState() & KMOD_SHIFT;
                scrollBrowserDetail(target, horizontal ? 0 : -event.getAmountY(),
                                    event.getAmountX() - (horizontal ? event.getAmountY() : 0));
                return;
            }
            if (!pointerInside(x, y, 32, 248, 786, 242)) return;
            browserScroll = std::clamp(browserScroll - event.getAmountY(), 0,
                std::max(0, static_cast<int>(browser.result().listings.size()) - BrowserVisibleRows));
            return;
        }
        if (confirmation != Confirmation::None) return;
        if (snap.journey == Client::NetworkJourney::Summary && snap.canonical) {
            moveFinalSummary(snap, -event.getAmountY(), event.getAmountX() * 8);
            return;
        }
        if (snap.journey == Client::NetworkJourney::Match && !tabScoreVisible(scoreOverlay, snap)) {
            const auto maximum = snap.canonical ? rankingMaximumScroll(
                    *snap.canonical, service.getVideo().getScreen().getClientWidth(), service.getVideo().getScreen().getClientHeight(),
                    snap.canonical->phase == Network::Replication::Phase::RoundSummary,
                    static_cast<int>(matchStatus(snap, service.getVideo().getScreen().getClientWidth()).rows.size())) : 0;
            rankingScroll = std::clamp(rankingScroll - event.getAmountY(), 0, static_cast<int>(maximum));
            return;
        }
        if (snap.journey == Client::NetworkJourney::Lobby) {
            if (retainedResult(snap)) {
                if (focus == resultFocusIndex(snap, localPlayers.size())) {
                    moveRetainedResult(*snap.canonical, -event.getAmountY(), event.getAmountX() * 8);
                    return;
                }
                const auto &screen = service.getVideo().getScreen();
                const auto width = screen.getClientWidth(), height = screen.getClientHeight();
                const auto scale = canvasScale(width, height);
                if (scale <= 0) return;
                const int x = int((event.getX() - (width - Int32(CanvasWidth * scale)) / 2) / scale);
                const int y = int((event.getY() - (height - Int32(CanvasHeight * scale)) / 2) / scale);
                // Keep the full retained sidebar and its gutter out of membership scrolling.
                constexpr Int32 gutterLeft = LobbyResultLeft + LobbyResultWidth;
                if (pointerInside(x, y, gutterLeft, LobbyRetainedSettingsBottom,
                                  LobbySettingsRight - gutterLeft, LobbySettingsTop - LobbyRetainedSettingsBottom))
                    return;
                // Preserve the passive wheel band of the original full-width result.
                if (pointerInside(x, y, LobbyResultLeft, LobbyResultBottom,
                                  LobbyResultWheelRight - LobbyResultLeft, LobbyResultHeight)) return;
            }
            const auto maximum = snap.canonical && snap.canonical->result.available
                    ? std::max(snap.canonical->players.size(), snap.canonical->participants.size()) - 1
                    : snap.canonical ? lobbyMaximumScroll(*snap.canonical, snap.host, snap.publicSession) : 0;
            setupScroll = std::clamp(setupScroll - event.getAmountY(), 0, static_cast<int>(maximum));
            focus = static_cast<int>(localPlayers.size()) * 2;
        }
    }

    void NetworkMenu::moveFocus(int direction) {
        const auto snap = runtime.snapshot();
        if (!actionsWereRendered(snap)) return;
        if (confirmation == Confirmation::None && snap.journey == Client::NetworkJourney::Inactive
            && setupScreen == SetupScreen::Browser) {
            followInitialBrowserFocus = false;
            const auto current = std::find(std::begin(BrowserFocusOrder), std::end(BrowserFocusOrder), focus);
            constexpr int count = std::size(BrowserFocusOrder);
            int position = current == std::end(BrowserFocusOrder) ? 0 : static_cast<int>(current - BrowserFocusOrder);
            do {
                position = (position + direction + count) % count;
                focus = BrowserFocusOrder[position];
            } while (!browserFocusEnabled(focus));
            return;
        }
        int count = 1;
        if (confirmation != Confirmation::None && snap.journey != Client::NetworkJourney::Failure) count = 2;
        else if (snap.journey == Client::NetworkJourney::Inactive) {
            if (setupScreen == SetupScreen::Entry) count = 3;
            else if (setupScreen == SetupScreen::Browser) count = 7;
            else count = setupFields()
                          + static_cast<int>(availablePersons.size())
                         + static_cast<int>(localPlayers.size()) * 2 + 2;
        } else if (snap.journey == Client::NetworkJourney::Lobby) {
            count = static_cast<int>(localPlayers.size()) * 2 + 2;
            if (snap.host) count += 9 + static_cast<int>(snap.canonical ? snap.canonical->players.size() : 0) + 1;
            if (retainedResult(snap)) ++count;
            if (snap.host && !snap.publicSession) ++count;
        } else if (snap.journey == Client::NetworkJourney::Match) {
            count = matchFocus(snap).count();
        } else if (snap.journey == Client::NetworkJourney::Summary) {
            count = snap.host ? 2 : 1;
            if (finalSummaryPlan(snap).layout.navigation.height) ++count;
        } else if (snap.journey == Client::NetworkJourney::Failure) {
            std::string reason;
            count = snap.selectedSessionChanged ? 1 : retryEligible(snap, reason) ? 3 : 2;
        }
        // The extra Host field precedes Port without shifting the other setup indices.
        if (confirmation == Confirmation::None && snap.journey == Client::NetworkJourney::Inactive
            && setupScreen == SetupScreen::Host) {
            const int hostFocusCount = count + 1;
            focus = (focus + 1 + direction + hostFocusCount) % hostFocusCount - 1;
            if (focus != 0) hostPortRejected = false;
        } else focus = (focus + direction + count) % count;
        if (snap.journey == Client::NetworkJourney::Inactive && boundSelection())
            while (focus < 2) focus = (focus + direction + count) % count;
        if (confirmation == Confirmation::None && snap.journey == Client::NetworkJourney::Lobby) {
            const auto skip = [&](int index) {
                return ((snap.directoryAvailable || snap.directoryRegistering)
                        && index == publicationFocusIndex(snap, localPlayers.size()))
                    || (retainedResult(snap) && index == resultFocusIndex(snap, localPlayers.size())
                        && !retainedResultPlan(*snap.canonical).layout.navigation.height);
            };
            while (skip(focus)) focus = (focus + direction + count) % count;
        }
        if (confirmation == Confirmation::None && snap.journey == Client::NetworkJourney::Lobby
            && snap.host && snap.canonical && snap.canonical->settings.mode != "Team deathmatch") {
            const int teamFocus = static_cast<int>(localPlayers.size()) * 2 + 2;
            while (focus == teamFocus || focus == teamFocus + 1)
                focus = (focus + direction + count) % count;
        }
        syncLobbyScroll(snap);
        if (snap.journey == Client::NetworkJourney::Inactive
            && (setupScreen == SetupScreen::Host || setupScreen == SetupScreen::Join)) syncSetupScroll();
    }

    void NetworkMenu::syncSetupScroll() {
        const auto adjust = [visible = setupVisibleRows()](int &first, int count, int selected) {
            first = std::clamp(first, 0, std::max(0, count - visible));
            if (selected < 0 || selected >= count) return;
            if (selected < first) first = selected;
            if (selected >= first + visible) first = selected - visible + 1;
        };
        const int people = static_cast<int>(availablePersons.size());
        const int playerBase = setupFields() + people;
        adjust(setupPersonsScroll, people, focus >= setupFields() && focus < playerBase ? focus - setupFields() : -1);
        adjust(setupPlayersScroll, static_cast<int>(localPlayers.size()),
               focus >= playerBase ? (focus - playerBase) / 2 : -1);
    }

    void NetworkMenu::syncLobbyScroll(const Client::NetworkRuntimeSnapshot &snap) {
        if (snap.journey != Client::NetworkJourney::Lobby || !snap.canonical
            || snap.canonical->result.available) return;
        std::vector<Network::Replication::PlayerState> roster = snap.canonical->players;
        std::sort(roster.begin(), roster.end(), [](const auto &left, const auto &right) {
            return left.rosterPosition < right.rosterPosition;
        });
        std::optional<std::size_t> selected;
        if (focus >= 0 && focus < static_cast<int>(localPlayers.size()) * 2) {
            const auto participant = std::find_if(snap.canonical->participants.begin(), snap.canonical->participants.end(),
                    [&snap](const auto &value) { return value.participantId == snap.localParticipantId; });
            const std::size_t localIndex = static_cast<std::size_t>(focus / 2);
            if (participant != snap.canonical->participants.end()
                && localIndex < participant->ownedPlayerIds.size()) {
                const auto player = std::find_if(roster.begin(), roster.end(), [&](const auto &value) {
                    return value.playerId == participant->ownedPlayerIds[localIndex];
                });
                if (player != roster.end()) selected = static_cast<std::size_t>(std::distance(roster.begin(), player));
            }
        } else if (snap.host) {
            const int rosterBase = static_cast<int>(localPlayers.size()) * 2 + 10;
            if (focus >= rosterBase && focus < rosterBase + static_cast<int>(roster.size()))
                selected = static_cast<std::size_t>(focus - rosterBase);
        }
        const auto rows = ordinaryLobbyRosterLayout(snap.host).rows;
        const int maximum = static_cast<int>(lobbyMaximumScroll(*snap.canonical, snap.host, snap.publicSession));
        setupScroll = std::clamp(setupScroll, 0, maximum);
        if (!selected) return;
        if (*selected < static_cast<std::size_t>(setupScroll)) setupScroll = static_cast<int>(*selected);
        else if (*selected >= static_cast<std::size_t>(setupScroll) + rows)
            setupScroll = static_cast<int>(*selected + 1 - rows);
        setupScroll = std::clamp(setupScroll, 0, maximum);
    }

    void NetworkMenu::showConfirmation(Confirmation value) {
        confirmation = value;
        confirmationInputArmed = false;
        focus = 0;
    }

    std::optional<NetworkMenu::LobbySettingsView> NetworkMenu::lobbySettingsView(
            const Client::NetworkRuntimeSnapshot &snap) const {
        if (snap.journey != Client::NetworkJourney::Lobby || !snap.host || !snap.canonical
            || confirmation != Confirmation::None) return std::nullopt;
        const auto &state = *snap.canonical;
        return LobbySettingsView{state.sessionId, state.settings.mode == "Team deathmatch", state.result.available};
    }

    std::optional<NetworkMenu::FinalActionView> NetworkMenu::finalActionView(
            const Client::NetworkRuntimeSnapshot &snap) const {
        using Journey = Client::NetworkJourney;
        if (!snap.canonical) return std::nullopt;
        const auto &state = *snap.canonical;
        if (snap.journey == Journey::Summary || (snap.journey == Journey::Match
            && state.phase == Network::Replication::Phase::RoundSummary && !NetworkRoundSummary::applies(state)))
            return FinalActionView{snap.journey, state.sessionId, state.matchId, snap.host, confirmation};
        return std::nullopt;
    }

    bool NetworkMenu::actionsWereRendered(const Client::NetworkRuntimeSnapshot &snap) const {
        if (snap.journey == Client::NetworkJourney::Failure) return renderingJourney == snap.journey;
        if (snap.journey == Client::NetworkJourney::Summary && !snap.canonical) return false;
        const auto actions = finalActionView(snap);
        // A runtime update can reset focus and dismiss a confirmation while the
        // old frame is still visible. Only render can expose the new action set.
        return !actions || renderedFinalActions == actions;
    }

    void NetworkMenu::activate(SDL_Keycode keyboardSource, const Client::NetworkRuntimeSnapshot *inputSnapshot) {
        if (departure != Confirmation::None) return;
        reconcileRestoredLocalPlayers();
        auto snap = runtime.snapshot();
        clearConfirmedPassword();
        if (snap.journey == Client::NetworkJourney::HostEnded) {
            // Do not turn a press on an old Leave confirmation into either a
            // new Leave request or dismissal of an unseen host-ended notice.
            if (renderingJourney == snap.journey) close();
            return;
        }
        if (!actionsWereRendered(snap)) return;
        if (inputSnapshot) {
            using Journey = Client::NetworkJourney;
            if (inputSnapshot->journey == Journey::Lobby
                && !(lobbySettingsView(*inputSnapshot) == lobbySettingsView(snap))) return;
            const auto isMatchView = [](Journey journey) { return journey == Journey::Match || journey == Journey::Summary; };
            if (isMatchView(inputSnapshot->journey) || isMatchView(snap.journey)) {
                // Focus slots are contextual. Match End and completed Return
                // to lobby can both be slot 0; never reinterpret an old hit or
                // confirm edge against a newer action set.
                if (inputSnapshot->journey != snap.journey || inputSnapshot->host != snap.host
                    || (snap.journey == Journey::Summary && lastJourney == Journey::Match)) return;
                const auto &before = inputSnapshot->canonical;
                const auto &now = snap.canonical;
                if (bool(before) != bool(now) || (before && now
                    && (before->sessionId != now->sessionId || before->matchId != now->matchId
                        || before->phase != now->phase || before->currentRoundNumber != now->currentRoundNumber
                        || before->settings.roundLimit != now->settings.roundLimit))) return;
            }
        }
        if (confirmation != Confirmation::None && snap.journey != Client::NetworkJourney::Failure) {
            if (focus == 0) {
                if (!confirmationInputArmed) return;
                const bool accepted = confirmation == Confirmation::End ? runtime.endSession() : runtime.leave();
                if (!accepted) return;
                departure = confirmation; confirmation = Confirmation::None;
                clearPassword();
                clearSessionName();
            } else { confirmation = Confirmation::None; focus = 0; }
            return;
        }
        if (snap.journey == Client::NetworkJourney::Inactive) {
            if (setupScreen == SetupScreen::Entry) {
                if (focus < 2 && !entryRuntimeAvailable) return;
                clearPassword();
                joinFromBrowser = false; browserSelection.reset();
                if (focus == 0) {
                    clearSessionName();
                    hostPortRejected = false;
                    // Direct Join intentionally retains malformed text for correction.
                    // Suspend only drafts incompatible with the Host editor.
                    if (!hostPortDraftFormat(port)) {
                        suspendedDirectPort = std::move(port);
                        port = hostCompatiblePort;
                    }
                    setupScreen = SetupScreen::Host;
                }
                else if (focus == 1) {
                    setupScreen = SetupScreen::Browser; browser.refresh();
                    followInitialBrowserFocus = true;
                    focus = 3; return;
                }
                else { back(); return; }
                focus = 0; return;
            }
            if (setupScreen == SetupScreen::Browser) {
                followInitialBrowserFocus = false;
                if (focus == 0 || focus == 1) joinSelected();
                else if (focus == 2) browser.refresh();
                else if (focus == 3) { enterDirectSetup(); }
                else if (focus == 4) {
                    if (browserFocusEnabled(4)) { browser.previous(); browserScroll = 0; selectedListing.clear(); selectedSessionIdentity.clear(); }
                }
                else if (focus == 5) {
                    if (browserFocusEnabled(5)) { browser.next(); browserScroll = 0; selectedListing.clear(); selectedSessionIdentity.clear(); }
                }
                else if (focus == 6) back();
                return;
            }
            const int fields = setupFields();
            if (setupScreen == SetupScreen::Host && focus == 1) {
                if (hostAddressSelectorOpen) {
                    activateListeningChoice();
                    return;
                }
                (void) refreshHostAddresses(false);
                hostAddressHighlight = 0;
                hostAddressSelectorOpen = true;
                return;
            }
            if (setupScreen == SetupScreen::Host) {
                if (focus == PasswordFocus && !hostPasswordEditorOpen) {
                    hostPasswordEditorOpen = true;
                    hostPasswordActivationKey = keyboardSource;
                    return;
                }
                if (focus == HostPasswordRemoveFocus && hostPasswordEditorOpen) {
                    clearPassword();
                    focus = PasswordFocus;
                    return;
                }
            }
            if (focus < fields) return;
            int action = focus - fields;
            if (action < static_cast<int>(availablePersons.size())) {
                const std::string &name = availablePersons[action];
                const auto selected = std::find_if(localPlayers.begin(), localPlayers.end(), [&](const auto &p) { return p.name == name; });
                if (selected == localPlayers.end() && localPlayers.size() < Network::MaxNetworkPlayers) {
                    Client::NetworkLocalPlayer player; player.name = name;
                    if (!resolveAppearance) D6_THROW(DataException, "Local appearance resolver is unavailable");
                    player.appearance = resolveAppearance(name);
                    localPlayers.push_back(std::move(player)); cycleControl(localPlayers.size() - 1);
                }
                return;
            }
            action -= static_cast<int>(availablePersons.size());
            if (action < static_cast<int>(localPlayers.size()) * 2) {
                const std::size_t player = static_cast<std::size_t>(action / 2);
                if (action % 2 == 0) cycleControl(player);
                else localPlayers.erase(localPlayers.begin() + static_cast<std::ptrdiff_t>(player));
                return;
            }
            action -= static_cast<int>(localPlayers.size()) * 2;
            if (action == 1) { back(); return; }
            std::string reason; Network::Endpoint target;
            if (setupScreen == SetupScreen::Host && !refreshHostAddresses(false)) return;
            if (!setupValid(reason) || !endpoint(target)) {
                if (browserSelection && browserSelection->passwordRequired && password.empty()) focus = 2;
                return;
            }
            hostSetup.localPlayerNames.clear();
            hostSetup.localPlayerAppearances.clear();
            for (const auto &player: localPlayers) {
                hostSetup.localPlayerNames.push_back(player.name);
                hostSetup.localPlayerAppearances.push_back(player.appearance);
            }
            if (setupScreen == SetupScreen::Host) {
                hostSetup.password = hostPasswordEditorOpen && !password.empty()
                    ? std::make_shared<Network::SessionPassword>(password) : nullptr;
                // The graphical client loads data/ and levels/ from its working
                // content root, including the normal flat packaged runtime.
                (void) runtime.startHost(target, serverExecutable(), networkResources(), hostSetup,
                                         localPlayers, additionalListenHosts(), sessionName);
            }
            else joinEndpoint(target);
            focus = 0; return;
        }
        if (snap.journey == Client::NetworkJourney::Starting) { runtime.cancel(); return; }
        if (snap.journey == Client::NetworkJourney::Lobby) {
            if (!snap.publicSession && focus == publicationFocusIndex(snap, localPlayers.size())) {
                if (!snap.directoryAvailable && !snap.directoryRegistering) runtime.retryPublication();
                return;
            }
            if (focus == resultFocusIndex(snap, localPlayers.size())) { focus = 0; return; }
            if (focus < static_cast<int>(localPlayers.size()) * 2) {
                const auto player = static_cast<std::size_t>(focus / 2);
                if (focus % 2 == 0) cyclePerson(player); else cycleControl(player);
                return;
            }
            int action = focus - static_cast<int>(localPlayers.size()) * 2;
            if (action == 0) {
                std::string reason;
                if (localReadyEligible(reason)) runtime.setReady(!confirmedLocalReady(snap));
                return;
            }
            --action;
            if (snap.host) {
                const bool contentBlocked = snap.canonical
                        && snap.canonical->messages.status == "The match cannot start with the supported gameplay content. Restore the supported gameplay content and restart the application.";
                const int rosterCount = static_cast<int>(snap.canonical ? snap.canonical->players.size() : 0);
                if (contentBlocked && action < 10 + rosterCount) return;
                bool changed = true;
                const auto previousSetup = hostSetup;
                if (action == 0) {
                    hostSetup.mode = hostSetup.mode == "Deathmatch" ? "Predator"
                                     : hostSetup.mode == "Predator" ? "Team deathmatch" : "Deathmatch";
                    hostSetup.teamCount = hostSetup.mode == "Team deathmatch" ? preferredTeamCount : 0;
                    hostSetup.friendlyFire = hostSetup.mode == "Team deathmatch" && preferredFriendlyFire;
                } else if (action == 1) {
                    if (hostSetup.mode != "Team deathmatch") return;
                    hostSetup.teamCount = hostSetup.teamCount >= 4 ? 2 : hostSetup.teamCount + 1;
                }
                else if (action == 2) {
                    if (hostSetup.mode != "Team deathmatch") return;
                    hostSetup.friendlyFire = !hostSetup.friendlyFire;
                }
                else if (action == 3) hostSetup.levelPlan = hostSetup.levelPlan == "Fixed level" ? "Shuffle all levels"
                                                        : hostSetup.levelPlan == "Shuffle all levels" ? "Random level" : "Fixed level";
                else if (action == 4 && !availableLevels.empty()) {
                    hostSetup.levelPlan = "Fixed level";
                    const auto current = std::find(availableLevels.begin(), availableLevels.end(), hostSetup.fixedLevel);
                    const std::size_t index = current == availableLevels.end() ? 0
                            : (static_cast<std::size_t>(std::distance(availableLevels.begin(), current)) + 1) % availableLevels.size();
                    hostSetup.fixedLevel = availableLevels[index];
                } else if (action == 5) hostSetup.roundLimit = hostSetup.roundLimit >= 99 ? 1 : hostSetup.roundLimit + 1;
                else if (action == 6) hostSetup.assistance = !hostSetup.assistance;
                else if (action == 7) hostSetup.quickLiquid = !hostSetup.quickLiquid;
                else if (action == 8) hostSetup.burnableTrees = !hostSetup.burnableTrees;
                else changed = false;
                if (changed) {
                    if (!runtime.updateHostSetup(hostSetup)) hostSetup = previousSetup;
                    else if (hostSetup.mode == "Team deathmatch") {
                        preferredTeamCount = hostSetup.teamCount;
                        preferredFriendlyFire = hostSetup.friendlyFire;
                    }
                }
                else if (action >= 9 && action < 9 + rosterCount && snap.canonical) {
                    std::vector<Network::Replication::PlayerState> roster = snap.canonical->players;
                    std::sort(roster.begin(), roster.end(), [](const auto &left, const auto &right) {
                        return left.rosterPosition < right.rosterPosition;
                    });
                    const int rosterIndex = action - 9;
                    runtime.moveRosterPlayer(roster[static_cast<std::size_t>(rosterIndex)].playerId,
                                             rosterIndex == 0 ? 1 : -1);
                }
                else if (action == 9 + rosterCount) {
                    std::string reason; if (startEligible(snap, reason)) runtime.startMatch();
                }
                else showConfirmation(Confirmation::End);
            } else showConfirmation(Confirmation::Leave);
        } else if (snap.journey == Client::NetworkJourney::Match) {
            const auto actions = matchFocus(snap);
            if (actions.roundSummary && focus == actions.ranking()) focus = 0;
            else if (actions.advance && focus == 0) runtime.advanceRound();
            else if (focus == actions.session()) showConfirmation(snap.host ? Confirmation::End : Confirmation::Leave);
        } else if (snap.journey == Client::NetworkJourney::Summary) {
            if (snap.host && focus == 0) runtime.returnToLobby();
            else if ((!snap.host && focus == 0) || (snap.host && focus == 1)) {
                showConfirmation(snap.host ? Confirmation::End : Confirmation::Leave);
            } else if (focus == resultFocusIndex(snap, localPlayers.size())) focus = 0;
        } else if (snap.journey == Client::NetworkJourney::Reconnecting) {
            showConfirmation(snap.host ? Confirmation::End : Confirmation::Leave);
        } else if (snap.journey == Client::NetworkJourney::Failure) {
            confirmation = Confirmation::None; // The visible failure replaced any prior dialog.
            renderingJourney = Client::NetworkJourney::Inactive;
            if (snap.selectedSessionChanged) {
                exitFailure(); return;
            }
            std::string retryReason;
            const bool canRetry = retryEligible(snap, retryReason);
            int action = focus;
            if (!canRetry) ++action;
            if (action == 0) {
                if (snap.host && !snap.publicSession && !refreshHostAddresses(false)) {
                    runtime.reset(); setupScreen = SetupScreen::Host; focus = 0; return;
                }
                Network::Endpoint target; if (!endpoint(target)) return;
                runtime.reset();
                if (snap.host && !snap.publicSession)
                    (void) runtime.startHost(target, serverExecutable(), networkResources(), hostSetup,
                                             localPlayers, additionalListenHosts(), sessionName);
                else joinEndpoint(target);
            } else if (action == 1) {
                runtime.reset(); setupScreen = snap.host && !snap.publicSession ? SetupScreen::Host : SetupScreen::Join;
                if (snap.host && !snap.publicSession) (void) refreshHostAddresses(false);
                if (boundSelection()) { focus = browserSelection->passwordRequired
                        || snap.failure == "Connection not authorized." ? 2 : setupFields(); return; }
                if (!snap.host && snap.failure == "Connection not authorized.") { focus = 2; return; }
            }
            else { exitFailure(); return; }
            focus = 0;
        }
    }

    void NetworkMenu::exitFailure() {
        confirmation = Confirmation::None;
        renderingJourney = Client::NetworkJourney::Inactive;
        if (!joinFromBrowser) { close(); return; }
        clearPassword();
        clearSessionName();
        runtime.reset();
        setupScreen = SetupScreen::Browser; browser.refresh(); focus = 0;
    }

    void NetworkMenu::back() {
        if (departure != Confirmation::None) return;
        const auto snap = runtime.snapshot();
        clearConfirmedPassword();
        if (snap.journey == Client::NetworkJourney::HostEnded) {
            if (renderingJourney == snap.journey) close();
            return;
        }
        if (snap.journey == Client::NetworkJourney::Failure) {
            if (actionsWereRendered(snap)) exitFailure();
            return;
        }
        if (hostAddressSelectorOpen) { hostAddressSelectorOpen = false; focus = 1; return; }
        if (confirmation != Confirmation::None) { confirmation = Confirmation::None; focus = 0; return; }
        if (!actionsWereRendered(snap)) return;
        if (snap.journey == Client::NetworkJourney::Starting) runtime.cancel();
        else if (snap.journey == Client::NetworkJourney::Inactive) {
            if (setupScreen == SetupScreen::Join && joinFromBrowser) {
                clearPassword();
                setupScreen = SetupScreen::Browser; focus = 0;
            } else close();
        } else if (snap.journey == Client::NetworkJourney::Lobby) {
            focus = static_cast<int>(localPlayers.size()) * 2 + 1;
            if (snap.host) focus += 10 + static_cast<int>(snap.canonical ? snap.canonical->players.size() : 0);
        } else if (snap.journey == Client::NetworkJourney::Match
                   || snap.journey == Client::NetworkJourney::Summary
                   || snap.journey == Client::NetworkJourney::Reconnecting) {
            showConfirmation(snap.host ? Confirmation::End : Confirmation::Leave);
        }
    }

    bool NetworkMenu::editingEndpoint(const Client::NetworkRuntimeSnapshot &snapshot) const {
        return confirmation == Confirmation::None && !hostAddressSelectorOpen
               && snapshot.journey == Client::NetworkJourney::Inactive
               && (editingPassword() || editingSessionName()
                   || (setupScreen == SetupScreen::Host && focus == 0)
                   || (setupScreen == SetupScreen::Join && !boundSelection() && (focus == 0 || focus == 1)));
    }

    void NetworkMenu::keyEvent(const KeyPressEvent &event) {
        if (departure != Confirmation::None || !event.isPressed()) return;
        // A repeat belongs to the held activation key, even after other keys
        // are pressed. A new press of that key can type normally.
        const bool activationKey = hostPasswordActivationKey != SDLK_UNKNOWN
                                && event.getCode() == hostPasswordActivationKey;
        hostPasswordActivationTextPending = activationKey && event.isRepeat();
        if (event.isRepeat()) return;
        if (activationKey) hostPasswordActivationKey = SDLK_UNKNOWN;
        const auto snap = runtime.snapshot();
        clearConfirmedPassword();
        if (snap.journey == Client::NetworkJourney::Failure && !actionsWereRendered(snap)) return;
        if (event.getCode() == SDLK_F5 && snap.host && !snap.publicSession) {
            if (!snap.directoryAvailable && !snap.directoryRegistering) runtime.retryPublication();
            return;
        }
        const auto consumeKey = [&] {
            if (localPlayers.empty() || !localPlayers[0].controls) return;
            const auto &controls = *localPlayers[0].controls;
            const auto consume = [&](const Control &control, std::uint32_t action) {
                const auto *keyboard = dynamic_cast<const KeyboardButton *>(&control);
                if (keyboard && keyboard->getKeyCode() == event.getCode()) consumedKeyboardActions |= action;
            };
            consume(controls.getShoot(), Network::Input::Shoot);
            consume(controls.getPick(), Network::Input::PickOrSwapWeapon);
            consume(controls.getUp(), Network::Input::Jump);
            consume(controls.getDown(), Network::Input::Crouch);
            consume(controls.getLeft(), Network::Input::MoveLeft);
            consume(controls.getRight(), Network::Input::MoveRight);
        };
        const auto activateKey = [&] {
            const bool wasOpen = hostPasswordEditorOpen;
            const bool space = event.getCode() == SDLK_SPACE;
            consumeKey();
            activate(space ? SDLK_SPACE : SDLK_UNKNOWN, &snap);
            if (!wasOpen && hostPasswordEditorOpen && space)
                hostPasswordActivationTextPending = true;
        };
        const auto backKey = [&] { consumeKey(); back(); };
        const auto focusKey = [&](int direction) { consumeKey(); moveFocus(direction); };
        // Keep text keys consumed even if a later event moves focus before the
        // next input poll. Explicit navigation below still handles its own keys.
        if (editingEndpoint(snap)) consumeKey();
        const bool ctrl = event.hasModifier(SysEvent::KeyModifier::CTRL);
        if (editingEndpoint(snap) && event.getCode() == SDLK_v
            && ((editingPassword() && ctrl) || ((editingSessionName() || (setupScreen == SetupScreen::Host && focus == 0))
                && (ctrl || (event.getModifiers() & KMOD_GUI))))) {
            char *text = SDL_GetClipboardText();
            if (text) { enterText(text); Network::Trust::secureEraseMemory(text, std::strlen(text)); SDL_free(text); }
            return;
        }
        if (confirmation != Confirmation::None && snap.journey != Client::NetworkJourney::Failure) {
            if (event.getCode() == SDLK_ESCAPE) backKey();
            else if (event.getCode() == SDLK_RETURN || event.getCode() == SDLK_SPACE) activateKey();
            else if (event.getCode() == SDLK_UP || event.getCode() == SDLK_LEFT) focusKey(-1);
            else if (event.getCode() == SDLK_DOWN || event.getCode() == SDLK_RIGHT) focusKey(1);
            return;
        }
        if (snap.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Host
            && hostAddressSelectorOpen) {
            if (event.getCode() == SDLK_ESCAPE) { consumeKey(); hostAddressSelectorOpen = false; focus = 1; return; }
            if (event.getCode() == SDLK_UP || event.getCode() == SDLK_DOWN || event.getCode() == SDLK_LEFT
                || event.getCode() == SDLK_RIGHT || event.getCode() == SDLK_TAB) {
                consumeKey();
                const int direction = event.getCode() == SDLK_UP || event.getCode() == SDLK_LEFT
                        || (event.getCode() == SDLK_TAB && (event.getModifiers() & KMOD_SHIFT)) ? -1 : 1;
                moveListeningFocus(direction);
                return;
            }
            if (event.getCode() == SDLK_RETURN || event.getCode() == SDLK_SPACE) {
                consumeKey();
                activateListeningChoice();
                return;
            }
            return;
        }
        if (snap.journey == Client::NetworkJourney::Match && confirmation == Confirmation::None) {
            if (event.getCode() == SDLK_TAB) {
                consumeKey();
                if (snap.canonical && snap.canonical->phase == Network::Replication::Phase::ActiveRound)
                    scoreOverlay = !scoreOverlay;
                return;
            }
            if (event.getCode() == SDLK_F9) {
                consumeKey();
                if (matchFocus(snap).advance && snap.canonical->round
                    && (!snap.canonical->round->outcome.winnerPlayerIds.empty()
                        || snap.canonical->round->outcome.winningTeam || snap.canonical->round->outcome.noWinner)) {
                    runtime.advanceRound();
                }
                return;
            }
            if (snap.canonical && Network::Replication::acceptsGameplayInput(*snap.canonical)) {
                if (event.getCode() == SDLK_ESCAPE) { backKey(); return; }
                if (event.getCode() == SDLK_RETURN || event.getCode() == SDLK_SPACE
                    || event.getCode() == SDLK_UP || event.getCode() == SDLK_DOWN) return;
            }
        }
        if ((snap.journey == Client::NetworkJourney::Summary
             || (snap.journey == Client::NetworkJourney::Lobby && snap.canonical && snap.canonical->result.available))
            && (event.getCode() == SDLK_PAGEUP || event.getCode() == SDLK_PAGEDOWN)) {
            consumeKey();
            if (snap.journey == Client::NetworkJourney::Summary) {
                moveFinalSummary(snap, event.getCode() == SDLK_PAGEDOWN ? 8 : -8, 0);
                return;
            }
            FinalSummaryPresentation::pageLobbyTable(retainedScroll, retainedResultPlan(*snap.canonical),
                                                     event.getCode() == SDLK_PAGEDOWN);
            return;
        }
        if (snap.journey == Client::NetworkJourney::Match && !tabScoreVisible(scoreOverlay, snap)
            && (event.getCode() == SDLK_PAGEUP || event.getCode() == SDLK_PAGEDOWN)) {
            consumeKey();
            const auto maximum = snap.canonical ? rankingMaximumScroll(
                    *snap.canonical, service.getVideo().getScreen().getClientWidth(), service.getVideo().getScreen().getClientHeight(),
                    snap.canonical->phase == Network::Replication::Phase::RoundSummary,
                    static_cast<int>(matchStatus(snap, service.getVideo().getScreen().getClientWidth()).rows.size())) : 0;
            rankingScroll = std::clamp(rankingScroll + (event.getCode() == SDLK_PAGEDOWN ? 1 : -1),
                                       0, static_cast<int>(maximum));
            return;
        }
        if ((snap.journey == Client::NetworkJourney::Summary
             || (snap.journey == Client::NetworkJourney::Lobby && snap.canonical && snap.canonical->result.available))
            && (event.getCode() == SDLK_LEFT || event.getCode() == SDLK_RIGHT)) {
            consumeKey();
            if (snap.journey == Client::NetworkJourney::Summary) {
                moveFinalSummary(snap, 0, event.getCode() == SDLK_RIGHT ? 8 : -8);
                return;
            }
            moveRetainedResult(*snap.canonical, 0, event.getCode() == SDLK_RIGHT ? 8 : -8);
            return;
        }
        if (snap.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Browser && focus == 0
            && (event.getCode() == SDLK_UP || event.getCode() == SDLK_DOWN)) {
            consumeKey(); selectBrowserRow(event.getCode() == SDLK_DOWN ? 1 : -1); return;
        }
        if (snap.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Browser
            && (focus == BrowserDetailFocus || focus == BrowserRosterFocus)) {
            const auto key = event.getCode();
            const int vertical = key == SDLK_UP ? -1 : key == SDLK_DOWN ? 1
                : key == SDLK_PAGEUP ? -BrowserRosterRows : key == SDLK_PAGEDOWN ? BrowserRosterRows : 0;
            const int horizontal = key == SDLK_LEFT ? -1 : key == SDLK_RIGHT ? 1 : 0;
            if (vertical || horizontal) {
                consumeKey(); scrollBrowserDetail(focus, vertical, horizontal); return;
            }
        }
        if (event.getCode() == SDLK_ESCAPE) backKey();
        else if (event.getCode() == SDLK_TAB || event.getCode() == SDLK_DOWN)
            focusKey(event.getCode() == SDLK_TAB
                     && event.hasModifier(SysEvent::KeyModifier::SHIFT) ? -1 : 1);
        else if (event.getCode() == SDLK_UP) focusKey(-1);
        else if (event.getCode() == SDLK_RETURN || event.getCode() == SDLK_SPACE) activateKey();
        else if (event.getCode() == SDLK_BACKSPACE && editingEndpoint(snap)) {
            if (editingSessionName()) {
                if (!sessionName.empty()) sessionName.resize(utf8ByteOffset(sessionName, utf8Length(sessionName) - 1));
                sessionNameRejected = false;
                return;
            }
            const bool passwordField = editingPassword();
            std::string *field = passwordField ? &password
                    : setupScreen == SetupScreen::Join && focus == 0 ? &address : &port;
            if (!field->empty()) {
                consumeKey();
                if (passwordField) {
                    std::size_t begin = field->size() - 1;
                    while (begin > 0 && (static_cast<unsigned char>((*field)[begin]) & 0xc0) == 0x80) --begin;
                    Network::Trust::secureEraseMemory(field->data() + begin, field->size() - begin);
                    field->resize(begin);
                    passwordFeedback.clear();
                    if (setupScreen == SetupScreen::Host && password.empty()) hostSetup.password.reset();
                } else {
                    field->pop_back();
                    if (setupScreen == SetupScreen::Host) hostPortRejected = false;
                    clearPassword();
                }
            }
        }
    }

    void NetworkMenu::textInputEvent(const TextInputEvent &event) {
        if (departure != Confirmation::None) return;
        // SDL delivers text separately from its keydown. Only discard text
        // from the Configure press or its repeats, not another key or paste.
        if (hostPasswordActivationTextPending) {
            hostPasswordActivationTextPending = false;
            if (service.getInput().isPressed(hostPasswordActivationKey)) return;
        }
        enterText(event.getText());
    }

    void NetworkMenu::enterText(std::string_view text) {
        clearConfirmedPassword();
        if (!editingEndpoint(runtime.snapshot())) return;
        if (editingSessionName()) {
            if (text.empty()) return;
            if (text.size() > Network::Trust::MaxSessionNameBytes - sessionName.size()
                || !Network::Trust::validSessionName(text)) {
                sessionNameRejected = true;
                return;
            }
            sessionName.append(text);
            sessionNameRejected = false;
            return;
        }
        if (editingPassword()) {
            if (text.size() > 128 - password.size() || !Network::SessionPassword::valid(text)) {
                passwordFeedback = "Use valid UTF-8, no control characters and at most 128 bytes.";
                return;
            }
            password.append(text); passwordFeedback.clear();
            return;
        }
        if (setupScreen == SetupScreen::Host) {
            if (text.empty()) return;
            if (!hostPortDraftFormat(text) || port.size() > MaxHostPortDigits - text.size()) {
                hostPortRejected = true;
                return;
            }
            port.append(text);
            hostPortRejected = false;
            clearPassword();
            return;
        }
        const bool addressField = setupScreen == SetupScreen::Join && focus == 0;
        std::string *field = addressField ? &address : &port;
        // Keep rejected syntax recognizable instead of deleting URL punctuation,
        // whitespace or port signs and accidentally connecting to a different name.
        // One overflow character leaves overlength input invalid until corrected.
        const std::size_t limit = addressField ? 254u : 6u;
        if (field->size() < limit && !text.empty()) {
            field->append(text.substr(0, limit - field->size()));
            clearPassword();
        }
    }

    void NetworkMenu::inputEventsCollected() {
        if (departure != Confirmation::None) return;
        const auto &controllers = service.getInput().getJoys();
        const auto *controls = localPlayers.empty() ? nullptr : localPlayers.front().controls;
        const auto *shoot = controls ? &controls->getShoot() : nullptr;
        const auto *key = dynamic_cast<const KeyboardButton *>(shoot);
        const auto pressed = [&](auto button) {
            return std::any_of(controllers.begin(), controllers.end(), [button](const auto &controller) {
                return controller.isPressed(button);
            });
        };
        const bool controllerHeld = pressed(GameController::CONTROLLER_BUTTON_A) || (shoot && !key && shoot->isPressed());
        const bool keyboardHeld = key && key->isPressed();
        // A render can expose new actions before update polls Confirm. Keep the
        // view each source actually saw, even across frames without an update.
        controllerConfirmPress.collect(controllerHeld, renderedFinalActions);
        keyboardConfirmPress.collect(keyboardHeld, renderedFinalActions);
        const bool failureVisible = renderingJourney == Client::NetworkJourney::Failure;
        failureConfirmPress.collect(controllerHeld || keyboardHeld, failureVisible);
        failureBackPress.collect(pressed(GameController::CONTROLLER_BUTTON_B) || (controls && controls->getPick().isPressed()), failureVisible);
        failureSessionBackPress.collect(pressed(GameController::CONTROLLER_BUTTON_BACK), failureVisible);
    }

    void NetworkMenu::update(Float32 elapsedTime) {
        if (isCurrent() && isClosed()) return;
        if (departure != Confirmation::None) {
            // End for a local host is dispatched by update(). A guest's worker
            // delivers Leave and returns to Inactive asynchronously.
            runtime.suppressGameplayInput(true);
            runtime.update();
            const auto snap = runtime.snapshot();
            if (snap.journey == Client::NetworkJourney::Inactive) { close(); return; }
            if (snap.journey != Client::NetworkJourney::Failure
                && snap.journey != Client::NetworkJourney::HostEnded) return;
            departure = Confirmation::None;
        }
        hostAddressRefreshElapsed += elapsedTime;
        if (hostAddressRefreshElapsed >= 1 && setupScreen == SetupScreen::Host
            && runtime.snapshot().journey == Client::NetworkJourney::Inactive) {
            (void) refreshHostAddresses(false); hostAddressRefreshElapsed = 0;
        }
        if (runtime.snapshot().journey == Client::NetworkJourney::Inactive
            && (setupScreen == SetupScreen::Host || setupScreen == SetupScreen::Join)) syncSetupScroll();
        if (setupScreen == SetupScreen::Browser) {
            const auto &previousRows = browser.result().listings;
            const auto previous = std::find_if(previousRows.begin(), previousRows.end(),
                [&](const auto &row) { return row.id == selectedListing; });
            const auto previousIndex = std::distance(previousRows.begin(), previous);
            browser.update();
            const auto &rows = browser.result().listings;
            browserScroll = std::clamp(browserScroll, 0, std::max(0, static_cast<int>(rows.size()) - BrowserVisibleRows));
            const auto selected = std::find_if(rows.begin(), rows.end(),
                [&](const auto &row) { return row.id == selectedListing; });
            // Keep a retained selection visible if refresh reorders it, without undoing wheel scrolling.
            if (selected != rows.end()) {
                const int index = static_cast<int>(std::distance(rows.begin(), selected));
                if (index != previousIndex) {
                    if (index < browserScroll) browserScroll = index;
                    if (index >= browserScroll + BrowserVisibleRows) browserScroll = index - BrowserVisibleRows + 1;
                }
            }
            // A manual Refresh keeps its existing focus while temporarily disabled.
            // Traversal and activation still use browserFocusEnabled; other hidden
            // or disabled targets use the normal fallback.
            if (!browserFocusEnabled(focus) && !(focus == 2 && browser.loading()))
                focus = browserFocusEnabled(0) ? 0 : browser.loading() ? 3 : 2;
            if (browserDetailScroll) scrollBrowserDetail(BrowserDetailFocus, 0, 0);
            if (browserRosterScroll || browserRosterColumn) scrollBrowserDetail(BrowserRosterFocus, 0, 0);
        }
        runtime.suppressGameplayInput(confirmation != Confirmation::None);
        runtime.update();
        reconcileRestoredLocalPlayers();
        const auto currentSnapshot = runtime.snapshot();
        if (currentSnapshot.canonical && currentSnapshot.canonical->result.available
            && (finalSession != currentSnapshot.canonical->sessionId || finalMatch != currentSnapshot.canonical->matchId)) {
            finalScroll = {};
            retainedScroll = {};
            finalSession = currentSnapshot.canonical->sessionId;
            finalMatch = currentSnapshot.canonical->matchId;
        }
        if (confirmation == Confirmation::None && currentSnapshot.journey == Client::NetworkJourney::Summary
            && focus == resultFocusIndex(currentSnapshot, localPlayers.size())
            && !finalSummaryPlan(currentSnapshot).layout.navigation.height) focus = 0;
        if (confirmation == Confirmation::None && retainedResult(currentSnapshot)
            && focus == resultFocusIndex(currentSnapshot, localPlayers.size())
            && !retainedResultPlan(*currentSnapshot.canonical).layout.navigation.height) focus = 0;
        clearConfirmedPassword();
        const auto actions = matchFocus(currentSnapshot);
        if (confirmation == Confirmation::None && currentSnapshot.journey == Client::NetworkJourney::Match
            && (focus < 0 || focus >= actions.count())) focus = 0;
        if (confirmation == Confirmation::None && currentSnapshot.journey == Client::NetworkJourney::Lobby
            && currentSnapshot.host && currentSnapshot.canonical
            && currentSnapshot.canonical->settings.mode != "Team deathmatch") {
            const int teamFocus = static_cast<int>(localPlayers.size()) * 2 + 2;
            if (focus == teamFocus || focus == teamFocus + 1) focus = teamFocus + 2;
        }
        worldPresenter.update(elapsedTime, currentSnapshot.canonical ? &*currentSnapshot.canonical : nullptr,
                              currentSnapshot.presentationEvents,
                              currentSnapshot.presentation.retainingLastConfirmedState
                              || currentSnapshot.presentation.reconnecting
                              || currentSnapshot.presentation.resynchronizing);
        bool sessionBack = false, uiConfirm = false, uiBack = false;
        bool uiUp = false, uiDown = false, uiLeft = false, uiRight = false;
        bool uiPrevious = false, uiNext = false;
        for (const auto &controller: service.getInput().getJoys()) {
            sessionBack = sessionBack || controller.isPressed(GameController::CONTROLLER_BUTTON_BACK);
            uiConfirm = uiConfirm || controller.isPressed(GameController::CONTROLLER_BUTTON_A);
            uiBack = uiBack || controller.isPressed(GameController::CONTROLLER_BUTTON_B);
            uiUp = uiUp || controller.isPressed(GameController::CONTROLLER_BUTTON_DPAD_UP)
                    || controller.getAxis(GameController::CONTROLLER_AXIS_LEFTY) < -16000;
            uiDown = uiDown || controller.isPressed(GameController::CONTROLLER_BUTTON_DPAD_DOWN)
                    || controller.getAxis(GameController::CONTROLLER_AXIS_LEFTY) > 16000;
            uiLeft = uiLeft || controller.isPressed(GameController::CONTROLLER_BUTTON_DPAD_LEFT)
                    || controller.getAxis(GameController::CONTROLLER_AXIS_LEFTX) < -16000;
            uiRight = uiRight || controller.isPressed(GameController::CONTROLLER_BUTTON_DPAD_RIGHT)
                     || controller.getAxis(GameController::CONTROLLER_AXIS_LEFTX) > 16000;
            uiPrevious = uiPrevious || controller.isPressed(GameController::CONTROLLER_BUTTON_LEFTSHOULDER);
            uiNext = uiNext || controller.isPressed(GameController::CONTROLLER_BUTTON_RIGHTSHOULDER);
        }
        const std::uint32_t controllerActions = (uiConfirm ? Network::Input::Shoot : 0u)
                | (uiBack ? Network::Input::PickOrSwapWeapon : 0u) | (uiUp ? Network::Input::Jump : 0u)
                | (uiDown ? Network::Input::Crouch : 0u) | (uiLeft ? Network::Input::MoveLeft : 0u)
                | (uiRight ? Network::Input::MoveRight : 0u);
        SDL_Keycode keyboardConfirm = SDLK_UNKNOWN;
        // Sample mapped actions even in gameplay, so held input cannot acquire a
        // new meaning when a summary or confirmation appears.
        if (!localPlayers.empty() && localPlayers[0].controls) {
            const auto &c = *localPlayers[0].controls;
            const bool textFocused = editingEndpoint(currentSnapshot);
            const auto sample = [&](const Control &control, std::uint32_t action) {
                if (textFocused && dynamic_cast<const KeyboardButton *>(&control))
                    consumedKeyboardActions |= action;
                return control.isPressed();
            };
            // Sample every mapped control even when an independent controller
            // already holds that action, retaining keyboard suppression/history.
            const bool confirm = sample(c.getShoot(), Network::Input::Shoot);
            if (confirm && !uiConfirm) {
                if (const auto *key = dynamic_cast<const KeyboardButton *>(&c.getShoot()))
                    keyboardConfirm = key->getKeyCode();
            }
            const bool back = sample(c.getPick(), Network::Input::PickOrSwapWeapon);
            const bool up = sample(c.getUp(), Network::Input::Jump);
            const bool down = sample(c.getDown(), Network::Input::Crouch);
            const bool left = sample(c.getLeft(), Network::Input::MoveLeft);
            const bool right = sample(c.getRight(), Network::Input::MoveRight);
            uiConfirm = uiConfirm || confirm; uiBack = uiBack || back;
            uiUp = uiUp || up; uiDown = uiDown || down;
            uiLeft = uiLeft || left; uiRight = uiRight || right;
        }
        const auto priorConfirmation = confirmation;
        const bool firstPoll = sampleNavigationOnOpen;
        sampleNavigationOnOpen = false;
        const bool failure = currentSnapshot.journey == Client::NetworkJourney::Failure;
        const bool backOnFailure = failureBackPress.take();
        const bool sessionBackOnFailure = failureSessionBackPress.take();
        const bool confirmOnFailure = failureConfirmPress.take();
        if (!firstPoll && !failure && sessionBack && !controllerSessionBack) back();
        controllerSessionBack = sessionBack;
        if (isCurrent() && isClosed()) return;
        if (failure && (backOnFailure || sessionBackOnFailure)) {
            // These edges saw the failure when pressed, not just at update time.
            // Back wins over simultaneous Confirm, including on browser recovery.
            controllerBack = uiBack; controllerConfirm = uiConfirm;
            back();
            return;
        }
        const bool roundSummary = currentSnapshot.journey == Client::NetworkJourney::Match && actions.roundSummary;
        const bool gameplayActive = currentSnapshot.journey == Client::NetworkJourney::Match
                && currentSnapshot.canonical
                && Network::Replication::acceptsGameplayInput(*currentSnapshot.canonical);
        if (!gameplayActive || confirmation != Confirmation::None) {
            // Suppress only the mapped keyboard edge already handled by keyEvent.
            // Keep raw held histories and independent simultaneous controller input.
            const auto duplicate = consumedKeyboardActions & ~controllerActions;
            if (duplicate & Network::Input::Shoot) controllerConfirm = uiConfirm;
            if (duplicate & Network::Input::PickOrSwapWeapon) controllerBack = uiBack;
            if (duplicate & Network::Input::Jump) controllerUp = uiUp;
            if (duplicate & Network::Input::Crouch) controllerDown = uiDown;
            if (duplicate & Network::Input::MoveLeft) controllerLeft = uiLeft;
            if (duplicate & Network::Input::MoveRight) controllerRight = uiRight;
            const bool enteredState = firstPoll || currentSnapshot.journey != lastJourney
                    || roundSummary != previousRoundSummary || confirmation != priorConfirmation;
            if (enteredState) {
                controllerConfirm = uiConfirm; controllerBack = uiBack;
                controllerUp = uiUp; controllerDown = uiDown;
                controllerLeft = uiLeft; controllerRight = uiRight;
            }
            if (firstPoll) { browserPreviousHeld = uiPrevious; browserNextHeld = uiNext; }
            const int resultFocus = resultFocusIndex(currentSnapshot, localPlayers.size());
            const bool resultFocused = confirmation == Confirmation::None && resultFocus >= 0 && focus == resultFocus;
            const bool rankingFocused = confirmation == Confirmation::None && roundSummary && focus == actions.ranking();
            if (!failure && uiBack && !controllerBack) {
                back();
                controllerConfirm = uiConfirm;
            } else if (failure ? confirmOnFailure && !(duplicate & Network::Input::Shoot)
                               : uiConfirm && !controllerConfirm) {
                const auto finalActions = finalActionView(currentSnapshot);
                const auto &press = keyboardConfirm == SDLK_UNKNOWN ? controllerConfirmPress : keyboardConfirmPress;
                if (!finalActions || press.view == finalActions)
                    activate(keyboardConfirm, &currentSnapshot);
            }
            if (departure != Confirmation::None || (isCurrent() && isClosed())) return;
            if (confirmation != priorConfirmation) {
                controllerUp = uiUp; controllerDown = uiDown;
                controllerLeft = uiLeft; controllerRight = uiRight;
            }
            if (hostAddressSelectorOpen) {
                if ((uiUp && !controllerUp) || (uiDown && !controllerDown)
                    || (uiLeft && !controllerLeft) || (uiRight && !controllerRight)) {
                    moveListeningFocus(uiDown || uiRight ? 1 : -1);
                }
            } else if (setupScreen == SetupScreen::Browser && currentSnapshot.journey == Client::NetworkJourney::Inactive) {
                // Shoulder buttons traverse even when the directional pad owns
                // both axes of a read-only viewport.
                if (uiPrevious && !browserPreviousHeld) moveFocus(-1);
                else if (uiNext && !browserNextHeld) moveFocus(1);
                else {
                    const int vertical = (uiDown && !controllerDown) - (uiUp && !controllerUp);
                    const int horizontal = (uiRight && !controllerRight) - (uiLeft && !controllerLeft);
                    if (focus == BrowserDetailFocus || focus == BrowserRosterFocus)
                        scrollBrowserDetail(focus, vertical, horizontal);
                    else if (focus == 0) {
                        if (vertical) selectBrowserRow(vertical);
                        if (horizontal) moveFocus(horizontal);
                    } else if (vertical) moveFocus(vertical);
                }
            } else if (resultFocused && currentSnapshot.canonical
                       && currentSnapshot.journey == Client::NetworkJourney::Summary) {
                moveFinalSummary(currentSnapshot, (uiDown && !controllerDown ? 1 : 0) - (uiUp && !controllerUp ? 1 : 0),
                                 (uiRight && !controllerRight ? 8 : 0) - (uiLeft && !controllerLeft ? 8 : 0));
            } else if (resultFocused && currentSnapshot.canonical) {
                moveRetainedResult(*currentSnapshot.canonical,
                        (uiDown && !controllerDown ? 1 : 0) - (uiUp && !controllerUp ? 1 : 0),
                        (uiRight && !controllerRight ? 8 : 0) - (uiLeft && !controllerLeft ? 8 : 0));
            } else if (rankingFocused && currentSnapshot.canonical) {
                const auto maximum = rankingMaximumScroll(*currentSnapshot.canonical, service.getVideo().getScreen().getClientWidth(),
                        service.getVideo().getScreen().getClientHeight(), true,
                        static_cast<int>(matchStatus(currentSnapshot, service.getVideo().getScreen().getClientWidth()).rows.size()));
                if (uiUp && !controllerUp)
                    rankingScroll = std::clamp(rankingScroll - 1, 0, static_cast<int>(maximum));
                if (uiDown && !controllerDown)
                    rankingScroll = std::min<int>(static_cast<int>(maximum), rankingScroll + 1);
                if (uiLeft && !controllerLeft) moveFocus(-1);
                if (uiRight && !controllerRight) moveFocus(1);
            } else {
                if (uiUp && !controllerUp) moveFocus(-1);
                if (uiDown && !controllerDown) moveFocus(1);
                if ((roundSummary || currentSnapshot.journey == Client::NetworkJourney::Summary)
                    && uiLeft && !controllerLeft) moveFocus(-1);
                if ((roundSummary || currentSnapshot.journey == Client::NetworkJourney::Summary)
                    && uiRight && !controllerRight) moveFocus(1);
            }
            controllerConfirm = uiConfirm; controllerBack = uiBack;
            controllerUp = uiUp; controllerDown = uiDown;
            controllerLeft = uiLeft; controllerRight = uiRight;
        } else {
            // Track held gameplay controls without treating them as session actions. This prevents
            // an already-held button from activating a control when a round summary first appears.
            controllerConfirm = uiConfirm; controllerBack = uiBack;
            controllerUp = uiUp; controllerDown = uiDown;
            controllerLeft = uiLeft; controllerRight = uiRight;
        }
        browserPreviousHeld = uiPrevious;
        browserNextHeld = uiNext;
        previousRoundSummary = roundSummary;
        if (confirmation != Confirmation::None && !uiConfirm
            && !service.getInput().isPressed(SDLK_RETURN) && !service.getInput().isPressed(SDLK_SPACE))
            confirmationInputArmed = true;
        consumedKeyboardActions = 0;
        if (currentSnapshot.journey != lastJourney) {
            std::string retryReason;
            const bool canRetry = currentSnapshot.journey == Client::NetworkJourney::Failure
                                  && retryEligible(currentSnapshot, retryReason);
            // Setup navigation chooses its own destination (notably Password after denial).
            // Preserve that choice when reset() is observed on the following frame.
            if (currentSnapshot.journey != Client::NetworkJourney::Inactive) {
                focus = canRetry && currentSnapshot.host
                        && currentSnapshot.failure == "The selected port is unavailable. Choose another port and try again." ? 1 : 0;
                if (canRetry && !currentSnapshot.host && currentSnapshot.failure == "Connection not authorized.") focus = 1;
            }
            confirmation = Confirmation::None; scoreOverlay = false;
            const bool stable = currentSnapshot.journey == Client::NetworkJourney::Lobby
                    || currentSnapshot.journey == Client::NetworkJourney::Match
                    || currentSnapshot.journey == Client::NetworkJourney::Summary;
            if (stable && lastStableJourney != currentSnapshot.journey) {
                if (currentSnapshot.journey == Client::NetworkJourney::Lobby) setupScroll = 0;
                if (currentSnapshot.journey == Client::NetworkJourney::Match) rankingScroll = 0;
            }
            if (stable) lastStableJourney = currentSnapshot.journey;
            lastJourney = currentSnapshot.journey;
            previousRetryEligible = canRetry;
        } else if (currentSnapshot.journey == Client::NetworkJourney::Failure) {
            std::string retryReason;
            const bool canRetry = retryEligible(currentSnapshot, retryReason);
            if (canRetry != previousRetryEligible) {
                focus = canRetry && currentSnapshot.host
                        && currentSnapshot.failure == "The selected port is unavailable. Choose another port and try again." ? 1 : 0;
                previousRetryEligible = canRetry;
            } else if (focus >= (canRetry ? 3 : 2)) focus = 0;
        } else {
            previousRetryEligible = false;
        }
        // Dispatch this frame's input against the visible pending default first.
        // Only an untouched Browse entry follows the first completed result.
        if (currentSnapshot.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Browser
            && followInitialBrowserFocus && !browser.loading()) {
            followInitialBrowserFocus = false;
            focus = browserFocusEnabled(0) ? 0 : 2;
        }
    }

    void NetworkMenu::drawText(Int32 x, Int32 y, const std::string &text, Color color) const { font.print(x, y, color, text); }
    void NetworkMenu::drawClippedText(Int32 x, Int32 y, const std::string &text,
                                       std::size_t characters, Color color) const {
        drawText(x, y, utf8Clipped(text, characters), color);
    }
    void NetworkMenu::drawWrappedText(Int32 x, Int32 y, const std::string &text,
                                      std::size_t charactersPerLine, std::size_t maximumLines,
                                      Color color) const {
        std::size_t offset = 0;
        for (std::size_t line = 0; line < maximumLines && offset < text.size(); ++line) {
            const std::size_t candidateEnd = offset + utf8ByteOffset(
                    std::string_view(text).substr(offset), charactersPerLine);
            std::size_t end = candidateEnd;
            if (candidateEnd < text.size()) {
                const auto space = text.rfind(' ', candidateEnd);
                if (space != std::string::npos && space > offset) end = space;
            }
            if (end == offset) end = candidateEnd;
            drawText(x, y - static_cast<Int32>(line) * 18, text.substr(offset, end - offset), color);
            offset = end;
            while (offset < text.size() && text[offset] == ' ') ++offset;
        }
    }
    void NetworkMenu::drawBevel(Int32 x, Int32 y, Int32 width, Int32 height, bool inset) const {
        // Same two-line light/dark frame as Gui::Control, in bottom-left coordinates.
        const Color top = inset ? Color::BLACK : Color(235);
        const Color bottom = inset ? Color(235) : Color::BLACK;
        for (Int32 offset = 0; offset < 2; ++offset) {
            renderer.line(Vector(x + offset, y + offset), Vector(x + offset, y + height - 1), 1, top);
            renderer.line(Vector(x + offset, y + height - 1 - offset),
                          Vector(x + width - 1, y + height - 1 - offset), 1, top);
            renderer.line(Vector(x + width - 1 - offset, y),
                          Vector(x + width - 1 - offset, y + height - 1 - offset), 1, bottom);
            renderer.line(Vector(x + offset, y + offset), Vector(x + width - 1, y + offset), 1, bottom);
        }
    }

    void NetworkMenu::drawPanel(Int32 x, Int32 y, Int32 width, Int32 height, const std::string &title) const {
        renderer.quadXY(Vector(x, y), Vector(width, height), Color(192));
        drawBevel(x, y, width, height);
        if (!title.empty()) {
            renderer.quadXY(Vector(x + 2, y + height - 20), Vector(width - 4, 18), Color(0, 0, 200));
            drawText(x + 6, y + height - 18, title, Color::WHITE);
        }
    }

    void NetworkMenu::drawField(Int32 x, Int32 y, Int32 width, Int32 height, bool selected) const {
        renderer.quadXY(Vector(x, y), Vector(width, height), Color::WHITE);
        drawBevel(x, y, width, height, true);
        drawFocusKeyline(x, y, width, height, selected);
    }

    void NetworkMenu::drawButton(Int32 x, Int32 y, Int32 width, Int32 height,
                                const std::string &text, bool selected, bool enabled, bool clientSpace) const {
        Int32 px = pointerX, py = pointerY;
        if (!clientSpace) {
            const auto &screen = service.getVideo().getScreen();
            const auto scale = canvasScale(screen.getClientWidth(), screen.getClientHeight());
            px = Int32((px - (screen.getClientWidth() - Int32(CanvasWidth * scale)) / 2) / scale);
            py = Int32((py - (screen.getClientHeight() - Int32(CanvasHeight * scale)) / 2) / scale);
        }
        const bool heldPointer = pointerHeld && pointerJourney == renderingJourney && pointerScreen == setupScreen
                && pointerConfirmation == confirmation && pointerInside(px, py, x, y, width, height);
        const bool heldKey = selected && (controllerConfirm || service.getInput().isPressed(SDLK_RETURN)
                                         || service.getInput().isPressed(SDLK_SPACE));
        const bool pressed = enabled && (heldPointer || heldKey)
                && (confirmation == Confirmation::None || confirmationInputArmed);
        renderer.quadXY(Vector(x, y), Vector(width, height), Color(192));
        if (enabled) drawBevel(x, y, width, height, pressed);
        else renderer.frame(Vector(x, y), Vector(width, height), 1, Color::BLACK);
        // Availability does not change baseline traversal or retained focus.
        drawFocusKeyline(x, y, width, height, selected);
        drawText(x + (width - static_cast<Int32>(utf8Length(text)) * 8) / 2 + pressed,
                 y + (height - 16) / 2 - pressed, text);
    }

    void NetworkMenu::drawAction(Int32 y, const std::string &text, bool selected, bool enabled) const {
        drawButton(275, y, 300, 32, text, selected, enabled);
    }

    void NetworkMenu::selectBrowserRow(int direction) {
        if (!browser.available()) return;
        const auto &rows = browser.result().listings;
        if (rows.empty()) return;
        const auto current = std::find_if(rows.begin(), rows.end(), [&](const auto &row) { return row.id == selectedListing; });
        const int index = current == rows.end() ? 0 : std::clamp(static_cast<int>(current - rows.begin()) + direction, 0, static_cast<int>(rows.size()) - 1);
        setBrowserSelection(rows[index]);
        if (index < browserScroll) browserScroll = index;
        if (index >= browserScroll + BrowserVisibleRows) browserScroll = index - BrowserVisibleRows + 1;
    }

    const Client::DirectoryListing *NetworkMenu::selectedBrowserListing() const {
        if (!browser.available()) return nullptr;
        const auto &rows = browser.result().listings;
        const auto selected = std::find_if(rows.begin(), rows.end(), [&](const auto &row) {
            return row.id == selectedListing && (selectedSessionIdentity.empty() || row.sessionId == selectedSessionIdentity);
        });
        return selected == rows.end() ? nullptr : &*selected;
    }

    const std::vector<std::string> *NetworkMenu::browserRoster(const Client::DirectoryListing *selected) const {
        if (!selected || browser.loading() || browser.stale() || directoryExpired(*selected)) return nullptr;
        return selected->connectedPlayers ? &*selected->connectedPlayers : nullptr;
    }

    void NetworkMenu::setBrowserSelection(const Client::DirectoryListing &row) {
        followInitialBrowserFocus = false;
        if (selectedListing != row.id || selectedSessionIdentity != row.sessionId)
            browserDetailScroll = browserRosterScroll = browserRosterColumn = 0;
        selectedListing = row.id;
        selectedSessionIdentity = row.sessionId;
    }

    int NetworkMenu::browserViewportAt(Int32 x, Int32 y) const {
        const auto *selected = selectedBrowserListing();
        if (!selected) return 0;
        if (pointerInside(x, y, BrowserRosterX, BrowserRosterBottom, BrowserDetailWidth, BrowserRosterTop - BrowserRosterBottom))
            return BrowserRosterFocus;
        if (x >= BrowserDetailX && x < BrowserDetailX + BrowserDetailWidth
            && y >= BrowserDetailBottom && y < BrowserDetailTop) {
            const auto detail = browserDetails(selected, true, browser.loading() || browser.stale(), false);
            if (y >= BrowserDetailTop - detail.visibleFields() * BrowserLinePitch) return BrowserDetailFocus;
        }
        return 0;
    }

    void NetworkMenu::scrollBrowserDetail(int target, int rows, int columns) {
        const auto *selected = selectedBrowserListing();
        if (target == BrowserDetailFocus) {
            const auto detail = browserDetails(selected, browser.available(), browser.loading() || browser.stale(),
                                               !selectedListing.empty());
            browserDetailScroll = std::clamp(browserDetailScroll + rows, 0, detail.maximumScroll());
        } else if (const auto *roster = browserRoster(selected)) {
            browserRosterScroll = std::clamp(browserRosterScroll + rows, 0, rosterMaximumLine(*roster));
            browserRosterColumn = std::clamp(browserRosterColumn + columns, 0, rosterMaximumColumn(*roster));
        } else browserRosterScroll = browserRosterColumn = 0;
    }

    void NetworkMenu::joinSelected() {
        if (!browser.available() || browser.loading() || browser.stale()) return;
        const auto &rows = browser.result().listings;
        const auto selected = std::find_if(rows.begin(), rows.end(), [&](const auto &row) { return row.id == selectedListing; });
        if (selected == rows.end() || !browserFocusEnabled(1)) return;
        browserSelection = *selected;
        browserSelection->connectedPlayers.reset();
        browserSelection->sessionName.reset();
        if (!joinFromBrowser) { playerHostedAddress = address; playerHostedPort = port; }
        joinFromBrowser = true;
        address = selected->endpoint.host; port = std::to_string(selected->endpoint.port);
        clearPassword();
        setupScreen = SetupScreen::Join; focus = selected->passwordRequired ? 2 : setupFields();
    }

    bool NetworkMenu::browserFocusEnabled(int index) const {
        if (index == 0) return browser.available() && !browser.result().listings.empty();
        if (index == 1) {
            const auto &rows = browser.result().listings;
            const auto selected = std::find_if(rows.begin(), rows.end(), [&](const auto &row) { return row.id == selectedListing; });
            return browser.available() && selected != rows.end() && (selectedSessionIdentity.empty() || selectedSessionIdentity == selected->sessionId)
                && selected->joinable() && !browser.stale() && !browser.loading();
        }
        if (index == 2) return !browser.loading();
        if (index == 4) return browser.hasPrevious() && !browser.loading();
        if (index == 5) return !browser.result().nextCursor.empty() && !browser.stale() && !browser.loading();
        if (index == BrowserDetailFocus) {
            const auto *selected = selectedBrowserListing();
            return selected && browserDetails(selected, true, browser.loading() || browser.stale(), false).maximumScroll() > 0;
        }
        if (index == BrowserRosterFocus) {
            const auto *roster = browserRoster(selectedBrowserListing());
            return roster && (rosterMaximumLine(*roster) != 0 || rosterMaximumColumn(*roster) != 0);
        }
        return index == 3 || index == 6;
    }

    void NetworkMenu::drawBrowser() const {
        constexpr Int32 ModeX = 286, HostingX = 418, PlayersX = 530, PhaseX = 602, AccessX = 702;
        drawPanel(24, 24, 802, 544, "BROWSE SESSIONS");
        const auto &rows = browser.result().listings;
        const bool visibleRows = browser.available();
        const bool replacement = !browser.loading() && (!visibleRows || rows.empty());
        const bool unconfirmed = browser.loading() || browser.stale();
        if (browser.loading()) drawClippedText(34, 516,
            visibleRows && !rows.empty() ? "Refreshing... Previous results may be out of date." : "Loading sessions...", 82);
        else if (visibleRows && browser.stale()) drawClippedText(34, 516,
            "Directory unavailable. Previous results may be out of date.", 82);
        renderer.quadXY(Vector(32, 490), Vector(786, 20), Color(170));
        drawText(34, 494, "Session / endpoint"); drawText(ModeX, 494, "Mode");
        drawText(HostingX, 494, "Hosting"); drawText(PlayersX, 494, "Players");
        drawText(PhaseX, 494, "Phase"); drawText(AccessX, 494, "Access");
        drawField(32, 248, 786, 242);
        if (replacement) {
            drawText(40, 470, !visibleRows
                ? "Directory unavailable. Direct connection and local play are still available."
                : browser.result().nextCursor.empty()
                    ? "No active sessions listed. You can host a session or connect directly."
                    : "No active sessions on this page. Continue with Next page.", Color(89));
        }
        const auto *selected = selectedBrowserListing();
        // Keep the table keyline inside the white body and out of the headings.
        drawFocusKeyline(36, 252, 778, 234, focus == 0 && visibleRows && !rows.empty() && !selected);
        for (int index = browserScroll; visibleRows && index < static_cast<int>(rows.size()) && index < browserScroll + BrowserVisibleRows; ++index) {
            const auto &row = rows[index]; const Int32 y = 470 - (index - browserScroll) * 22;
            const bool selection = &row == selected;
            if (selection) renderer.quadXY(Vector(34, y - 4), Vector(782, 22), Color(0, 0, 200));
            const Color rowColor = selection ? Color::WHITE : Color::BLACK;
            const auto label = row.sessionName ? *row.sessionName : row.endpoint.host + ":" + std::to_string(row.endpoint.port);
            drawClippedText(38, y, (selection ? "> " : "  ") + label, 30, rowColor);
            drawText(ModeX, y, directoryMode(row), rowColor);
            drawText(HostingX, y, row.dedicated() ? "Dedicated" : "Player-hosted", rowColor);
            drawText(PlayersX, y, std::to_string(row.players) + " / " + std::to_string(row.capacity), rowColor);
            drawText(PhaseX, y, directoryPhase(row), rowColor);
            drawText(AccessX, y, directoryAccess(row, unconfirmed), rowColor);
            drawFocusKeyline(34, y - 4, 782, 22, selection && focus == 0);
        }
        renderer.frame(Vector(32, 108), Vector(786, 128), 1.0f, Color::BLACK);
        // Retain the identity for recovery, but only explain a missing selection
        // when there are still listings to inspect.
        const auto details = browserDetails(selected, visibleRows, unconfirmed, !rows.empty() && !selectedListing.empty());
        const int first = std::min(browserDetailScroll, details.maximumScroll());
        const int shown = std::min(details.visibleFields(), static_cast<int>(details.fields.size()) - first);
        const int topLine = BrowserDetailTop - font.getCharHeight();
        const int detailHeight = details.visibleFields() * BrowserLinePitch;
        drawFocusKeyline(BrowserDetailX, BrowserDetailTop - detailHeight, BrowserDetailWidth, detailHeight,
                         focus == BrowserDetailFocus && details.maximumScroll() > 0);
        for (int line = 0; line < shown; ++line)
            drawText(BrowserDetailX, topLine - line * BrowserLinePitch, details.fields[first + line]);
        for (std::size_t line = 0; line < details.reason.size(); ++line)
            drawText(BrowserDetailX, topLine - (shown + static_cast<int>(line)) * BrowserLinePitch, details.reason[line]);
        if (selected) {
            const auto *roster = browserRoster(selected);
            const int vertical = roster ? rosterMaximumLine(*roster) : 0;
            const int horizontal = roster ? rosterMaximumColumn(*roster) : 0;
            const int start = std::min(browserRosterScroll, vertical);
            const int column = std::min(browserRosterColumn, horizontal);
            drawField(BrowserRosterX, BrowserRosterBottom, BrowserDetailWidth, BrowserRosterTop - BrowserRosterBottom);
            // Keep the bottom keyline flush with the box so it clears the count below.
            drawFocusKeyline(BrowserRosterX, BrowserRosterBottom + 2, BrowserDetailWidth,
                             BrowserRosterTop - BrowserRosterBottom - 2, focus == BrowserRosterFocus && (vertical || horizontal));
            constexpr int TextX = BrowserRosterX + 8, TextY = BrowserRosterTop - 20;
            const int count = roster ? std::min(BrowserRosterRows, static_cast<int>(roster->size()) - start) : 0;
            if (!roster || roster->empty()) {
                drawText(TextX, TextY, roster ? "No connected players." : "Player names unavailable.", Color(89));
            } else {
                for (int line = 0; line < count; ++line)
                    drawText(TextX, TextY - line * BrowserLinePitch,
                             utf8Slice((*roster)[start + line], column, BrowserRosterColumns));
            }
            if (roster) {
                const auto total = std::to_string(roster->size());
                auto position = vertical ? std::to_string(start + 1) + "–" + std::to_string(start + count) + " / " + total
                                         : total + " connected";
                if (horizontal) position += "  Col " + std::to_string(column + 1) + "/" + std::to_string(horizontal + 1);
                drawText(BrowserRosterX + BrowserDetailWidth - font.getTextWidth(position, 16), BrowserDetailBottom, position);
            }
        }
        const bool pagination = browser.hasPrevious() || !browser.result().nextCursor.empty();
        if (pagination) {
            const std::string page = "Page " + std::to_string(browser.pageNumber());
            drawText(425 - static_cast<Int32>(utf8Length(page)) * 4, 76, page);
        }
        for (const auto &action: BrowserActions) {
            if (!pagination && (action.focus == 4 || action.focus == 5)) continue;
            const bool enabled = browserFocusEnabled(action.focus);
            drawButton(action.x, action.y, action.width, action.height,
                action.caption, focus == action.focus, enabled);
        }
    }

    void NetworkMenu::drawFocusKeyline(
            Int32 x, Int32 y, Int32 width, Int32 height, bool selected) const {
        if (selected) renderer.frame(Vector(x - 2, y - 2), Vector(width + 4, height + 4), 2.0f, Color::BLACK);
    }

    void NetworkMenu::drawMenuCanvas(Int32 width, Int32 height) const {
        if (renderMenuBackground) renderMenuBackground();
        const Float32 scale = canvasScale(width, height);
        const Int32 tx = (width - Int32(CanvasWidth * scale)) / 2;
        const Int32 ty = (height - Int32(CanvasHeight * scale)) / 2;
        renderer.setViewMatrix(Matrix::translate(Float32(tx), Float32(ty), 0) * Matrix::scale(scale, scale, 1));
        renderer.quadXY(Vector(0, 0), Vector(CanvasWidth, CanvasHeight), Color(192));
        renderer.frame(Vector(0, 0), Vector(CanvasWidth, CanvasHeight), 2.0f, Color::BLACK);
        const std::string version = std::string("version ") + APP_VERSION;
        drawText((CanvasWidth - font.getTextWidth(version, font.getCharHeight())) / 2, 581, version);
        renderer.quadXY(Vector(325, 600), Vector(200, 95), Vector(0, 1), Vector(1, -1),
                        Material::makeTexture(menuBannerTexture));
        drawPanel(24, 24, 802, 544, "");
    }

    void NetworkMenu::drawPlayers(const Client::NetworkRuntimeSnapshot &snap) const {
        const auto &state = *snap.canonical;
        const auto layout = lobbyParticipantLayout(liveOrdinaryLobby(snap), state.result.available, snap.host, snap.publicSession);
        const auto visible = lobbyListWindow(setupScroll, state.participants.size(), layout.rows);
        Int32 y = layout.firstRowY;
        for (std::size_t row = 0; row < visible.count; ++row) {
            const auto &participant = state.participants[visible.first + row];
            drawClippedText(42, y, participantLabel(state, participant.participantId), 12);
            drawClippedText(142, y,
                    participant.connection == Network::Replication::ConnectionState::Connected
                    ? "Connected" : "Reconnecting", 13);
            drawText(254, y, participant.ready ? "Ready" : "Not ready");
            drawText(350, y, std::to_string(participant.ownedPlayerIds.size()));
            y -= 18;
        }
    }

    NetworkMenu::MatchStatus NetworkMenu::matchStatus(
            const Client::NetworkRuntimeSnapshot &snap, Int32,
            const std::string &connectionState, bool showLiveNetworkState) const {
        MatchStatus result{};
        result.rows.push_back(std::string(snap.host ? "Host" : "Guest")
                             + (snap.publicSession ? " • Dedicated session • " : " • LAN session • ") + connectionState);
        if (snap.host && !snap.publicSession) {
            if (snap.directoryAvailable) result.rows.push_back("Directory: Listed");
            else if (snap.directoryRegistering) result.rows.push_back("Directory: Registering…");
        }
        std::string networkState;
        if (showLiveNetworkState && snap.presentation.degraded) networkState = "Network connection degraded.";
        if (showLiveNetworkState && snap.presentation.resynchronizing) {
            if (!networkState.empty()) networkState += " • ";
            networkState += "Last confirmed state • Synchronizing current state…";
        }
        if (!networkState.empty()) result.rows.push_back(networkState);
        return result;
    }

    void NetworkMenu::drawMatch(
            const Client::NetworkRuntimeSnapshot &snap, Int32 width, Int32 height, bool interactive,
            const std::string &connectionState, bool showLiveNetworkState) const {
        if (!snap.canonical) return;
        worldPresenter.render(*snap.canonical, snap.presentation, snap.presentedPlayers, width, height);
        renderer.setViewMatrix(Matrix::IDENTITY);
        const auto &state = *snap.canonical;
        const auto status = matchStatus(snap, width, connectionState, showLiveNetworkState);
        const auto footer = NetworkRoundSummary::footer(static_cast<int>(status.rows.size()));
        const bool nonFinal = NetworkRoundSummary::applies(state);
        const int statusY = footer.statusY;
        const int actionY = nonFinal ? footer.actionY : 84;
        if (nonFinal) {
            renderer.setBlendFunc(BlendFunc::SrcAlpha);
            renderer.quadXY(Vector(0, 0), Vector(width, height), NetworkRoundSummary::curtainColor(state));
            renderer.setBlendFunc(BlendFunc::None);
        }
        if (state.phase == Network::Replication::Phase::ActiveRound) {
            const auto limit = state.settings.roundLimit;
            if (limit > 0) ArenaRoundCounter::render(renderer, font, width, height, state.currentRoundNumber, limit);
            if (showLiveNetworkState && !snap.presentation.retainingLastConfirmedState
                && !snap.presentation.reconnecting && !snap.presentation.resynchronizing
                && showPracticeCue(state, snap.localParticipantId, snap.confirmedPredatorDeparted)) {
                const std::string label = "Practice";
                const auto labelWidth = font.getTextWidth(label, font.getCharHeight());
                const Int32 x = (width - labelWidth) / 2;
                const Int32 y = height - (limit > 0 ? 44 : 20);
                renderer.quadXY(Vector(x - 4, y - 1), Vector(labelWidth + 8, 18), Color::BLACK);
                font.print(x, y, Color::WHITE, label);
            }
        }
        Int32 y = height - 24;
        for (const auto &event: state.messages.events) {
            drawText(16, y, event, Color::YELLOW); y -= 16; if (y < height - 88) break;
        }
        if (state.phase == Network::Replication::Phase::RoundSummary) {
            drawRoundSummary(snap, width, height, static_cast<int>(status.rows.size()));
        } else {
            const auto lines = rankingLines(state);
            const std::size_t maximumRows = static_cast<std::size_t>(std::max<Int32>(1, (height - 160) / 16));
            const std::size_t maximumFirst = lines.size() > maximumRows ? lines.size() - maximumRows : 0;
            const std::size_t first = std::min<std::size_t>(rankingScroll, maximumFirst);
            Int32 rankY = height - 24;
            for (std::size_t index = first; index < lines.size() && index < first + maximumRows; ++index) {
                drawText(width - 16 - static_cast<Int32>(utf8Length(lines[index].text)) * 8,
                         rankY, lines[index].text, lines[index].color);
                rankY -= 16;
            }
            if (maximumFirst != 0) {
                const std::string position = "Ranking " + std::to_string(first + 1) + "–"
                        + std::to_string(std::min(lines.size(), first + maximumRows)) + "/"
                        + std::to_string(lines.size()) + " • PgUp/PgDn";
                drawText(width - 16 - static_cast<Int32>(utf8Length(position)) * 8, rankY, position, Color::WHITE);
            }
        }
        const Int32 statusHeight = footer.statusHeight;
        renderer.setBlendFunc(BlendFunc::SrcAlpha);
        renderer.quadXY(Vector(16, statusY), Vector(width - 32, statusHeight), Color(0, 0, 255, 179));
        renderer.setBlendFunc(BlendFunc::None);
        for (std::size_t row = 0; row < status.rows.size(); ++row)
            drawText(20, statusY + 4 + static_cast<Int32>(row) * 16, status.rows[row], Color::YELLOW);
        const bool waiting = (state.phase == Network::Replication::Phase::ActiveRound || nonFinal)
            && std::any_of(state.players.begin(), state.players.end(), [&](const auto &player) {
                return player.ownerParticipantId == snap.localParticipantId
                    && player.lifeState == Network::Replication::LifeState::Waiting;
            });
        if (waiting) {
            const Int32 feedbackWidth = width - 400;
            const int waitingY = nonFinal ? actionY : 24 + statusHeight;
            renderer.setBlendFunc(BlendFunc::SrcAlpha);
            renderer.quadXY(Vector(16, waitingY), Vector(feedbackWidth, 24), Color(0, 0, 255, 179));
            renderer.setBlendFunc(BlendFunc::None);
            drawWrappedText(20, waitingY + 4, state.currentRoundNumber < state.settings.roundLimit
                ? "Your players join next round." : "Waiting for the next match.",
                static_cast<std::size_t>((feedbackWidth - 8) / 8), 2, Color::YELLOW);
        }
        if (interactive) {
            const auto actions = matchFocus(snap);
            if (actions.advance) {
                drawButton(width - 368, actionY, 168, 34, "Advance round", focus == 0, true, true);
            }
            const bool selected = focus == actions.session();
            drawButton(width - 184, actionY, 168, 34, snap.host ? "End session" : "Leave session", selected, true, true);
        }
        if (tabScoreVisible(scoreOverlay, snap)) drawActiveScore(state);
        if (interactive && confirmation != Confirmation::None) drawConfirmation();
    }

    void NetworkMenu::drawRoundSummary(
            const Client::NetworkRuntimeSnapshot &snap, Int32 width, Int32 height, int statusRows) const {
        const auto &state = *snap.canonical;
        const int rankingFocus = matchFocus(snap).ranking();
        if (NetworkRoundSummary::applies(state)) {
            namespace S = NetworkRoundSummary;
            const auto rows = S::rows(state);
            const std::string progress = "Rounds: " + std::to_string(state.currentRoundNumber) + "|"
                    + std::to_string(state.settings.roundLimit);
            const auto next = RoundStatusStrip::nextLabel(roundEndSeconds(state.roundEndCountdown));
            const auto layout = S::layout(rows, nonFinalRoundOutcome(state),
                                          width, height, static_cast<std::size_t>(rankingScroll), statusRows,
                                          RoundStatusStrip::contentWidth(font, progress, next));
            RoundScoreTable::render(renderer, font, layout, S::visibleRows(rows, layout));
            drawFocusKeyline(layout.tableLeft - 2, layout.rankingFocusBottom, layout.tableWidth + 4,
                             layout.scoreY - RoundScoreTable::TextHeight - layout.rankingFocusBottom, focus == rankingFocus);
            if (layout.maximumFirst != 0)
                drawText(layout.tableLeft, layout.positionY, "Ranking " + std::to_string(layout.first + 1) + "–"
                         + std::to_string(layout.first + layout.count) + "/" + std::to_string(rows.size()));
            for (std::size_t row = 0; row < layout.outcomeRows.size(); ++row)
                drawText(layout.left, layout.outcomeY + static_cast<int>(layout.outcomeRows.size() - row - 1) * 18,
                         layout.outcomeRows[row], Color::WHITE);
            drawText(layout.left, layout.phaseY, Network::Replication::acceptsGameplayInput(state) ? "World active • 1s"
                      : "Round frozen", Color::WHITE);
            RoundStatusStrip::render(renderer, font, layout, progress, next);
            return;
        }
        const auto lines = rankingLines(state);
        const auto layout = roundPanelLayout(state, width, height);
        const Int32 panelWidth = layout.width;
        const Int32 top = height - 40;
        const Int32 panelHeight = layout.height;
        const Int32 bottom = top - panelHeight;
        const Int32 left = (width - panelWidth) / 2;
        drawPanel(left, bottom, panelWidth, panelHeight, "");
        const std::string rounds = "Rounds: " + std::to_string(state.currentRoundNumber) + "|"
                + std::to_string(state.settings.roundLimit);
        if (state.settings.roundLimit > 0)
            drawText(left + panelWidth - 16 - static_cast<Int32>(utf8Length(rounds)) * 8, top - 24, rounds);
        renderer.quadXY(Vector(left + 16, top - 58), Vector(panelWidth - 32, 18), Color(0, 0, 200));
        drawText(left + panelWidth / 2 - 44, top - 56, "---SCORE---", Color::WHITE);
        const auto visibleRows = layout.visibleRows;
        const std::size_t maximumFirst = lines.size() > visibleRows ? lines.size() - visibleRows : 0;
        const std::size_t first = std::min<std::size_t>(rankingScroll, maximumFirst);
        const Int32 bodyBottom = bottom + layout.footerHeight - 4;
        const Int32 bodyHeight = top - 66 - bodyBottom;
        renderer.setBlendFunc(BlendFunc::SrcAlpha);
        renderer.quadXY(Vector(left + 24, bodyBottom), Vector(panelWidth - 48, bodyHeight), Color(0, 0, 255, 179));
        renderer.setBlendFunc(BlendFunc::None);
        drawBevel(left + 24, bodyBottom, panelWidth - 48, bodyHeight, true);
        drawFocusKeyline(left + 24, bodyBottom, panelWidth - 48, bodyHeight, focus == rankingFocus);
        Int32 rowY = top - 88;
        for (std::size_t index = first; index < lines.size() && index < first + visibleRows; ++index, rowY -= 18)
            drawText(left + 32, rowY, lines[index].text, lines[index].color);
        const std::string phase = Network::Replication::acceptsGameplayInput(state) ? "World active • 1s"
                : "Round frozen • Final results in " + std::to_string(roundEndSeconds(state.roundEndCountdown)) + "s";
        for (std::size_t row = 0; row < layout.outcomeRows.size(); ++row)
            drawText(left + 32, bottom + 48 + static_cast<Int32>(layout.outcomeRows.size() - row - 1) * 18,
                     layout.outcomeRows[row]);
        drawText(left + 32, bottom + 26, phase);
        if (maximumFirst != 0)
            drawText(left + 32, bottom + 10, "Ranking " + std::to_string(first + 1) + "–"
                     + std::to_string(std::min(lines.size(), first + visibleRows)) + "/" + std::to_string(lines.size()));
    }

    void NetworkMenu::drawReconnectPanel(
            const Client::NetworkRuntimeSnapshot &snap, Int32 width, Int32 height) const {
        const Int32 panelWidth = std::min<Int32>(640, width - 32);
        const Int32 panelHeight = std::min<Int32>(340, height - 32);
        const Int32 x = (width - panelWidth) / 2;
        const Int32 y = (height - panelHeight) / 2;
        drawPanel(x, y, panelWidth, panelHeight, snap.publicSession && snap.host ? "HOST • RECONNECTING" : "RECONNECTING");
        const auto columns = static_cast<std::size_t>(std::max<Int32>(12, (panelWidth - 48) / 8));
        drawWrappedText(x + 24, y + panelHeight - 38,
                "Reconnecting to " + snap.endpoint.host + ':' + std::to_string(snap.endpoint.port) + "…",
                columns, 4);
        drawText(x + 24, y + panelHeight - 122,
                 std::to_string(std::max(1u, snap.reconnectSeconds.value_or(1))) + " seconds remaining");
        drawText(x + 24, y + panelHeight - 148, "Your player slots are reserved");
        if (snap.canonical && (snap.canonical->phase == Network::Replication::Phase::ActiveRound
                               || snap.canonical->phase == Network::Replication::Phase::RoundSummary)) {
            drawText(x + 24, y + panelHeight - 174, "Match continues while you reconnect");
            drawWrappedText(x + 24, y + panelHeight - 198,
                    "Reserved players receive no input and remain in play", columns, 2);
        }
        if (snap.publicSession && snap.host)
            drawWrappedText(x + 24, y + 86, "Reconnect to keep control. If time expires, the session ends.", columns, 2);
        drawButton(x + panelWidth / 2 - 100, y + 24, 200, 34, snap.host ? "End session" : "Leave session", true, true, true);
    }

    void NetworkMenu::drawHostEndedPanel(
            const Client::NetworkRuntimeSnapshot &snap, Int32 width, Int32 height) const {
        const Int32 panelWidth = std::min<Int32>(640, width - 32);
        const Int32 panelHeight = std::min<Int32>(260, height - 32);
        const Int32 x = (width - panelWidth) / 2, y = (height - panelHeight) / 2;
        drawPanel(x, y, panelWidth, panelHeight, "HOST ENDED SESSION");
        const auto columns = static_cast<std::size_t>(std::max<Int32>(12, (panelWidth - 48) / 8));
        drawWrappedText(x + 24, y + panelHeight - 76, "The host ended the session", columns, 2);
        drawWrappedText(x + 24, y + panelHeight - 112, "This session cannot be resumed", columns, 2);
        const bool matchActivityBegan = snap.canonical
                && (snap.canonical->round.has_value() || snap.canonical->result.available
                    || snap.canonical->completedRounds != 0
                    || snap.canonical->phase == Network::Replication::Phase::ActiveRound
                    || snap.canonical->phase == Network::Replication::Phase::RoundSummary
                    || snap.canonical->phase == Network::Replication::Phase::FinalSummary);
        if (matchActivityBegan)
            drawWrappedText(x + 24, y + panelHeight - 150,
                    "Session-only results were not saved to local statistics or Elo", columns, 2);
        drawButton(x + panelWidth / 2 - 110, y + 24, 220, 34, "Return to main menu", true, true, true);
    }

    void NetworkMenu::drawLobby(const Client::NetworkRuntimeSnapshot &snap) const {
        const auto &state = *snap.canonical;
        const bool live = liveOrdinaryLobby(snap);
        // A retained snapshot can still carry departed players and their owners
        // before the lobby roster is rebuilt. Reserved players are not departed.
        const auto admitted = [](const auto &player) {
            return player.lifeState != Network::Replication::LifeState::Departed;
        };
        const auto playerTotal = std::count_if(state.players.begin(), state.players.end(), admitted);
        const auto participantTotal = std::count_if(state.participants.begin(), state.participants.end(),
                [&](const auto &participant) {
                    return std::any_of(state.players.begin(), state.players.end(), [&](const auto &player) {
                        return player.ownerParticipantId == participant.participantId && admitted(player);
                    });
                });
        const auto drawTitleCount = [this](Int32 right, Int32 y, std::size_t count) {
            const auto text = std::to_string(count);
            drawText(right - 6 - font.getTextWidth(text, font.getCharHeight()), y, text, Color::WHITE);
        };
        if (live) {
            constexpr Int32 right = 820;
            const Int32 height = font.getCharHeight();
            const Int32 left = 30 + font.getTextWidth(lobbyTitle(snap.host), height) + 12;
            const auto port = ':' + std::to_string(snap.endpoint.port);
            std::string name = snap.endpoint.host;
            std::string endpoint = name + port;
            while (!name.empty() && font.getTextWidth(endpoint, height) > right - left) {
                name.resize(utf8ByteOffset(name, utf8Length(name) - 1));
                endpoint = name + "…" + port;
            }
            drawText(right - font.getTextWidth(endpoint, height), 550, endpoint, Color::WHITE);
            if (!snap.host) {
                drawText(42, 532, "Guest");
                if (snap.publicSession)
                    drawWrappedText(104, 532, "The host controls this session. It ends when the host leaves.", 88, 2);
            }
        } else if (snap.publicSession) {
            if (!snap.host) drawText(42, 528, "Guest");
            drawClippedText(42, 508, "Endpoint: " + snap.endpoint.host + ":" + std::to_string(snap.endpoint.port), 96);
            if (!snap.host)
                drawWrappedText(42, 488, "The host controls this session. It ends when the host leaves.", 96, 2);
        } else drawClippedText(42, snap.host ? 528 : 516,
                               std::string(snap.host ? "" : "Guest • ") + "Network session • " + snap.endpoint.host + ":"
                                + std::to_string(snap.endpoint.port), 96);
        if (snap.host && !snap.publicSession) {
            if (snap.directoryAvailable || snap.directoryRegistering)
                drawText(42, live ? 528 : 504, snap.directoryAvailable ? "Directory: Listed" : "Directory: Registering…");
            else drawButton(LobbyRetryLeft, lobbyRetryBottom(live), LobbyRetryWidth, lobbyRetryHeight(live),
                            "Directory: Unavailable • Retry publication (F5)",
                            focus == publicationFocusIndex(snap, localPlayers.size()));
        }
        const auto participants = lobbyParticipantLayout(live, state.result.available, snap.host, snap.publicSession);
        drawPanel(40, participants.bottom, participants.width, participants.top - participants.bottom, "PARTICIPANTS");
        drawTitleCount(40 + participants.width, participants.top - 18, participantTotal);
        renderer.quadXY(Vector(42, participants.top - 40), Vector(participants.width - 4, 20), Color(170));
        drawText(44, participants.top - 36, "Role"); drawText(142, participants.top - 36, "Connection");
        drawText(254, participants.top - 36, "Readiness"); drawText(350, participants.top - 36, "Owned");
        drawField(42, participants.bottom + 2, participants.width - 4, participants.top - 42 - participants.bottom);
        drawPlayers(snap);
        const auto rosterLayout = ordinaryLobbyRosterLayout(snap.host);
        const Int32 settingsTop = live ? participants.top : LobbySettingsTop;
        const Int32 settingsBottom = state.result.available ? LobbyRetainedSettingsBottom : rosterLayout.bottom;
        drawPanel(LobbySettingsLeft, settingsBottom, LobbySettingsRight - LobbySettingsLeft,
                  settingsTop - settingsBottom, "HOST MATCH SETTINGS");
        const std::array<std::string, LobbySettingFocusOrder.size()> settingLabels{
                "Mode:", "Teams:", "Friendly fire", "", "Level:", "Rounds 1–99:",
                "Assistance", "Quick Liquid", "Burnable Trees"};
        const std::array<std::string, LobbySettingFocusOrder.size()> settingValues{
                state.settings.mode, std::to_string(state.settings.teamCount), onOff(state.settings.friendlyFire),
                state.settings.levelPlan, levelDisplayName(state.settings.fixedLevel),
                std::to_string(state.settings.roundLimit), onOff(state.settings.assistance),
                onOff(state.settings.quickLiquid), onOff(state.settings.burnableTrees)};
        const bool retainedResult = state.result.available;
        if (!retainedResult) {
            drawPanel(40, rosterLayout.bottom, 526, rosterLayout.top - rosterLayout.bottom, "PLAYERS AND CONTROLS");
            drawTitleCount(566, rosterLayout.top - 18, playerTotal);
            renderer.quadXY(Vector(42, rosterLayout.top - 40), Vector(522, 20), Color(170));
            drawText(44, rosterLayout.top - 38, "Pos  Owner       Person                  Control");
            drawText(520, rosterLayout.top - 38, "Order");
            drawField(42, rosterLayout.bottom + 2, 522, rosterLayout.top - 42 - rosterLayout.bottom);
            std::vector<Network::Replication::PlayerState> visiblePlayers = state.players;
            std::sort(visiblePlayers.begin(), visiblePlayers.end(), [](const auto &left, const auto &right) {
                return left.rosterPosition < right.rosterPosition;
            });
            const auto visible = lobbyListWindow(setupScroll, visiblePlayers.size(), rosterLayout.rows);
            const auto localParticipant = std::find_if(state.participants.begin(), state.participants.end(),
                    [&snap](const auto &participant) { return participant.participantId == snap.localParticipantId; });
            for (std::size_t row = 0; row < visible.count; ++row) {
                const auto &player = visiblePlayers[visible.first + row];
                const Int32 rowBottom = rosterLayout.rowBottom(row);
                const Int32 rowY = rowBottom + 3;
                drawText(42, rowY, std::to_string(player.rosterPosition + 1));
                drawClippedText(78, rowY, participantLabel(state, player.ownerParticipantId), 11);
                std::optional<std::size_t> localIndex;
                if (localParticipant != state.participants.end()
                    && player.ownerParticipantId == snap.localParticipantId) {
                    const auto owned = std::find(localParticipant->ownedPlayerIds.begin(),
                                                 localParticipant->ownedPlayerIds.end(), player.playerId);
                    if (owned != localParticipant->ownedPlayerIds.end())
                        localIndex = static_cast<std::size_t>(std::distance(localParticipant->ownedPlayerIds.begin(), owned));
                }
                const std::string control = localIndex && *localIndex < localPlayers.size()
                        && localPlayers[*localIndex].controls
                        ? localPlayers[*localIndex].controls->getDescription()
                        : localIndex ? "No control" : "Read-only";
                if (localIndex && *localIndex < localPlayers.size()) {
                    drawField(166, rowBottom, 180, 20, focus == static_cast<int>(*localIndex) * 2);
                    drawField(350, rowBottom, 170, 20, focus == static_cast<int>(*localIndex) * 2 + 1);
                }
                drawClippedText(170, rowY, player.displayName, 21);
                drawClippedText(354, rowY, control, 19);
                if (snap.host) {
                    const int rosterFocus = static_cast<int>(localPlayers.size()) * 2 + 10
                            + static_cast<int>(visible.first + row);
                    drawButton(528, rowBottom, 34, 20, "↕", focus == rosterFocus);
                }
            }
        } else {
            // Fit the compact strip above the roster row and owned fields, leaving
            // the retained-result panel and its input region at y=350 and below.
            renderer.quadXY(Vector(42, 392), Vector(354, 18), Color(0, 0, 200));
            drawText(46, 394, "PLAYERS AND CONTROLS", Color::WHITE);
            drawTitleCount(398, 394, playerTotal);
            std::vector<Network::Replication::PlayerState> roster = state.players;
            std::sort(roster.begin(), roster.end(), [](const auto &left, const auto &right) {
                return left.rosterPosition < right.rosterPosition;
            });
            const int rosterFocusBase = static_cast<int>(localPlayers.size()) * 2 + 10;
            if (!roster.empty() && !(snap.host && focus >= rosterFocusBase
                    && focus < rosterFocusBase + static_cast<int>(roster.size()))) {
                const auto &player = roster[std::min<std::size_t>(setupScroll, roster.size() - 1)];
                if (snap.host) {
                    // Help only: the existing reorder target appears after traversal.
                    drawText(42, LobbyRetainedReorderBottom + 1, "Reorder: Tab/↑↓/pad ↑↓; Enter/Space/Confirm");
                } else drawClippedText(42, LobbyRetainedReorderBottom + 1,
                        "Roster " + std::to_string(player.rosterPosition + 1) + "/"
                        + std::to_string(roster.size()) + " • " + player.displayName + " • "
                        + participantLabel(state, player.ownerParticipantId), 44);
            }
            const auto controls = localControlWindow(focus, localPlayers.size(), true);
            for (std::size_t offset = 0; offset < controls.count; ++offset) {
                const std::size_t index = controls.first + offset;
                const auto rectangles = lobbyControlRectangles(offset, true);
                drawField(LobbyPersonLeft, rectangles.bottom, LobbyPersonWidth, LobbyControlRowHeight,
                          focus == static_cast<int>(index) * 2);
                drawField(LobbyControlLeft, rectangles.bottom, LobbyControlWidth, LobbyControlRowHeight,
                          focus == static_cast<int>(index) * 2 + 1);
                drawClippedText(LobbyPersonLeft + 2, rectangles.bottom + 2, "Person: " + localPlayers[index].name,
                                static_cast<std::size_t>((LobbyPersonWidth - 4) / 8));
                drawClippedText(LobbyControlLeft + 2, rectangles.bottom + 2,
                        "Control: " + (localPlayers[index].controls
                        ? localPlayers[index].controls->getDescription() : "No control"),
                        static_cast<std::size_t>((LobbyControlWidth - 4) / 8));
            }
        }
        const int readyIndex = static_cast<int>(localPlayers.size()) * 2;
        const bool team = state.settings.mode == "Team deathmatch";
        const Int32 fontHeight = font.getCharHeight();
        const Int32 charWidth = fontHeight / 2;
        for (std::size_t index = 0; index < LobbySettingFocusOrder.size(); ++index) {
            using namespace GameSettingsPresentation;
            const auto row = LobbySettingFocusOrder[index];
            const auto rect = lobbySettingRectangle(row, team);
            if (!rect) continue;
            const auto &rectangle = *rect;
            const bool selected = snap.host && focus == readyIndex + 1 + static_cast<int>(index);
            const auto &label = settingLabels[index];
            const auto &value = settingValues[index];
            const Int32 textY = rectangle.bottom + (rectangle.height - fontHeight) / 2;
            const Int32 labelX = rectangle.left + 4;
            const Int32 right = rectangle.left + rectangle.width - 4;
            if (isToggle(row)) {
                if (snap.host) {
                    const Int32 boxY = rectangle.bottom + (rectangle.height - CheckboxSize) / 2;
                    renderer.quadXY(Vector(labelX, boxY), Vector(CheckboxSize, CheckboxSize), Color(192));
                    drawBevel(labelX, boxY, CheckboxSize, CheckboxSize, value == "On");
                }
                const Int32 textX = labelX + (snap.host ? CheckboxLabelOffset : 0);
                drawClippedText(textX, textY, label + ": " + value, static_cast<std::size_t>((right - textX) / charWidth));
            } else {
                const bool compact = row == SettingRow::Teams || row == SettingRow::Rounds;
                const Int32 insetLeft = compact ? right - 68
                        : label.empty() ? labelX : labelX + font.getTextWidth(label, fontHeight) + 4;
                const Int32 markerX = right - 12;
                const Int32 valueRight = (snap.host ? markerX : right) - 4;
                drawText(labelX, textY, label);
                if (snap.host) {
                    drawField(insetLeft, rectangle.bottom, right - insetLeft, rectangle.height);
                    drawText(markerX, textY, "↻");
                }
                if (compact) drawText(valueRight - font.getTextWidth(value, fontHeight), textY, value);
                else drawClippedText(insetLeft + 4, textY, value,
                                     static_cast<std::size_t>((valueRight - insetLeft - 4) / charWidth));
            }
            // Keep the focus outset and its stroke inside the settings panel.
            const Int32 focusLeft = std::max(rectangle.left, LobbySettingsLeft + 4);
            const Int32 focusBottom = std::max(rectangle.bottom, settingsBottom + 4);
            drawFocusKeyline(focusLeft, focusBottom,
                             rectangle.left + rectangle.width - focusLeft,
                             rectangle.bottom + rectangle.height - focusBottom, selected);
        }
        std::string readyReason;
        const Int32 readyWidth = lobbyReadyWidth(snap.host);
        drawButton(LobbyReadyLeft, LobbyActionBottom, readyWidth, LobbyActionHeight,
                   confirmedLocalReady(snap) ? "Not Ready" : "Ready", focus == readyIndex,
                   localReadyEligible(readyReason));
        if (!snap.host && retainedResult) {
            const auto &status = state.messages.status;
            if (!status.empty() && status != "lobby" && status != "Lobby") {
                // Keep status in its existing bounded region between the
                // read-only line and footer.
                drawClippedText(448, 92, status, 45);
            }
        } else if (state.messages.status != "Lobby" && (!snap.host || !retainedResult))
            drawClippedText(42, retainedResult ? 118 : 144, state.messages.status, 96);
        if (snap.host) {
            std::vector<Network::Replication::PlayerState> roster = state.players;
            std::sort(roster.begin(), roster.end(), [](const auto &left, const auto &right) {
                return left.rosterPosition < right.rosterPosition;
            });
            const int rosterBase = readyIndex + 10;
            const auto visibleRoster = retainedResult ? retainedReorderWindow(focus, roster.size(), rosterBase)
                                                      : VisibleWindow{};
            if (retainedResult && visibleRoster.count != 0) {
                const auto selectedRoster = visibleRoster.first;
                drawButton(42, LobbyRetainedReorderBottom, 356, LobbyRetainedReorderHeight,
                           utf8Clipped("> Reorder " + std::to_string(selectedRoster + 1) + ". "
                                + roster[selectedRoster].displayName, 43), true);
            }
            std::string reason; const bool eligible = startEligible(snap, reason);
            const std::string_view readinessSuffix = LobbyReadinessReasonSuffix;
            if (reason.size() >= readinessSuffix.size()
                && reason.compare(reason.size() - readinessSuffix.size(), readinessSuffix.size(), readinessSuffix) == 0)
                drawText(LobbyReadyLeft + readyWidth + 8, LobbyActionBottom + 4, reason);
            else if (!reason.empty())
                drawClippedText(42, 116, reason, 96);
            else {
                const std::string ready = "All participants are ready.";
                drawText(LobbyStartLeft - 8 - font.getTextWidth(ready, font.getCharHeight()), LobbyActionBottom + 4, ready);
            }
            const int startIndex = readyIndex + 10 + static_cast<int>(roster.size());
            drawButton(LobbyStartLeft, LobbyActionBottom, 210, LobbyActionHeight, "Start match", focus == startIndex, eligible);
            drawButton(670, LobbyActionBottom, 150, LobbyActionHeight, "End for All", focus == startIndex + 1);
        } else {
            drawText(42, 116, "Host settings and authoritative roster order are read-only.");
            drawButton(645, 54, 175, 24, "Leave session", focus == readyIndex + 1);
        }
        if (state.result.available) drawRetainedResult(snap);
    }

    void NetworkMenu::drawSummary(const Client::NetworkRuntimeSnapshot &snap) const {
        const auto width = service.getVideo().getScreen().getClientWidth();
        const auto height = service.getVideo().getScreen().getClientHeight();
        worldPresenter.render(*snap.canonical, snap.presentation, snap.presentedPlayers, width, height);
        renderer.setViewMatrix(Matrix::IDENTITY);
        renderer.setProjectionMatrix(Matrix::orthographic(0, width, 0, height, -1, 1));
        FinalSummaryPresentation::render(renderer, font, finalSummaryPlan(snap));
    }

    FinalSummaryPresentation::Plan NetworkMenu::finalSummaryPlan(const Client::NetworkRuntimeSnapshot &snap) const {
        using namespace FinalSummaryPresentation;
        Model model;
        model.scope = snap.host ? Scope::NetworkHost : Scope::NetworkGuest;
        if (snap.canonical) {
            if (const auto result = Network::Replication::retainedResultView(snap.canonical->result)) {
                model.completedRounds = result->completedRounds;
                model.roundLimit = result->roundLimit;
                model.cumulative = resultScoreTable(*result);
            }
        }
        const bool enabled = snap.journey == Client::NetworkJourney::Summary && confirmation == Confirmation::None;
        if (snap.host) model.actions = {{Action::ReturnToLobby, enabled, enabled && focus == 0},
                                       {Action::EndSession, enabled, enabled && focus == 1}};
        else model.actions = {{Action::Leave, enabled, enabled && focus == 0}};
        model.navigationFocused = enabled && focus == (snap.host ? 2 : 1);
        return compose(model, service.getVideo().getScreen().getClientWidth(),
                       service.getVideo().getScreen().getClientHeight(), finalScroll);
    }

    void NetworkMenu::moveFinalSummary(const Client::NetworkRuntimeSnapshot &snap, int rows, int columns) {
        FinalSummaryPresentation::move(finalScroll, finalSummaryPlan(snap).bounds, rows, columns);
    }

    FinalSummaryPresentation::Plan NetworkMenu::retainedResultPlan(
            const Network::Replication::CanonicalState &state) const {
        using namespace FinalSummaryPresentation;
        auto table = scoreTable();
        if (const auto result = Network::Replication::retainedResultView(state.result))
            table = resultScoreTable(*result, true);
        return composeLobbyTable(table, LobbyTableViewport, retainedScroll);
    }

    void NetworkMenu::moveRetainedResult(const Network::Replication::CanonicalState &state, int rows, int columns) {
        if (rows || columns)
            FinalSummaryPresentation::move(retainedScroll, retainedResultPlan(state).bounds, rows, columns);
    }

    void NetworkMenu::drawRetainedResult(const Client::NetworkRuntimeSnapshot &snap) const {
        const auto &state = *snap.canonical;
        drawPanel(LobbyResultLeft, LobbyResultBottom, LobbyResultWidth, LobbyResultHeight,
                  "RETAINED RESULT • SESSION ONLY");
        drawText(50, 308, "State: " + state.result.state);
        const auto plan = retainedResultPlan(state);
        const auto &body = plan.layout.body;
        drawField(LobbyResultLeft + 10, CanvasHeight - body.y - body.height - 2,
                  LobbyResultWidth - 20, body.height + 4);
        renderer.quadXY(Vector(LobbyResultLeft + 14, CanvasHeight - plan.layout.rows.y),
                        Vector(LobbyResultWidth - 28, 1), Color(170));
        if (plan.bounds.horizontal) {
            const auto &back = plan.layout.horizontalBack;
            const auto &forward = plan.layout.horizontalForward;
            const int y = CanvasHeight - back.y - back.height;
            drawButton(back.x, y, back.width, back.height, "<", false, plan.scroll.horizontal > 0);
            drawButton(forward.x, y, forward.width, forward.height, ">", false,
                       plan.scroll.horizontal < plan.bounds.horizontal);
            constexpr int trackWidth = 144;
            const int thumb = std::max(16, trackWidth * body.width / plan.bounds.contentWidth);
            const int position = (trackWidth - thumb) * plan.scroll.horizontal / plan.bounds.horizontal;
            renderer.quadXY(Vector(back.x + back.width + 8, y + 5), Vector(trackWidth, 12), Color(170));
            renderer.quadXY(Vector(back.x + back.width + 8 + position, y + 5), Vector(thumb, 12), Color(222));
        }
        FinalSummaryPresentation::renderCommands(renderer, font, plan, CanvasHeight);
        const auto &nav = plan.layout.navigation;
        if (nav.height)
            drawFocusKeyline(nav.x, CanvasHeight - nav.y - nav.height, nav.width, nav.height,
                             focus == resultFocusIndex(snap, localPlayers.size()));
    }

    void NetworkMenu::drawRetainedContext(
            const Client::NetworkRuntimeSnapshot &snap, Int32 width, Int32 height) const {
        renderer.setViewMatrix(Matrix::IDENTITY);
        if (snap.canonical && snap.canonical->round
            && (snap.canonical->phase == Network::Replication::Phase::ActiveRound
                || snap.canonical->phase == Network::Replication::Phase::RoundSummary)) {
            drawMatch(snap, width, height, false, "Last confirmed state", false);
            return;
        }
        if (snap.canonical && snap.canonical->phase == Network::Replication::Phase::FinalSummary) {
            drawSummary(snap);
            return;
        }
        drawMenuCanvas(width, height);
        if (!snap.canonical) {
            drawPanel(24, 24, 802, 544, "LAST CONFIRMED NETWORK CONTEXT");
            renderer.setViewMatrix(Matrix::IDENTITY);
            return;
        }
        const auto &state = *snap.canonical;
        if (state.phase == Network::Replication::Phase::FinalSummary) {
            drawPanel(24, 24, 802, 544, "MATCH SUMMARY • LAST CONFIRMED");
            drawSummary(snap);
        } else {
            drawPanel(24, 24, 802, 544, std::string(lobbyTitle(snap.host)) + " • LAST CONFIRMED");
            drawLobby(snap);
        }
        renderer.setViewMatrix(Matrix::IDENTITY);
    }

    void NetworkMenu::drawActiveScore(const Network::Replication::CanonicalState &state) const {
        // Active-play Tab is informational; validated active snapshots never
        // carry a retained result. Keep its existing empty result presentation.
        constexpr int Top = 450, Bottom = 62;
        drawPanel(32, Bottom, 786, Top - Bottom, "AUTHORITATIVE SCORE • SESSION ONLY");
        drawText(50, Top - 42, "State: In progress");
        drawText(50, Top - 62, "Match outcome: " + outcomeHeading(state.score.winner));
        if (state.round) drawText(50, Top - 80, "Last completed round " + std::to_string(state.completedRounds)
                                          + ": " + outcomeHeading(state.round->outcome));
        renderer.quadXY(Vector(42, Top - 122), Vector(766, 42), Color(170));
        renderer.quadXY(Vector(42, Top - 100), Vector(766, 18), Color(0, 0, 200));
        drawText(50, Top - 98, "RESULT", Color::WHITE);
        drawField(42, Bottom + 30, 766, Top - 122 - Bottom - 30);
        const std::string position = "Columns 0–0/0 • Rows 0–0/0";
        drawText(330 - static_cast<Int32>(utf8Length(position)) * 4, Bottom + 8, position);
    }

    void NetworkMenu::drawConfirmation() const {
        renderer.setViewMatrix(Matrix::IDENTITY);
        const auto width = service.getVideo().getScreen().getClientWidth();
        const auto height = service.getVideo().getScreen().getClientHeight();
        const Int32 panelWidth = std::min<Int32>(640, width - 32);
        const Int32 panelHeight = std::min<Int32>(260, height - 32);
        const Int32 left = (width - panelWidth) / 2, bottom = (height - panelHeight) / 2;
        const Int32 buttonWidth = std::min<Int32>(230, (panelWidth - 80) / 2);
        const auto snapshot = runtime.snapshot();
        const auto journey = snapshot.journey;
        const std::string prompt = confirmation == Confirmation::End ? "End session for everyone?" : "Leave session?";
        const std::string consequence = confirmation == Confirmation::End
                ? snapshot.publicSession && journey == Client::NetworkJourney::Reconnecting
                    ? "Reconnect will stop. The session ends when the service receives the request or the reconnect time expires."
                    : std::string()
                : journey == Client::NetworkJourney::Reconnecting
                  ? "Your reserved players will be removed now and reconnect will stop."
                : journey == Client::NetworkJourney::Match
                  ? "Your players will be removed immediately and the match will continue without reconnect."
                   : "Your players will be removed and you will return to the main menu.";
        drawPanel(left, bottom, panelWidth, panelHeight, prompt);
        drawWrappedText(left + 30, bottom + panelHeight - 86, consequence,
                        static_cast<std::size_t>((panelWidth - 60) / 8), 4);
        for (int index = 0; index < 2; ++index) {
            const Int32 x = index == 0 ? left + 36 : left + panelWidth - 36 - buttonWidth;
            const std::string caption = index == 1 ? "Cancel"
                    : confirmation == Confirmation::End ? "End session" : "Leave session";
            drawButton(x, bottom + 32, buttonWidth, 40, caption, focus == index, true, true);
        }
    }

    void NetworkMenu::render() const {
#ifdef D6_MACOS_PLATFORM
        service.getVideo().resetDrawableViewport();
#endif
        const auto width = service.getVideo().getScreen().getClientWidth();
        const auto height = service.getVideo().getScreen().getClientHeight();
        auto snap = runtime.snapshot();
        if (departure != Confirmation::None) {
            // The worker can finish between event collection and render. Keep
            // the pending panel inert until update closes the context.
            snap.journey = Client::NetworkJourney::Cancelling;
            snap.status = departure == Confirmation::End ? "Ending session…" : "Leaving session…";
        }
        renderingJourney = snap.journey;
        renderedLobbySettings = lobbySettingsView(snap);
        renderedLobbyRetryBottom = confirmation == Confirmation::None ? lobbyRetryTarget(snap) : std::nullopt;
        renderedFinalActions = finalActionView(snap);
        if (snap.journey == Client::NetworkJourney::HostEnded) {
            drawRetainedContext(snap, width, height);
            drawHostEndedPanel(snap, width, height);
            return;
        }
        if (snap.journey == Client::NetworkJourney::Reconnecting) {
            drawRetainedContext(snap, width, height);
            drawReconnectPanel(snap, width, height);
            if (confirmation != Confirmation::None) drawConfirmation();
            return;
        }
        if (snap.journey == Client::NetworkJourney::Match && snap.canonical) {
            drawMatch(snap, width, height); return;
        }
        if (snap.journey == Client::NetworkJourney::Summary && snap.canonical) {
            drawSummary(snap);
            if (confirmation != Confirmation::None) drawConfirmation();
            return;
        }
        if (snap.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Entry) {
            if (renderMainMenu) renderMainMenu();
            else if (renderMenuBackground) renderMenuBackground();
            const Float32 scale = canvasScale(width, height);
            const Int32 tx = (width - Int32(CanvasWidth * scale)) / 2;
            const Int32 ty = (height - Int32(CanvasHeight * scale)) / 2;
            renderer.setViewMatrix(Matrix::translate(Float32(tx), Float32(ty), 0) * Matrix::scale(scale, scale, 1));
            drawPanel(235, 245, 380, 210, "NETWORK PLAY");
            drawAction(381, "Host", focus == 0, entryRuntimeAvailable);
            drawAction(336, "Join", focus == 1, entryRuntimeAvailable);
            drawAction(291, "Back", focus == 2);
            if (!entryRuntimeAvailable) drawText(317, 263, "Network runtime unavailable");
            renderer.setViewMatrix(Matrix::IDENTITY);
            return;
        }
        drawMenuCanvas(width, height);
        if (snap.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Browser) {
            drawBrowser();
            renderer.setViewMatrix(Matrix::IDENTITY);
            return;
        }
        std::string title = "NETWORK PLAY";
        if (snap.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Host) title = "HOST NETWORK SESSION";
        else if (snap.journey == Client::NetworkJourney::Inactive && setupScreen == SetupScreen::Join) title = "JOIN NETWORK SESSION";
        else if (snap.journey == Client::NetworkJourney::Starting
                 && !snap.host && setupScreen == SetupScreen::Join) title = "JOIN NETWORK SESSION";
        else if (snap.journey == Client::NetworkJourney::Lobby) title = lobbyTitle(snap.host);
        else if (snap.journey == Client::NetworkJourney::Summary) title = "MATCH SUMMARY";
        else if (snap.journey == Client::NetworkJourney::Reconnecting) title = "RECONNECTING";
        else if (snap.journey == Client::NetworkJourney::Failure)
            title = (snap.publicSession ? publicSessionEnded(snap) : snap.host) ? "SESSION ENDED" : "CONNECTION FAILED";
        else if (snap.journey == Client::NetworkJourney::HostEnded && snap.canonical
                 && snap.canonical->phase == Network::Replication::Phase::FinalSummary) title = "MATCH SUMMARY";
        else if (snap.journey == Client::NetworkJourney::HostEnded) title = "HOST ENDED SESSION";
        drawPanel(24, 24, 802, 544, title);

        if (snap.journey == Client::NetworkJourney::Inactive) {
            const int fields = setupFields();
            const bool host = setupScreen == SetupScreen::Host;
            if (host) {
                const bool nameFocused = editingSessionName() && !hostAddressSelectorOpen;
                const bool portFocused = focus == 0 && !hostAddressSelectorOpen;
                constexpr Int32 textY = EndpointFirstBottom + 4;
                drawText(50, textY, "Name:");
                drawField(EndpointLeft, EndpointFirstBottom, HostNameWidth, EndpointHeight, nameFocused);
                const auto columns = static_cast<std::size_t>((HostNameWidth - 8) / font.getCharWidth());
                const auto length = utf8Length(sessionName);
                const auto name = nameFocused
                    ? (length < columns ? sessionName : "…" + utf8Slice(sessionName, length - (columns - 2), columns - 2)) + "_"
                    : utf8Clipped(sessionName, columns);
                drawText(EndpointLeft + 4, textY, name);
                drawText(532, textY, "Port:");
                drawField(HostPortLeft, EndpointFirstBottom, HostPortWidth, EndpointHeight, portFocused);
                drawText(HostPortLeft + 4, textY, port + (portFocused ? " <" : ""));
                if (portFocused && hostPortRejected) drawText(668, textY, "Use 1–5 digits.");
            } else if (boundSelection()) drawText(50, 524, boundDedicated()
                ? "Dedicated service • Selected from browser" : "Player-hosted session • Selected from browser");
            else drawClippedText(50, 524, browserSelection
                ? "Selected session: " + browserSelection->endpoint.host + ":" + std::to_string(browserSelection->endpoint.port)
                : "Direct connection", 94);
            for (int field = host ? 1 : 0; field < PasswordFocus; ++field) {
                const auto bottom = field == 0 ? EndpointFirstBottom : EndpointSecondBottom;
                if (boundSelection())
                    drawButton(EndpointLeft, bottom, EndpointWidth, EndpointHeight, "", false, false);
                else drawField(EndpointLeft, bottom, EndpointWidth, EndpointHeight,
                               focus == field && !(host && hostAddressSelectorOpen));
            }
            Int32 y = EndpointFirstBottom + 4;
            if (setupScreen == SetupScreen::Join) {
                drawText(50, y, boundSelection() ? "Address (locked):" : "Address:");
                const auto value = address + (focus == 0 && !boundSelection() ? "_" : "");
                drawText(228, y, focus == 0 && utf8Length(value) > 72 ? utf8Slice(value, utf8Length(value) - 72, 72) : utf8Clipped(value, 72));
                y -= EndpointPitch;
                drawText(50, y, boundSelection() ? "Port (locked):" : "Port:");
                drawText(228, y, port + (focus == 1 && !boundSelection() ? " <" : ""));
            } else {
                y = EndpointSecondBottom + 4;
                drawText(50, y, "Interface:");
                drawClippedText(228, y, listeningSummary(), 64);
                drawText(786, y, "v");
            }
            drawText(50, PasswordBottom + 4, "Password:");
            if (host && !hostPasswordEditorOpen) {
                drawButton(EndpointLeft, PasswordBottom, EndpointWidth, EndpointHeight, "Configure", focus == PasswordFocus);
            } else {
                const auto width = host ? HostPasswordEditorWidth : EndpointWidth;
                drawField(EndpointLeft, PasswordBottom, width, EndpointHeight, focus == PasswordFocus);
                const auto visible = static_cast<std::size_t>(host ? (width - 8) / font.getCharWidth() : 72);
                auto mask = std::string(utf8Length(password), '*') + (focus == PasswordFocus ? "_" : "");
                if (mask.size() > visible) mask.erase(0, mask.size() - visible);
                drawText(EndpointLeft + 4, PasswordBottom + 4, mask);
                if (host)
                    drawButton(HostPasswordRemoveLeft, PasswordBottom, HostPasswordRemoveWidth, EndpointHeight,
                               "Remove", focus == HostPasswordRemoveFocus);
                else drawText(50, 410, browserSelection && browserSelection->passwordRequired
                              ? "Password required" : "Password optional");
            }
            if (boundDedicated()) {
                const auto context = boundContextLines();
                for (std::size_t line = 0; line < context.size(); ++line)
                    drawText(50, 382 - static_cast<Int32>(line) * 20, context[line]);
            }
            const int panelBottom = setupPanelBottom();
            const int panelHeight = (boundDedicated() ? setupFirstRow() + 40 : 404) - panelBottom;
            constexpr int playerPanelLeft = 426, playerPanelWidth = 398;
            drawPanel(46, panelBottom, 358, panelHeight, "PERSONS");
            drawPanel(playerPanelLeft, panelBottom, playerPanelWidth, panelHeight, "LOCAL PLAYERS AND CONTROLS");
            const auto localCount = "Local players: " + std::to_string(localPlayers.size());
            // The popup ends inside the roster panel, so it would leave part of the count visible.
            if (host && !hostAddressSelectorOpen) {
                const int countWidth = font.getTextWidth(localCount, font.getCharHeight());
                drawText(playerPanelLeft + playerPanelWidth - 6 - countWidth,
                         panelBottom + panelHeight - 18, localCount, Color::WHITE);
            }
            drawField(48, panelBottom + 4, 354, panelHeight - 26);
            drawField(428, panelBottom + 4, 394, panelHeight - 26);
            const std::size_t firstPerson = static_cast<std::size_t>(setupPersonsScroll);
            y = setupFirstRow();
            for (std::size_t index = firstPerson; index < availablePersons.size() && index < firstPerson + setupVisibleRows(); ++index, y -= 18) {
                const bool selected = std::any_of(localPlayers.begin(), localPlayers.end(), [&](const auto &p) { return p.name == availablePersons[index]; });
                const bool focused = focus == fields + static_cast<int>(index);
                if (focused) renderer.quadXY(Vector(50, y - 1), Vector(350, 18), Color(0, 0, 200));
                drawClippedText(54, y, (focus == fields + static_cast<int>(index) ? "> " : "  ") + availablePersons[index]
                                        + (selected ? " • Selected" : " • Add"), 42, focused ? Color::WHITE : Color::BLACK);
                drawFocusKeyline(50, y - 1, 350, 18, focus == fields + static_cast<int>(index));
            }
            y = setupFirstRow(); const int playerBase = fields + static_cast<int>(availablePersons.size());
            const std::size_t firstPlayer = static_cast<std::size_t>(setupPlayersScroll);
            for (std::size_t index = firstPlayer; index < localPlayers.size() && index < firstPlayer + setupVisibleRows(); ++index, y -= 22) {
                drawField(430, y - 2, 290, 18, focus == playerBase + static_cast<int>(index) * 2);
                drawClippedText(434, y, (focus == playerBase + static_cast<int>(index) * 2 ? "> " : "  ")
                                       + localPlayers[index].name + " • "
                                       + (localPlayers[index].controls ? localPlayers[index].controls->getDescription() : "No control"), 35);
                drawButton(724, y - 2, 96, 18, "Remove", focus == playerBase + static_cast<int>(index) * 2 + 1);
            }
            std::string reason; const bool valid = setupValid(reason);
            if (!host) drawText(50, panelBottom - 20, localCount + " • Lobby 1–15 • Match 1–15");
            if (boundSelection() && !boundDedicated())
                drawText(470, 182, "Session: " + browserSelection->sessionId);
            if (setupScreen == SetupScreen::Join)
                drawText(50, 160, browserSelection && browserSelection->phase == "first-round"
                ? "Round 1 in progress. You will play immediately if admitted."
                : browserSelection && setupScreen == SetupScreen::Join && browserSelection->phase == "started"
                    ? "Match in progress. Your players join next round if admitted."
                : browserSelection && setupScreen == SetupScreen::Join && browserSelection->phase == "final-round"
                    ? "Final round in progress. You may not play in this match if admitted."
                 : setupScreen == SetupScreen::Join && !browserSelection && password.empty()
                    && (!browserSelection || !browserSelection->passwordRequired)
                ? "Endpoint-only first contact does not authenticate host identity."
                 : "Listing does not guarantee reachability. Direct play remains available.");
            const auto feedbackY = panelBottom - 64;
            if (host && sessionNameRejected) {
                drawText(50, feedbackY + 18, "Session name is too long or contains unsupported characters.");
                if (!reason.empty()) {
                    drawText(50, feedbackY, reason);
                    drawText(50, feedbackY + 36, passwordFeedback);
                } else drawText(50, feedbackY, passwordFeedback);
            } else drawText(50, feedbackY, passwordFeedback.empty() ? reason : passwordFeedback);
            if (browserSelection && setupScreen == SetupScreen::Join)
                drawText(50, 118, !browserSelection->passwordRequired && password.empty()
                    ? "Endpoint-only first contact does not authenticate host identity."
                    : "The host confirms availability when you connect.");
            const int footer = playerBase + static_cast<int>(localPlayers.size()) * 2;
            const auto &bounds = host ? HostSetupFooter : JoinSetupFooter;
            drawButton(bounds.primaryX, bounds.primaryY, 300, 32,
                       host ? "Start session" : "Connect", focus == footer, valid);
            drawButton(bounds.backX, bounds.backY, 300, 32, "Back", focus == footer + 1);
            if (host && hostAddressSelectorOpen) {
                drawPanel(EndpointLeft, InterfacePopupBottom, EndpointWidth,
                          EndpointSecondBottom - InterfacePopupBottom, "LISTENING INTERFACE");
                const auto checkbox = [&](Int32 bottom, const std::string &label, bool checked, bool selected, bool enabled) {
                    drawButton(InterfaceRowLeft + 4, bottom + 4, 16, 16, checked ? "x" : "", false, enabled);
                    if (enabled && checked) drawBevel(InterfaceRowLeft + 4, bottom + 4, 16, 16, true);
                    drawClippedText(InterfaceRowLeft + 30, bottom + 4, label, 66);
                    drawFocusKeyline(InterfaceRowLeft, bottom, InterfaceRowWidth, InterfaceRowHeight, selected);
                };
                checkbox(InterfaceModeBottom, "Listen on all", listening.all, hostAddressHighlight == 0, true);
                drawField(InterfaceRowLeft - 2, InterfaceListBottom, InterfaceRowWidth + 4, InterfaceListHeight);
                const std::size_t visible = std::min(InterfaceVisibleRows, hostAddresses.size());
                const std::size_t maximumFirst = hostAddresses.size() > visible ? hostAddresses.size() - visible : 0;
                const std::size_t first = std::min(hostAddressScroll, maximumFirst);
                for (std::size_t row = 0; row < visible; ++row) {
                    const std::size_t index = first + row;
                    const bool unavailable = listening.available && !listening.eligible(hostAddresses[index]);
                    checkbox(interfaceOptionBottom(row),
                             listeningAddressLabel(hostAddresses[index]) + (unavailable ? " • Unavailable" : ""),
                             listening.all || listening.contains(hostAddresses[index]), index + 1 == hostAddressHighlight, !listening.all);
                }
                if (!listening.available)
                    drawText(InterfaceRowLeft, visible ? InterfaceRetainedFeedbackY : InterfaceEmptyFeedbackY,
                             "Individual addresses could not be listed.");
                drawButton(InterfaceCloseLeft, InterfaceCloseBottom, InterfaceCloseWidth, InterfaceCloseHeight,
                           "Close", hostAddressHighlight == hostAddresses.size() + 1);
            }
        } else if (snap.journey == Client::NetworkJourney::Starting || snap.journey == Client::NetworkJourney::Cancelling) {
            if (snap.journey == Client::NetworkJourney::Starting
                && !snap.host && setupScreen == SetupScreen::Join) {
                drawClippedText(50, 516, "Hostname or address: " + snap.endpoint.host, 68);
                drawText(650, 516, "Port: " + std::to_string(snap.endpoint.port));
                drawPanel(48, 156, 764, 330, "LOCAL PLAYERS " + std::to_string(localPlayers.size()) + " • LOCKED / READ-ONLY");
                drawField(52, 158, 756, 276);
                renderer.quadXY(Vector(52, 436), Vector(756, 20), Color(170));
                drawText(56, 438, "Slot  Person");
                drawText(430, 438, "Control");
                Int32 playerY = 414;
                for (std::size_t index = 0; index < localPlayers.size() && index < 15; ++index, playerY -= 18) {
                    drawText(56, playerY, std::to_string(index + 1));
                    drawClippedText(94, playerY, localPlayers[index].name, 38);
                    drawClippedText(430, playerY, localPlayers[index].controls
                            ? localPlayers[index].controls->getDescription() : "No control", 46);
                }
                drawWrappedText(50, 136, snap.status, 94, 2);
                drawText(50, 94, "Connection deadline: 10 seconds total");
                drawAction(38, "Cancel", true);
            } else {
                drawPanel(246, 376, 358, 100, "SESSION STATUS");
                drawText(300, 430, snap.status);
                if (snap.journey == Client::NetworkJourney::Starting) {
                    drawText(270, 400, "Startup can take up to 10 seconds."); drawAction(300, "Cancel", true);
                }
            }
        } else if (snap.canonical && snap.journey == Client::NetworkJourney::Lobby) {
            drawLobby(snap);
        } else if (snap.canonical && snap.journey == Client::NetworkJourney::Summary) {
            drawSummary(snap);
        } else if (snap.journey == Client::NetworkJourney::Failure) {
            drawWrappedText(130, 470, snap.failure.empty() ? "Connection could not be completed." : snap.failure,
                            72, 3);
            if ((!snap.host || snap.publicSession) && !snap.canonical && snap.localParticipantId == 0
                && snap.retryBlockReason != Client::NetworkRetryBlockReason::TerminalReconnect
                && snap.retryBlockReason != Client::NetworkRetryBlockReason::EndedSession) drawClippedText(130, 404,
                    "Endpoint: " + snap.endpoint.host + ':' + std::to_string(snap.endpoint.port), 72);
            if (!snap.host && !snap.publicSession && !boundDedicated() && !publicSecurityFailure(snap)) drawWrappedText(130, 374,
                    "Check that the host session is running and the endpoint is correct.", 72, 2);
            std::string retryReason;
            const bool canRetry = retryEligible(snap, retryReason);
            int selected = 0;
            if (!publicSecurityFailure(snap) && !snap.selectedSessionChanged)
                drawButton(54, 270, 220, 34, canRetry ? "Retry" : "Retry unavailable", canRetry && focus == selected++, canRetry);
            drawButton(315, 270, 220, 34, "Edit setup", !snap.selectedSessionChanged && focus == selected, !snap.selectedSessionChanged);
            if (!snap.selectedSessionChanged) ++selected;
            drawButton(576, 270, 220, 34, joinFromBrowser ? "Return to browser" : "Return to main menu", focus == selected);
            if (!canRetry && !publicSecurityFailure(snap) && !snap.selectedSessionChanged) drawWrappedText(54, 238, retryReason, 92, 4);
        }
        if (confirmation != Confirmation::None && snap.journey != Client::NetworkJourney::Failure) drawConfirmation();
        renderer.setViewMatrix(Matrix::IDENTITY);
    }
}
