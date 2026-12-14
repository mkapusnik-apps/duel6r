#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <list>
#include <limits>
#include <unordered_map>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <spawn.h>
#include <sys/wait.h>
#include <signal.h>
#include <cerrno>
#endif

#include "tests/TestHarness.h"
#include "tests/AppearanceFixtures.h"
#include "source/client/HostServiceSupervisor.h"
#include "source/server/HeadlessServer.h"
#include "source/DataException.h"
#include "source/IoException.h"
#include "source/json/JsonException.h"
#define private public
#include "source/Font.h"
#undef private
#include "source/input/PlayerControls.h"
#include "source/network/HostCompositionProtocol.h"
#include "source/network/NetworkResponsiveness.h"
#include "source/network/PlayerInputProtocol.h"
#include "source/network/Protocol.h"
#include "source/network/SessionLifecycle.h"
#include "source/network/StateReplication.h"
#include "source/network/StateReplicationProtocol.h"

// This test-only access exposes queued application commands and snapshots without
// adding a production diagnostic API solely for QA.
#define private public
#include "source/client/NetworkSessionRuntime.h"
#include "source/Application.h"
#include "source/WorldRenderer.h"
#include "source/CanonicalWorldPresenter.h"
#include "source/NetworkMenu.h"
#include "source/Menu.h"
#undef private
#include "tests/RecordingRenderer.h"
#include "source/ArenaPresentation.h"
#include "source/NetworkRoundSummary.h"
#include "source/RoundSummaryCounter.h"
#include "source/ArenaScene.h"
#include "tests/CanonicalMotionTrace.h"
#include "tests/SecondJumpObservation.h"
#ifdef D6R_TEST_OBSERVE_PLAYER_INPUT
#include "tests/ObservedPlayerInput.h"
#endif
#include "source/server/AuthoritativeMatchSerialization.h"
#if defined(__linux__) && defined(D6R_DEDICATED_SERVICE)
#include "source/server/CanonicalMatchRuntime.h"
#include "source/server/DedicatedService.h"
#endif
#include "source/math/Camera.h"
#include "source/gamemodes/DeathMatch.h"
#include "source/gamemodes/Predator.h"
#include "source/gamemodes/TeamDeathMatch.h"
#include <cmath>
#include <tuple>
#include "source/json/JsonParser.h"

namespace {
    using namespace Duel6;

    Network::Replication::CanonicalState canonical(std::uint64_t sessionId,
                                                     Network::Replication::Phase phase) {
        Network::Replication::CanonicalState state;
        state.sessionId = sessionId;
        state.phase = phase;
        return state;
    }

    Client::NetworkLocalPlayer player(std::string name) {
        Client::NetworkLocalPlayer value;
        value.name = std::move(name);
        return value;
    }

#ifndef _WIN32
    // Use the existing production adapter factory without changing HeadlessServer's
    // access declarations or bypassing its real secure transport/reconnect path.
    struct AdmissionDependenciesMember {
        using Type = Server::AdmissionRuntimeDependencies Server::HeadlessServer::*;
        friend Type admissionDependenciesMember(AdmissionDependenciesMember);
    };
    template<typename Tag, typename Tag::Type Member>
    struct AdmissionMemberAccess {
        friend typename Tag::Type admissionDependenciesMember(Tag) { return Member; }
    };
    template struct AdmissionMemberAccess<AdmissionDependenciesMember, &Server::HeadlessServer::runtimeDependencies>;

    struct OwnedEditLoss {
        std::atomic<bool> armed{false}, enqueued{false}, release{false}, discarded{false};
        std::atomic<unsigned> clients{0};
        std::mutex mutex;
        std::vector<Network::Lifecycle::ParticipantActionKind> acceptedActions;
    };

    class LostOwnedEditConnection final : public Server::AdmissionRuntimeConnection {
    public:
        LostOwnedEditConnection(std::shared_ptr<Server::AdmissionRuntimeConnection> connection,
                                std::shared_ptr<OwnedEditLoss> loss)
            : connection(std::move(connection)), loss(std::move(loss)) {}
        Network::SendResult send(std::vector<std::uint8_t> payload) override {
            const auto message = Network::HostComposition::deserialize(payload);
            if (message && message->kind == Network::HostComposition::Kind::UpdateOwnedPersons
                && loss->armed.exchange(false)) {
                // Accepted into this connection's test transport queue, but never
                // forwarded to the actual service. Release only after the UI has
                // queued a readiness action based on this uncommitted selection.
                queuedEdit = std::move(payload);
                loss->enqueued = true;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                while (!loss->release && std::chrono::steady_clock::now() < deadline)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                return Network::SendResult::Accepted;
            }
            const auto action = Network::Lifecycle::deserializeParticipantAction(payload);
            const auto result = connection->send(std::move(payload));
            if (result == Network::SendResult::Accepted && action) {
                std::lock_guard<std::mutex> lock(loss->mutex);
                loss->acceptedActions.push_back(action->kind);
            }
            return result;
        }
        Network::SendResult sendSensitive(std::vector<std::uint8_t> payload) override {
            return connection->sendSensitive(std::move(payload));
        }
        Network::AdmissionAcceptanceEnqueueResult enqueueAdmissionAcceptance(
                std::vector<std::uint8_t> payload, Network::AdmissionAttemptGate &attempt,
                const std::function<bool()> &cancelled, const Network::Trust::Clock &now,
                Network::TransportTimePoint deadline) override {
            return connection->enqueueAdmissionAcceptance(std::move(payload), attempt, cancelled, now, deadline);
        }
        bool receive(Network::TransportFrame &frame) override {
            if (!queuedEdit.empty()) {
                // HeadlessServer has returned from send and acknowledged enqueue
                // by now. Drop that queue and close only this owned connection.
                queuedEdit.clear();
                connection->requestClose();
                loss->discarded = true;
            }
            return connection->receive(frame);
        }
        Network::ClientState state() const override { return connection->state(); }
        Network::TransportTimePoint acceptedAt() const override { return connection->acceptedAt(); }
        Network::TransportTimePoint terminalAt() const override { return connection->terminalAt(); }
        bool permitAdmissionAcceptance() override { return connection->permitAdmissionAcceptance(); }
        void revokeAdmissionAcceptance() override { connection->revokeAdmissionAcceptance(); }
        void markAdmissionSucceeded() override { connection->markAdmissionSucceeded(); }
        void requestClose() override { connection->requestClose(); }
    private:
        std::shared_ptr<Server::AdmissionRuntimeConnection> connection;
        std::shared_ptr<OwnedEditLoss> loss;
        std::vector<std::uint8_t> queuedEdit;
    };

    class LostOwnedEditClient final : public Server::AdmissionRuntimeClient {
    public:
        LostOwnedEditClient(std::unique_ptr<Server::AdmissionRuntimeClient> client,
                            std::shared_ptr<OwnedEditLoss> loss)
            : client(std::move(client)), loss(std::move(loss)) { ++this->loss->clients; }
        bool start(const Network::Endpoint &endpoint) override { return client->start(endpoint); }
        bool waitForConnected(std::chrono::milliseconds timeout) override { return client->waitForConnected(timeout); }
        Network::ClientState state() const override { return client->state(); }
        Network::TransportFailure failure() const override { return client->failure(); }
        std::shared_ptr<Server::AdmissionRuntimeConnection> connection() const override {
            if (!wrapped && client->connection())
                wrapped = std::make_shared<LostOwnedEditConnection>(client->connection(), loss);
            return wrapped;
        }
        void cancel() override { client->cancel(); }
        void close() override { client->close(); }
    private:
        std::unique_ptr<Server::AdmissionRuntimeClient> client;
        std::shared_ptr<OwnedEditLoss> loss;
        mutable std::shared_ptr<Server::AdmissionRuntimeConnection> wrapped;
    };

    std::uint16_t unusedLoopbackPort() {
        const int descriptor = ::socket(AF_INET, SOCK_STREAM, 0);
        D6R_REQUIRE(descriptor >= 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        D6R_REQUIRE(::bind(descriptor, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) == 0);
        socklen_t size = sizeof(address);
        D6R_REQUIRE(::getsockname(descriptor, reinterpret_cast<sockaddr *>(&address), &size) == 0);
        const auto port = ntohs(address.sin_port);
        ::close(descriptor);
        D6R_REQUIRE(port != 0);
        return port;
    }

    template<typename Predicate>
    bool pumpRuntimes(Client::NetworkSessionRuntime &host,
                      Client::NetworkSessionRuntime &first,
                      Client::NetworkSessionRuntime &second,
                      std::chrono::milliseconds timeout,
                      Predicate predicate) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        do {
            host.update(); first.update(); second.update();
            if (predicate()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while (std::chrono::steady_clock::now() < deadline);
        host.update(); first.update(); second.update();
        return predicate();
    }

    bool sixPlayerLobby(const Client::NetworkRuntimeSnapshot &snapshot) {
        return snapshot.journey == Client::NetworkJourney::Lobby && snapshot.canonical
               && snapshot.canonical->phase == Network::Replication::Phase::Lobby
               && snapshot.canonical->participants.size() == 3
               && snapshot.canonical->players.size() == 6;
    }

    bool participantReady(const Client::NetworkRuntimeSnapshot &snapshot,
                          Network::Replication::Identity participantId) {
        if (!snapshot.canonical) return false;
        const auto found = std::find_if(snapshot.canonical->participants.begin(),
                snapshot.canonical->participants.end(), [participantId](const auto &participant) {
                    return participant.participantId == participantId;
                });
        return found != snapshot.canonical->participants.end() && found->ready;
    }

    bool everyParticipantReady(const Client::NetworkRuntimeSnapshot &snapshot, bool ready) {
        return snapshot.canonical && std::all_of(snapshot.canonical->participants.begin(),
                snapshot.canonical->participants.end(), [ready](const auto &participant) {
                    return participant.ready == ready;
                });
    }

    std::vector<std::uint8_t> canonicalFingerprint(const Client::NetworkRuntimeSnapshot &snapshot) {
        D6R_REQUIRE(snapshot.canonical.has_value());
        return Network::Replication::serializeReplicationSnapshot(
                {1, *snapshot.canonical, snapshot.canonical->phaseTime});
    }

    std::string lobbyConfigurationFingerprint(const Client::NetworkRuntimeSnapshot &snapshot) {
        D6R_REQUIRE(snapshot.canonical.has_value());
        const auto &state = *snapshot.canonical;
        std::ostringstream result;
        result << state.settings.mode << ':' << unsigned(state.settings.teamCount)
               << ':' << state.settings.friendlyFire << ':' << state.settings.levelPlan
               << ':' << state.settings.fixedLevel << ':' << unsigned(state.settings.roundLimit)
               << ':' << state.settings.assistance << ':' << state.settings.quickLiquid
               << ':' << state.settings.burnableTrees << ';';
        auto participants = state.participants;
        std::sort(participants.begin(), participants.end(), [](const auto &left, const auto &right) {
            return left.participantId < right.participantId;
        });
        for (const auto &participant: participants) {
            result << 'p' << participant.participantId << ':' << participant.host << ':'
                   << unsigned(participant.connection) << ':' << participant.ready << '[';
            for (const auto id: participant.ownedPlayerIds) result << id << ',';
            result << "];";
        }
        auto players = state.players;
        std::sort(players.begin(), players.end(), [](const auto &left, const auto &right) {
            return left.playerId < right.playerId;
        });
        for (const auto &slot: players)
            result << 's' << slot.playerId << ':' << slot.ownerParticipantId << ':'
                   << unsigned(slot.rosterPosition) << ':' << slot.displayName << ';';
        result << "totals[";
        for (const auto total: state.score.teamTotals) result << total << ',';
        result << "];ranking[";
        for (const auto team: state.score.teamRanking) result << unsigned(team) << ',';
        result << ']';
        return result.str();
    }

    class ScopedLevelVariant final {
    public:
        explicit ScopedLevelVariant(const std::string &sourceLevel)
                : prior(std::filesystem::current_path()),
                  root(std::filesystem::temp_directory_path()
                       / ("duel6r-background-test-" + std::to_string(::getpid()))) {
            std::filesystem::remove_all(root);
            std::filesystem::create_directories(root / "levels");
            const auto resourceRoot = std::filesystem::path(sourceLevel).parent_path().parent_path();
            std::filesystem::create_directory_symlink(resourceRoot / "sound", root / "sound");
            std::ifstream input(sourceLevel);
            original.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
            D6R_REQUIRE(!original.empty());
            write("");
            std::filesystem::current_path(root);
        }

        ~ScopedLevelVariant() {
            std::filesystem::current_path(prior);
            std::filesystem::remove_all(root);
        }

        void write(const std::string &background) const {
            std::string value = original;
            if (!background.empty()) {
                const auto opening = value.find('{');
                D6R_REQUIRE(opening != std::string::npos);
                value.insert(opening + 1, "\n  \"background\" : \"" + background + "\",");
            }
            std::ofstream output(root / "levels/duel_01.json", std::ios::trunc);
            output << value;
            D6R_REQUIRE(output.good());
        }

    private:
        std::filesystem::path prior;
        std::filesystem::path root;
        std::string original;
    };
#endif
}

D6R_TEST_CASE("issue-38 guest participant commands preserve order and reconnect Leave preempts queued work") {
    Client::NetworkSessionRuntime runtime;
    runtime.current.localParticipantId = 17;
    runtime.current.canonical = canonical(91, Network::Replication::Phase::Lobby);

    runtime.setReady(true);
    runtime.localConfigurationChanged();
    runtime.setReady(false);
    D6R_REQUIRE_EQ(3u, runtime.pendingGuestCommands.size());

    const std::vector<Network::Lifecycle::ParticipantActionKind> expected{
            Network::Lifecycle::ParticipantActionKind::Ready,
            Network::Lifecycle::ParticipantActionKind::ConfigurationChanged,
            Network::Lifecycle::ParticipantActionKind::NotReady};
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const auto action = Network::Lifecycle::deserializeParticipantAction(
                runtime.pendingGuestCommands[index]);
        D6R_REQUIRE(action.has_value());
        D6R_REQUIRE_EQ(91u, action->sessionId);
        D6R_REQUIRE_EQ(17u, action->participantId);
        D6R_REQUIRE(action->kind == expected[index]);
    }

    runtime.current.journey = Client::NetworkJourney::Reconnecting;
    D6R_REQUIRE(runtime.leave());
    D6R_REQUIRE_EQ(1u, runtime.pendingGuestCommands.size());
    const auto leave = Network::Lifecycle::deserializeParticipantAction(
            runtime.pendingGuestCommands.front());
    D6R_REQUIRE(leave.has_value());
    D6R_REQUIRE(leave->kind == Network::Lifecycle::ParticipantActionKind::Leave);
    D6R_REQUIRE(runtime.current.journey == Client::NetworkJourney::Cancelling);
    D6R_REQUIRE_EQ(std::string("Leaving session…"), runtime.current.status);
}

D6R_TEST_CASE("Runtime rejects stale departures without replacing a terminal outcome") {
    using Journey = Client::NetworkJourney;
    for (int role : {0, 1, 2}) for (auto terminal : {Journey::Failure, Journey::HostEnded}) {
        Client::NetworkSessionRuntime runtime;
        const bool host = role != 0;
        runtime.current.host = host;
        runtime.current.publicSession = role == 2;
        runtime.current.localParticipantId = 17;
        runtime.current.canonical = canonical(91, Network::Replication::Phase::Lobby);
        runtime.current.journey = Journey::Lobby;
        if (role == 1) runtime.supervisor = std::make_unique<Client::HostServiceSupervisor>();
        const auto visible = runtime.snapshot();
        D6R_REQUIRE(visible.journey == Journey::Lobby);
        // The confirmation saw Lobby, then the service/worker finished before dispatch.
        runtime.current.journey = terminal;
        const std::string failure = terminal == Journey::Failure ? "The session cannot be restored." : "";
        runtime.current.failure = failure;
        D6R_REQUIRE(!(host ? runtime.endSession() : runtime.leave()));
        D6R_REQUIRE(runtime.snapshot().journey == terminal);
        D6R_REQUIRE_EQ(failure, runtime.snapshot().failure);
        D6R_REQUIRE(!runtime.pendingHostEnd && runtime.pendingGuestCommands.empty());
    }
}

D6R_TEST_CASE("Reconnect expiry after taking Leave completes the accepted local departure") {
    using Journey = Client::NetworkJourney;
    namespace L = Network::Lifecycle;
    for (bool leaveFirst : {true, false}) {
        Client::NetworkSessionRuntime runtime;
        runtime.current.localParticipantId = 17;
        runtime.current.canonical = canonical(91, Network::Replication::Phase::Lobby);
        L::GuestSessionRecovery recovery(91, 17, 1, true);
        L::ReconnectGrant grant{91, 17, 1, {}};
        grant.credential.bytes.fill(1);
        D6R_REQUIRE(recovery.acceptGrant(grant));
        const auto start = L::TimePoint{};
        D6R_REQUIRE(recovery.transportClosed(start, true));
        runtime.observeGuestRecovery(recovery.journey(), recovery.positiveSecondsRemaining(start), recovery.failureCopy());
        D6R_REQUIRE(runtime.snapshot().journey == Journey::Reconnecting);
        if (leaveFirst) {
            D6R_REQUIRE(runtime.leave());
            D6R_REQUIRE_EQ(1u, runtime.pendingGuestCommands.size());
            // Mirror the production worker's queue acknowledgement before its
            // next clock sample; an empty queue cannot mean no Leave was accepted.
            runtime.pendingGuestCommands.pop_front();
        }
        recovery.update(start + std::chrono::seconds(30));
        D6R_REQUIRE(recovery.journey() == L::GuestJourney::ConnectionFailure && !recovery.retry());
        runtime.observeGuestRecovery(recovery.journey(), std::nullopt, recovery.failureCopy());
        D6R_REQUIRE(runtime.snapshot().journey == (leaveFirst ? Journey::Cancelling : Journey::Failure));
        D6R_REQUIRE(!runtime.leave());
        runtime.finishGuestRun(2, std::string(recovery.failureCopy()));
        const auto result = runtime.snapshot();
        D6R_REQUIRE(result.journey == (leaveFirst ? Journey::Inactive : Journey::Failure));
        D6R_REQUIRE_EQ(leaveFirst ? std::string() : std::string(L::ReconnectExpiredCopy), result.failure);
        D6R_REQUIRE(!runtime.departureRequestedDuringReconnect);
    }
}

D6R_TEST_CASE("issue-38 admitted local slot count is immutable while valid same-count rebinding remains editable") {
    Client::NetworkSessionRuntime runtime;
    runtime.players = {player("Alpha"), player("Beta")};
    runtime.sampledActions = {1, 2};

    runtime.rebindLocalPlayers({player("Only one")});
    D6R_REQUIRE_EQ(2u, runtime.players.size());
    D6R_REQUIRE_EQ(std::string("Alpha"), runtime.players[0].name);

    runtime.rebindLocalPlayers({player("Gamma"), player(std::string("bad\nname"))});
    D6R_REQUIRE_EQ(std::string("Alpha"), runtime.players[0].name);
    D6R_REQUIRE_EQ(std::string("Beta"), runtime.players[1].name);

    runtime.rebindLocalPlayers({player("Gamma"), player("Delta")});
    D6R_REQUIRE_EQ(2u, runtime.players.size());
    D6R_REQUIRE_EQ(std::string("Gamma"), runtime.players[0].name);
    D6R_REQUIRE_EQ(std::string("Delta"), runtime.players[1].name);
    D6R_REQUIRE_EQ(2u, runtime.sampledActions.size());
    D6R_REQUIRE_EQ(0u, runtime.sampledActions[0]);
    D6R_REQUIRE_EQ(0u, runtime.sampledActions[1]);
}

D6R_TEST_CASE("issue-38 canonical phase mapping and presenter event retention are deterministic and bounded") {
    Client::NetworkSessionRuntime runtime;
    runtime.current.host = true;
    runtime.current.journey = Client::NetworkJourney::Starting;

    const std::vector<std::pair<Network::Replication::Phase, Client::NetworkJourney>> phases{
            {Network::Replication::Phase::Lobby, Client::NetworkJourney::Lobby},
            {Network::Replication::Phase::ActiveRound, Client::NetworkJourney::Match},
            {Network::Replication::Phase::RoundSummary, Client::NetworkJourney::Match},
            {Network::Replication::Phase::FinalSummary, Client::NetworkJourney::Summary},
            {Network::Replication::Phase::Ended, Client::NetworkJourney::HostEnded}};
    for (const auto &[phase, journey]: phases) {
        auto state = canonical(91, phase);
        state.hostParticipantId = 7;
        runtime.applyCanonical(state);
        const auto snapshot = runtime.snapshot();
        D6R_REQUIRE(snapshot.journey == journey);
        D6R_REQUIRE_EQ(7u, snapshot.localParticipantId);
        D6R_REQUIRE_EQ(std::string("Connected"), snapshot.status);
    }

    std::vector<Network::Replication::PresentationEvent> events;
    for (std::size_t index = 0; index < Network::Replication::MaxReplicatedEvents + 3; ++index) {
        Network::Replication::PresentationEvent event;
        event.eventId = index + 1;
        events.push_back(event);
    }
    runtime.applyCanonical(canonical(91, Network::Replication::Phase::Lobby), {}, {}, events);
    const auto snapshot = runtime.snapshot();
    D6R_REQUIRE_EQ(Network::Replication::MaxReplicatedEvents, snapshot.presentationEvents.size());
    D6R_REQUIRE_EQ(4u, snapshot.presentationEvents.front().eventId);
}

D6R_TEST_CASE("issue-38 host retry categories distinguish cleanup restart invalid setup and ended session") {
    Client::NetworkSessionRuntime runtime;

    Client::HostServiceSnapshot observed;
    observed.state = Client::HostServiceState::Stopping;
    observed.stopReason = Client::HostServiceStopReason::StartupFailure;
    runtime.observeHostLifecycle(observed);
    D6R_REQUIRE(runtime.current.journey == Client::NetworkJourney::Failure);
    D6R_REQUIRE(runtime.current.retryBlockReason == Client::NetworkRetryBlockReason::CleanupInProgress);
    D6R_REQUIRE(!runtime.current.retryAllowed);

    observed = {};
    observed.state = Client::HostServiceState::StartupFailed;
    observed.outcome = Client::HostServiceOutcome::HostManifestInvalid;
    runtime.observeHostLifecycle(observed);
    D6R_REQUIRE(runtime.current.retryBlockReason == Client::NetworkRetryBlockReason::RestartRequired);

    observed.outcome = Client::HostServiceOutcome::PortUnavailable;
    runtime.observeHostLifecycle(observed);
    D6R_REQUIRE(runtime.current.retryBlockReason == Client::NetworkRetryBlockReason::InvalidSetup);

    observed = {};
    observed.state = Client::HostServiceState::SessionFailed;
    observed.outcome = Client::HostServiceOutcome::StoppedUnexpectedly;
    runtime.observeHostLifecycle(observed);
    D6R_REQUIRE(runtime.current.retryBlockReason == Client::NetworkRetryBlockReason::EndedSession);
    D6R_REQUIRE_EQ(std::string("Hosted session stopped unexpectedly."), runtime.current.failure);
}

D6R_TEST_CASE("issue-38 host composition framing is deterministic for every UI action and setup boundary") {
    Network::HostComposition::Setup setup;
    for (unsigned index = 0; index < Network::MaxNetworkPlayers; ++index)
        setup.localPlayerNames.push_back(std::string(63, 'A' + index) + char('a' + index));
    setup.localPlayerAppearances.resize(setup.localPlayerNames.size());
    setup.fixedLevel = std::string(60, 'a') + '/' + std::string(59, 'b') + '/'
                       + std::string(59, 'c') + '/' + std::string(59, 'd');
    D6R_REQUIRE_EQ(240u, setup.fixedLevel.size());

    const auto encodedSetup = Network::HostComposition::serializeSetup(setup);
    const auto decodedSetup = Network::HostComposition::deserialize(encodedSetup);
    D6R_REQUIRE(decodedSetup.has_value());
    D6R_REQUIRE(decodedSetup->kind == Network::HostComposition::Kind::Setup);
    D6R_REQUIRE(decodedSetup->setup.has_value());
    D6R_REQUIRE_EQ(Network::MaxNetworkPlayers, decodedSetup->setup->localPlayerNames.size());
    D6R_REQUIRE_EQ(setup.fixedLevel, decodedSetup->setup->fixedLevel);
    D6R_REQUIRE_EQ(encodedSetup, Network::HostComposition::serializeSetup(*decodedSetup->setup));

    const std::vector<Network::HostComposition::Kind> actions{
            Network::HostComposition::Kind::StartMatch,
            Network::HostComposition::Kind::ReturnToLobby,
            Network::HostComposition::Kind::AdvanceRound,
            Network::HostComposition::Kind::ConfigurationChanged,
            Network::HostComposition::Kind::Ready,
            Network::HostComposition::Kind::NotReady};
    for (const auto kind: actions) {
        const auto payload = Network::HostComposition::serializeAction(kind);
        D6R_REQUIRE_EQ(8u, payload.size());
        const auto decoded = Network::HostComposition::deserialize(payload);
        D6R_REQUIRE(decoded.has_value());
        D6R_REQUIRE(decoded->kind == kind);
        auto trailing = payload;
        trailing.push_back(0);
        D6R_REQUIRE(!Network::HostComposition::deserialize(trailing).has_value());
    }

    auto unknown = Network::HostComposition::serializeAction(Network::HostComposition::Kind::NotReady);
    unknown[6] = 0;
    unknown[7] = 14;
    D6R_REQUIRE(!Network::HostComposition::deserialize(unknown).has_value());
}

D6R_TEST_CASE("NET-DIR browser retains failed results but never grants stale eligibility") {
    using Clock = std::chrono::steady_clock;
    Client::DirectoryBrowser browser;
    D6R_REQUIRE(browser.stale());
    Client::DirectoryListing row;
    row.id = std::string(32, 'a'); row.sessionId = std::string(32, 'b');
    row.endpoint = {"127.0.0.1", 25000}; row.mode = "predator"; row.phase = "first-round";
    row.players = 2; row.capacity = 15; row.passwordRequired = true;
    row.expiresAt = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count() + 60000;
    browser.page = {true, {row}, {}};
    browser.requested = browser.received = Clock::now();
    D6R_REQUIRE(!browser.stale() && row.joinable());
    auto full = row; full.players = full.capacity; D6R_REQUIRE(!full.joinable());
    auto closed = row; closed.phase = "closed"; D6R_REQUIRE(!closed.joinable());
    auto expired = row; expired.expiresAt = 0; D6R_REQUIRE(!expired.joinable());
    browser.received -= std::chrono::seconds(30);
    D6R_REQUIRE(browser.stale());
    browser.received = Clock::now();
    std::promise<Client::DirectoryPage> response;
    browser.pending = response.get_future();
    D6R_REQUIRE(browser.loading());
    response.set_value({}); browser.update();
    D6R_REQUIRE(browser.stale() && !browser.loading());
    D6R_REQUIRE_EQ(std::size_t(1), browser.result().listings.size());
    D6R_REQUIRE_EQ(row.id, browser.result().listings[0].id);
}

D6R_TEST_CASE("NET-DIR response decoder bounds nesting pages cursors and numeric fields") {
    const std::string row = "{\"id\":\"" + std::string(32, 'a') + "\",\"sessionId\":\"" + std::string(32, 'b')
        + "\",\"address\":\"127.0.0.1\",\"port\":25000,\"mode\":\"predator\",\"phase\":\"closed\","
          "\"players\":2,\"capacity\":15,\"passwordRequired\":true,\"revision\":1,\"expiresAt\":2000000000000}";
    const std::string valid = "{\"listings\":[" + row + "],\"nextCursor\":null}";
    D6R_REQUIRE(Client::decodeDirectoryPage(valid).available);
    D6R_REQUIRE(!Client::decodeDirectoryPage(valid + "{}").available);
    D6R_REQUIRE(!Client::decodeDirectoryPage(std::string(20000, '[') + std::string(20000, ']')).available);
    D6R_REQUIRE(!Client::decodeDirectoryPage(std::string(65537, ' ')).available);
    std::string fractional = valid;
    fractional.replace(fractional.find("\"players\":2"), std::string("\"players\":2").size(), "\"players\":2.5");
    D6R_REQUIRE(!Client::decodeDirectoryPage(fractional).available);
    std::string tooMany = "{\"listings\":[";
    for (int index = 0; index < 26; ++index) tooMany += (index == 0 ? "" : ",") + row;
    tooMany += "],\"nextCursor\":null}";
    D6R_REQUIRE(!Client::decodeDirectoryPage(tooMany).available);
    D6R_REQUIRE(!Client::decodeDirectoryPage("{\"listings\":[],\"nextCursor\":\"../bad\"}").available);
}

D6R_TEST_CASE("NET-DIR mixed decoder requires classification and capability-scoped cursors") {
    const std::string row = "{\"id\":\"" + std::string(32, 'a') + "\",\"sessionId\":\"" + Client::directorySessionId(42)
        + "\",\"address\":\"arena.example.test\",\"port\":26660,\"mode\":\"deathmatch\",\"phase\":\"idle\","
          "\"players\":0,\"capacity\":15,\"passwordRequired\":false,\"hosting\":\"dedicated\","
          "\"protection\":\"none\",\"admission\":\"open\",\"revision\":1,\"expiresAt\":2000000000000}";
    const std::string page = "{\"contract\":\"mixed-v2\",\"listings\":[" + row + "],\"nextCursor\":null}";
    const auto decoded = Client::decodeDirectoryPage(page, {}, true);
    D6R_REQUIRE(decoded.available && decoded.listings.front().dedicated());
    D6R_REQUIRE(decoded.listings.front().joinable());
    D6R_REQUIRE(!Client::decodeDirectoryPage(page).available);
    for (const auto &change: {std::pair{std::string("dedicated"), std::string("unknown")},
            std::pair{std::string("none"), std::string("invite")},
            std::pair{std::string("none"), std::string("password")},
            std::pair{std::string("\"mode\":\"deathmatch\""), std::string("\"mode\":\"unknown\"")},
            std::pair{std::string("\"mode\":\"deathmatch\","), std::string{}},
            std::pair{std::string("arena.example.test"), std::string("127.0.0.1")},
            std::pair{std::string("\"players\":0"), std::string("\"players\":1")},
            std::pair{std::string("\"admission\":\"open\""), std::string("\"admission\":\"closed\"")}}) {
        auto invalid = page; invalid.replace(invalid.find(change.first), change.first.size(), change.second);
        D6R_REQUIRE(!Client::decodeDirectoryPage(invalid, {}, true).available);
    }
    D6R_REQUIRE(!Client::decodeDirectoryPage(page, "123-" + std::string(32, 'a'), true).available);
    D6R_REQUIRE(Client::decodeDirectoryPage(page, "m2_123-" + std::string(32, 'a'), true).available);
    auto missing = page; missing.erase(missing.find("\"contract\""), std::string("\"contract\":\"mixed-v2\",").size());
    D6R_REQUIRE(!Client::decodeDirectoryPage(missing, {}, true).available);
}

D6R_TEST_CASE("NET-DIR mixed decoder keeps a bounded literal roster independent of metadata") {
    const std::string core = "{\"id\":\"" + std::string(32, 'a') + "\",\"sessionId\":\"" + Client::directorySessionId(42)
        + "\",\"address\":\"arena.example.test\",\"port\":26660,\"mode\":\"deathmatch\",\"phase\":\"closed\","
          "\"players\":15,\"capacity\":15,\"passwordRequired\":true,\"hosting\":\"dedicated\","
          "\"protection\":\"password\",\"admission\":\"closed\",\"revision\":1,\"expiresAt\":2000000000000";
    const auto decode = [&](const std::string &extra) {
        return Client::decodeDirectoryPage("{\"contract\":\"mixed-v2\",\"listings\":[" + core + extra + "}],\"nextCursor\":null}", {}, true);
    };
    const auto page = decode(",\"connectedPlayers\":[\"IlzDqQ\",\"IlzDqQ\"]");
    D6R_REQUIRE(page.available && page.listings.front().connectedPlayers);
    D6R_REQUIRE(*page.listings.front().connectedPlayers == (std::vector<std::string>{u8"\"\\é", u8"\"\\é"}));
    const auto empty = decode(",\"connectedPlayers\":[]");
    D6R_REQUIRE(empty.available && empty.listings.front().connectedPlayers && empty.listings.front().connectedPlayers->empty());
    for (const auto *value: {"null", "{}", "[\"QQ\",\"YR\"]", "[\"QQ\",\"4oCu\"]", "[\"QQ\",\"wK8\"]", "[\"QQ\",\"AA\"]",
                            "[\"QQ\",42]", "[\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\",\"QQ\"]"}) {
        const auto invalid = decode(std::string(",\"connectedPlayers\":") + value);
        D6R_REQUIRE(invalid.available && !invalid.listings.front().connectedPlayers);
        D6R_REQUIRE_EQ(std::string("closed"), invalid.listings.front().admissionState());
    }
    const auto old = decode("");
    D6R_REQUIRE(old.available && !old.listings.front().connectedPlayers);

    auto neighbor = core;
    neighbor.replace(neighbor.find(std::string(32, 'a')), 32, std::string(32, 'b'));
    const auto mixedBody = [&](const std::string &first, const std::string &optional) {
        return "{\"contract\":\"mixed-v2\",\"listings\":[{\"connectedPlayers\":" + optional + ','
            + first.substr(1) + "}," + neighbor + R"(,"connected\u0050layers":["\u0051Q"]}],"nextCursor":null})";
    };
    const auto mixed = [&](const std::string &body) { return Client::decodeDirectoryPage(body, {}, true); };
    const auto assertMetadataAndNeighbor = [&](const std::string &body) {
        const auto isolated = mixed(body);
        D6R_REQUIRE(isolated.available && isolated.listings.size() == 2);
        D6R_REQUIRE(!isolated.listings[0].connectedPlayers && isolated.listings[0].passwordRequired);
        D6R_REQUIRE_EQ(15u, isolated.listings[0].players);
        D6R_REQUIRE_EQ(std::string(32, 'a'), isolated.listings[0].id);
        D6R_REQUIRE_EQ(std::string(32, 'b'), isolated.listings[1].id);
        D6R_REQUIRE(isolated.listings[1].connectedPlayers
                    && *isolated.listings[1].connectedPlayers == std::vector<std::string>{"A"});
    };
    // Every valid JSON type is consumed as one optional value, without asking
    // the legacy core parser to interpret its contents.
    for (const auto *optional: {"null", "true", "false", "-2.5E+200", "1e9999", R"("a\"b\uD83D\uDE00")",
            R"({"label":"\u00e9","sample":[-0.25e-3,null,{"field\"":"nested\\quote"}]})",
            R"(["QQ","\uD83D\uDE00"])", R"(["QQ",1E+2])", R"(["QQ",{"value":false}])",
            R"(["QQ",["nested"]])", "[[[[[null]]]]]"}) {
        assertMetadataAndNeighbor(mixedBody(core, optional));
    }
    assertMetadataAndNeighbor(mixedBody(core, "[\"QQ\",\"" + std::string(87, 'Q') + "\"]"));
    auto badCore = core;
    badCore.replace(badCore.find("deathmatch"), std::string("deathmatch").size(), "unknown");
    D6R_REQUIRE(!mixed(mixedBody(badCore, "1E+2")).available);
    badCore = core;
    badCore.replace(badCore.find("26660"), 5, "\"26660\"");
    D6R_REQUIRE(!mixed(mixedBody(badCore, R"(["QQ",1E+2])")).available);
    for (const auto *optional: {"1E+", "[0,]", R"("\u00q0")", "[[[[[[null]]]]]]"})
        D6R_REQUIRE(!mixed(mixedBody(core, optional)).available);
    const auto boundary = mixedBody(core, "\"\"");
    const auto longOptional = '"' + std::string(65536 - boundary.size(), 'Q') + '"';
    const auto boundedPage = mixedBody(core, longOptional);
    D6R_REQUIRE_EQ(std::size_t(65536), boundedPage.size());
    assertMetadataAndNeighbor(boundedPage);
    D6R_REQUIRE(!mixed(boundedPage + ' ').available);
}

D6R_TEST_CASE("NET-DIR optional name decoding preserves endpoint eligibility and ignores dedicated names") {
    const std::string core = "{\"id\":\"" + std::string(32, 'a') + "\",\"sessionId\":\"" + Client::directorySessionId(42)
        + "\",\"address\":\"192.0.2.1\",\"port\":26660,\"mode\":\"deathmatch\",\"phase\":\"lobby\","
          "\"players\":1,\"capacity\":15,\"passwordRequired\":false,\"protection\":\"none\","
          "\"admission\":\"open\",\"revision\":1,\"expiresAt\":2000000000000,\"hosting\":";
    const auto decode = [&](const std::string &kind, const std::string &extra, const std::string &row) {
        return Client::decodeDirectoryPage("{\"contract\":\"mixed-v2\",\"listings\":[" + row + '"' + kind + '"' + extra
                                          + "}],\"nextCursor\":null}", {}, true);
    };
    const auto named = decode("player-hosted", R"(,"sessionName":"ICJcw6kg","connectedPlayers":["QQ"])", core);
    D6R_REQUIRE(named.available && named.listings.front().sessionName && named.listings.front().joinable());
    D6R_REQUIRE_EQ(std::string(u8" \"\\é "), *named.listings.front().sessionName);
    D6R_REQUIRE(named.listings.front().connectedPlayers == std::vector<std::string>{"A"});
    for (const std::string extra: {"", R"(,"sessionName":"wqDjgIA")", R"(,"sessionName":"4oCu")",
                                  R"(,"sessionName":"wK8")", R"(,"sessionName":"YR")",
                                  R"(,"sessionName":{"wrong":"\"","nested":[null,1E+200]})"}) {
        const auto page = decode("player-hosted", extra, core);
        D6R_REQUIRE(page.available && page.listings.front().joinable() && !page.listings.front().sessionName);
        D6R_REQUIRE_EQ(std::string("192.0.2.1"), page.listings.front().endpoint.host);
        D6R_REQUIRE_EQ(26660u, page.listings.front().endpoint.port);
    }
    const auto dedicated = decode("dedicated", R"(,"sessionName":"QQ")", core);
    D6R_REQUIRE(dedicated.available && dedicated.listings.front().joinable() && !dedicated.listings.front().sessionName);
    auto invalidCore = core;
    invalidCore.replace(invalidCore.find("26660"), 5, "0");
    D6R_REQUIRE(!decode("player-hosted", R"(,"sessionName":"QQ")", invalidCore).available);

    auto other = core;
    other.replace(other.find(std::string(32, 'a')), 32, std::string(32, 'b'));
    other.replace(other.find("192.0.2.1"), 9, "192.0.2.2");
    const auto twoRows = [&](const std::string &key, const std::string &value) {
        return Client::decodeDirectoryPage("{\"contract\":\"mixed-v2\",\"listings\":[" + core
            + "\"player-hosted\",\"" + key + "\":" + value + "}," + other
            + R"("player-hosted","sessionName":"QQ"}],"nextCursor":null})", {}, true);
    };
    const std::string deepObject = "{\"outer\":" + std::string(512, '[') + R"({"key":"\""},1e+2,[true,null,{}])"
        + std::string(512, ']') + ",\"last\":false}";
    const auto ignored = twoRows("sessionName", deepObject);
    D6R_REQUIRE(ignored.available && ignored.listings.size() == 2 && !ignored.listings[0].sessionName);
    D6R_REQUIRE(ignored.listings[0].joinable() && ignored.listings[1].joinable());
    D6R_REQUIRE_EQ(std::string("192.0.2.2"), ignored.listings[1].endpoint.host);
    D6R_REQUIRE(ignored.listings[1].sessionName == "A");
    D6R_REQUIRE(!twoRows("sessionName", deepObject.substr(0, deepObject.size() - 1) + ",}").available);
    D6R_REQUIRE(!twoRows("coreExtra", deepObject).available);
}

D6R_TEST_CASE("NET-DIR browser retains roster order for connected waiting and dead slots only") {
    using namespace Network::Replication;
    CanonicalState state;
    state.participants = {{1, true, ConnectionState::Connected, false, {11, 12, 13}},
                          {2, false, ConnectionState::Reconnecting, false, {21}}};
    const auto player = [](Identity id, Identity owner, unsigned order, LifeState life, const char *name) {
        PlayerState value;
        value.playerId = id; value.ownerParticipantId = owner; value.rosterPosition = static_cast<std::uint8_t>(order);
        value.lifeState = life; value.displayName = name;
        return value;
    };
    state.players = {player(21, 2, 1, LifeState::Alive, "Reserved"), player(11, 1, 3, LifeState::Dead, "Same"),
        player(12, 1, 2, LifeState::Waiting, "Same"), player(13, 1, 4, LifeState::Departed, "Departed"),
        player(99, 1, 0, LifeState::Alive, "Not owned")};
    const auto read = [&](unsigned count) { return Client::directoryConnectedPlayers(state, count); };
    D6R_REQUIRE(read(4) && *read(4) == (std::vector<std::string>{"Same", "Same"}));
    state.participants[1].connection = ConnectionState::Connected;
    state.players[2].displayName = "Renamed";
    D6R_REQUIRE(read(4) && *read(4) == (std::vector<std::string>{"Reserved", "Renamed", "Same"}));
    D6R_REQUIRE(!read(2));
    state.players[2].displayName = std::string("Invalid\n");
    D6R_REQUIRE(!read(4));
    state.participants.clear();
    D6R_REQUIRE(read(4) && read(4)->empty());
}

#ifndef _WIN32
D6R_TEST_CASE("NET-DIR reviewed menu dispatch renders browser states and preserves navigation focus") {
    char name[] = "duel6r-browser-render-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot;
        std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recording = std::make_unique<Test::RecordingRenderer>();
    auto &recorder = *recording; video.renderer = std::move(recording);
    Font font(recorder); font.load("data/font.ttf", application.console);
    auto &original = *application.service;
    AppService service(font, original.getConsole(), original.getTextureManager(), video,
        original.getInput(), original.getControlsManager(), original.getSound(), original.getScriptManager());
    NetworkMenu menu(service, application.gameResources, {}, [] {});
    const auto texts = [&] {
        recorder.draws.clear(); menu.render();
        std::string result;
        for (const auto &draw: recorder.draws) {
            const auto found = std::find_if(font.fontCache.entryList.begin(), font.fontCache.entryList.end(),
                [&](const auto &entry) { return entry.texture == draw.material.getTexture(); });
            if (found != font.fontCache.entryList.end()) result += found->text + "\n";
        }
        const auto origin = recorder.getViewMatrix() * Vector(0, 0);
        D6R_REQUIRE_EQ(0.0f, origin.x); D6R_REQUIRE_EQ(0.0f, origin.y);
        return result;
    };
    auto entry = texts();
    D6R_REQUIRE(entry.find("Host") < entry.find("Join"));
    D6R_REQUIRE(entry.find("Join") < entry.find("Back"));
    D6R_REQUIRE(entry.find("Browse sessions") == std::string::npos);
    D6R_REQUIRE(entry.find("Direct connect") == std::string::npos);
    menu.focus = 1; menu.activate();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    D6R_REQUIRE_EQ(3, menu.focus);
    std::promise<Client::DirectoryPage> response;
    menu.browser.pending = response.get_future();
    D6R_REQUIRE(texts().find("Loading sessions...") != std::string::npos);
    D6R_REQUIRE(!menu.browserFocusEnabled(2));
    response.set_value({true, {}, {}}); menu.browser.update();
    D6R_REQUIRE(texts().find("No active sessions listed") != std::string::npos);
    Client::DirectoryListing row;
    row.id = std::string(32, 'a'); row.sessionId = std::string(32, 'b');
    row.endpoint = {"127.0.0.1", 25000}; row.phase = "first-round"; row.mode = "predator";
    row.players = 2; row.capacity = 15; row.passwordRequired = true;
    row.expiresAt = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count() + 60000;
    menu.browser.page = {true, {row}, {}}; menu.selectedListing = row.id;
    auto results = texts();
    D6R_REQUIRE(results.find("BROWSE SESSIONS") != std::string::npos);
    D6R_REQUIRE(results.find("Same-machine endpoint") != std::string::npos);
    menu.focus = 1; menu.activate();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join);
    D6R_REQUIRE_EQ(2, menu.focus);
    menu.runtime.current.journey = Client::NetworkJourney::Failure;
    menu.runtime.current.failure = "Connection not authorized.";
    menu.update(0);
    std::string reason;
    D6R_REQUIRE_EQ(menu.retryEligible(menu.runtime.current, reason) ? 1 : 0, menu.focus);
    auto controls = PlayerControls::keyboardControls("K1: Arrows", application.input,
        SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    menu.localPlayers = {{"Guest", controls.get(), "K1: Arrows"}};
    const auto originalAddress = menu.address, originalPort = menu.port;
    menu.render();
    menu.activate(); D6R_REQUIRE_EQ(2, menu.focus);
    menu.update(0); // The normal next frame must not overwrite the edit destination.
    D6R_REQUIRE_EQ(2, menu.focus);
    menu.textInputEvent(TextInputEvent("corrected-password"));
    menu.update(0);
    D6R_REQUIRE_EQ(std::string("corrected-password"), menu.password);
    D6R_REQUIRE_EQ(originalAddress, menu.address); D6R_REQUIRE_EQ(originalPort, menu.port);
    D6R_REQUIRE_EQ(std::size_t(1), menu.localPlayers.size());
    D6R_REQUIRE_EQ(std::string("Guest"), menu.localPlayers.front().name);
    D6R_REQUIRE(menu.localPlayers.front().controls == controls.get());
    D6R_REQUIRE(menu.browserSelection && menu.browserSelection->id == row.id);
    D6R_REQUIRE(texts().find("Password required") != std::string::npos);
    menu.back(); menu.browser.page.available = false;
    D6R_REQUIRE(texts().find("Directory unavailable") != std::string::npos);
    menu.focus = 3; menu.activate();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join);
    D6R_REQUIRE(!menu.browserSelection);
}

D6R_TEST_CASE("UX-NET native frames preserve scaled press activation fields selection and modal protection") {
    char name[] = "duel6r-network-style-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot; std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recording = std::make_unique<Test::RecordingRenderer>();
    auto &recorder = *recording; video.renderer = std::move(recording);
    Font font(recorder); font.load("data/font.ttf", application.console);
    auto &original = *application.service;
    AppService service(font, original.getConsole(), original.getTextureManager(), video,
        original.getInput(), original.getControlsManager(), original.getSound(), original.getScriptManager());
    NetworkMenu menu(service, application.gameResources, {}, [] {});
    const auto clear = [&] {
        recorder.quads.clear(); recorder.draws.clear(); recorder.frames.clear(); recorder.lines.clear();
    };
    const auto fill = [&](int x, int y, int w, int h, Color color) {
        return std::any_of(recorder.quads.begin(), recorder.quads.end(), [&](const auto &q) {
            return q.material.getTexture() == Texture{} && q.material.getColor() == color
                && q.vertices[0].x == x && q.vertices[0].y == y
                && q.vertices[2].x == x + w && q.vertices[2].y == y + h;
        });
    };
    const auto textPosition = [&](const std::string &text) {
        for (const auto &q: recorder.quads) {
            const auto found = std::find_if(font.fontCache.entryList.begin(), font.fontCache.entryList.end(),
                [&](const auto &entry) { return entry.texture == q.material.getTexture() && entry.text == text; });
            if (found != font.fontCache.entryList.end()) return q.vertices[0];
        }
        Test::fail("caption rendered", __FILE__, __LINE__, text); return Vector();
    };
    const auto click = [&](int x, int y, bool pressed) {
        const auto &s = video.getScreen();
        const float scale = std::min(1.35f, std::min(float(s.getClientWidth()) / 850, float(s.getClientHeight()) / 700));
        const int tx = (s.getClientWidth() - int(850 * scale)) / 2;
        const int ty = (s.getClientHeight() - int(700 * scale)) / 2;
        menu.mouseButtonEvent(MouseButtonEvent(tx + int(x * scale), ty + int(y * scale),
            SysEvent::MouseButton::LEFT, pressed ? SysEvent::ButtonState::PRESSED : SysEvent::ButtonState::RELEASED, false));
    };
    // Recording geometry checks cover the floor, modern minimum and scale cap;
    // these are not raster screenshots or physical-display claims.
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1920, 1080}}) {
        video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        menu.runtime.current = {}; menu.setupScreen = NetworkMenu::SetupScreen::Entry; menu.focus = 0;
        menu.pointerHeld = false;
        clear(); menu.render();
        D6R_REQUIRE(fill(237, 435, 376, 18, Color(0, 0, 200)));
        for (int i = 0; i < 3; ++i) D6R_REQUIRE(fill(275, 381 - i * 45, 300, 32, Color(192)));
        D6R_REQUIRE(!recorder.lines.empty());
        D6R_REQUIRE(recorder.lines.front().color == Color(235));
        click(274, 392, true); // Immediately outside the displayed control.
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Entry);
        click(425, 392, false); // Release alone never activates.
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Entry);
        click(425, 392, true);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host); // On press, not release.
        clear(); menu.render();
        D6R_REQUIRE(fill(224, 494, 292, 24, Color::WHITE));
        D6R_REQUIRE(fill(584, 494, 72, 24, Color::WHITE));
        D6R_REQUIRE(fill(224, 462, 586, 24, Color::WHITE));
        D6R_REQUIRE(fill(224, 430, 586, 24, Color(192)));
        textPosition("Configure");
        D6R_REQUIRE(fill(48, 162, 354, 220, Color::WHITE));
        D6R_REQUIRE(fill(428, 162, 394, 220, Color::WHITE));
        click(223, 440, true); D6R_REQUIRE_EQ(0, menu.focus);
        click(225, 440, true); D6R_REQUIRE_EQ(2, menu.focus);
        menu.textInputEvent(TextInputEvent("disposable"));
        clear(); menu.render();
        D6R_REQUIRE(fill(224, 430, 474, 24, Color::WHITE));
        D6R_REQUIRE(fill(706, 430, 104, 24, Color(192)));
        textPosition("Remove");
        textPosition("**********_");
        D6R_REQUIRE(fill(117, 38, 300, 32, Color(192))); // Disabled Start still has a surface and boundary.
        D6R_REQUIRE(std::any_of(recorder.frames.begin(), recorder.frames.end(), [](const auto &frame) {
            return frame.position.x == 117 && frame.position.y == 38 && frame.width == 1;
        }));
        menu.clearPassword();
    }
    menu.pointerHeld = false; menu.focus = 0;
    clear(); menu.drawButton(100, 100, 160, 32, "Action", true);
    const auto normal = textPosition("Action");
    application.input.setPressed(SDLK_RETURN, true);
    clear(); menu.drawButton(100, 100, 160, 32, "Action", true);
    const auto pressed = textPosition("Action");
    D6R_REQUIRE_EQ(normal.x + 1, pressed.x); D6R_REQUIRE_EQ(normal.y - 1, pressed.y);
    D6R_REQUIRE(recorder.lines.front().color == Color::BLACK);
    application.input.setPressed(SDLK_RETURN, false);
    menu.setupScreen = NetworkMenu::SetupScreen::Browser;
    Client::DirectoryListing row;
    row.id = std::string(32, 'a'); row.sessionId = std::string(32, 'b'); row.endpoint = {"127.0.0.1", 26660};
    row.phase = "lobby"; row.mode = "deathmatch"; row.players = 1; row.capacity = 15;
    row.expiresAt = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count() + 60000;
    menu.browser.page = {true, {row}, {}}; menu.browser.received = std::chrono::steady_clock::now();
    menu.selectedListing = row.id; menu.focus = 0;
    clear(); menu.render();
    D6R_REQUIRE(fill(34, 466, 782, 22, Color(0, 0, 200)));
    D6R_REQUIRE(fill(32, 490, 786, 20, Color(170)));
    D6R_REQUIRE(std::any_of(recorder.frames.begin(), recorder.frames.end(), [](const auto &f) {
        return f.position.x == 32 && f.position.y == 464 && f.width == 2;
    }));
    menu.browser.received -= std::chrono::seconds(31);
    click(100, 40, true); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    menu.runtime.current.journey = Client::NetworkJourney::Match;
    menu.runtime.current.canonical = canonical(91, Network::Replication::Phase::ActiveRound);
    menu.showConfirmation(NetworkMenu::Confirmation::Leave);
    application.input.setPressed(SDLK_RETURN, true);
    clear(); menu.drawConfirmation();
    D6R_REQUIRE(!menu.confirmationInputArmed);
    menu.keyEvent(KeyPressEvent(SDLK_RETURN, SysEvent::ButtonState::PRESSED, 0));
    D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::Leave);
    D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
    application.input.setPressed(SDLK_RETURN, false);
    menu.back(); D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::None);
    D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
}

D6R_TEST_CASE("UX-NET round result wraps complete outcomes above countdown and keeps ranking scroll reachable") {
    char name[] = "duel6r-round-style-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot; std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recording = std::make_unique<Test::RecordingRenderer>();
    auto &recorder = *recording; video.renderer = std::move(recording);
    Font font(recorder); font.load("data/font.ttf", application.console);
    auto &original = *application.service;
    AppService service(font, original.getConsole(), original.getTextureManager(), video,
        original.getInput(), original.getControlsManager(), original.getSound(), original.getScriptManager());
    NetworkMenu menu(service, application.gameResources, {}, [] {});
    auto state = canonical(91, Network::Replication::Phase::RoundSummary);
    state.players.clear(); state.score.ranking.clear(); state.score.winner = {};
    state.settings.roundLimit = 3; state.currentRoundNumber = 1;
    state.completedRounds = 0; state.roundEndCountdown = 240;
    for (unsigned i = 0; i < 15; ++i) {
        Network::Replication::PlayerState player{};
        player.playerId = i + 1; player.displayName = std::string(63, char('A' + i)) + char('a' + i);
        state.players.push_back(player); state.score.ranking.push_back(player.playerId);
        state.score.players.push_back({player.playerId});
        if (i < 14) state.score.winner.winnerPlayerIds.push_back(player.playerId);
    }
    menu.runtime.current.journey = Client::NetworkJourney::Match;
    menu.runtime.current.canonical = state;
    video.screen = ScreenParameters(1280, 720, 24, 24, 0, false);
    const auto expectedRows = NetworkRoundSummary::rows(state);
    std::string completeOutcome = "Round outcome: ";
    for (unsigned i = 0; i < 14; ++i) {
        if (i) completeOutcome += ", ";
        completeOutcome += state.players[i].displayName;
    }
    const int statusRows = static_cast<int>(menu.matchStatus(menu.runtime.snapshot(), 1280).rows.size());
    const auto layout = NetworkRoundSummary::layout(expectedRows, completeOutcome, 1280, 720, 0, statusRows);
    std::set<std::string> rankings;
    for (int step = 0; step < 20; ++step) {
        recorder.quads.clear(); menu.drawRoundSummary(menu.runtime.snapshot(), 1280, 720, statusRows);
        std::string outcomeText; float lowestOutcome = 720, phaseTop = 0;
        for (const auto &q: recorder.quads) {
            const auto entry = std::find_if(font.fontCache.entryList.begin(), font.fontCache.entryList.end(),
                [&](const auto &item) { return item.texture == q.material.getTexture(); });
            if (entry == font.fontCache.entryList.end()) continue;
            if (entry->text.find("Round outcome:") == 0 || entry->text.size() >= 63) {
                outcomeText += entry->text; lowestOutcome = std::min(lowestOutcome, q.vertices[0].y);
            }
            if (entry->text.find("Round frozen") == 0) phaseTop = q.vertices[2].y;
            for (unsigned i = 0; i < 15; ++i) {
                // The approved local-equivalent table has no network rank prefix.
                // Recognize each unique contained identity, not obsolete copy.
                if (entry->text != NetworkRoundSummary::rowLabel(expectedRows[i], layout.nameWidth - 5)) continue;
                rankings.insert(std::to_string(i + 1));
                D6R_REQUIRE(q.vertices[0].x >= layout.tableLeft);
                D6R_REQUIRE(q.vertices[2].x <= layout.tableLeft + layout.nameWidth);
                D6R_REQUIRE(q.vertices[0].y >= layout.positionY + 16);
                D6R_REQUIRE(q.vertices[2].y <= layout.scoreY - 32);
            }
        }
        D6R_REQUIRE(phaseTop > 0 && phaseTop < lowestOutcome);
        for (unsigned i = 0; i < 14; ++i) D6R_REQUIRE(outcomeText.find(state.players[i].displayName) != std::string::npos);
        menu.mouseWheelEvent(MouseWheelEvent(0, 0, 0, -1));
    }
    D6R_REQUIRE(menu.rankingScroll > 0);
    D6R_REQUIRE_EQ(std::size_t(15), rankings.size());
}

namespace {
    // Draw-submission/input diagnostics, not native capture or live admission evidence.
    struct ReviewMenuFixture {
        char name[32] = "network-review-tests";
        char *arguments[1] = {name};
        Application application{1, arguments};
        Video &video = application.service->getVideo();
        struct RestoreRenderer {
            std::unique_ptr<Renderer> &slot; std::unique_ptr<Renderer> original;
            ~RestoreRenderer() { slot = std::move(original); }
        } restore{video.renderer, std::move(video.renderer)};
        static Test::RecordingRenderer &install(Video &video) {
            auto renderer = std::make_unique<Test::RecordingRenderer>();
            auto &result = *renderer; video.renderer = std::move(renderer); return result;
        }
        Test::RecordingRenderer &recorder = install(video);
        Font font{recorder};
        AppService &original = *application.service;
        AppService service{font, original.getConsole(), original.getTextureManager(), video,
            original.getInput(), original.getControlsManager(), original.getSound(), original.getScriptManager()};
        NetworkMenu menu{service, application.gameResources, {}, [] {}};
        ReviewMenuFixture() {
            menu.resolveAppearance = [](const auto &) { return PlayerAppearance{}; };
            font.load("data/font.ttf", application.console);
            video.screen = ScreenParameters(850, 700, 24, 24, 0, false);
            const auto &controls = service.getControlsManager().get(0);
            menu.localPlayers = {{"Ada", &controls, controls.getDescription()}};
            menu.runtime.players = menu.localPlayers; menu.runtime.sampledActions.resize(1);
        }
        ~ReviewMenuFixture() {
            if (menu.isCurrent()) Context::pop();
        }
        void pushFreshContext() {
            if (menu.isCurrent()) Context::pop();
            Context::push(menu);
        }
        void draw() {
            recorder.frames.clear(); recorder.lines.clear(); recorder.draws.clear(); recorder.quads.clear();
            menu.render();
        }
        bool text(const std::string &value) const {
            return std::any_of(recorder.draws.begin(), recorder.draws.end(), [&](const auto &draw) {
                return std::any_of(font.fontCache.entryList.begin(), font.fontCache.entryList.end(), [&](const auto &entry) {
                    return entry.texture == draw.material.getTexture() && entry.text == value;
                });
            });
        }
        bool frame(int x, int y, int width, int height, int thickness) const {
            return std::any_of(recorder.frames.begin(), recorder.frames.end(), [&](const auto &f) {
                return f.position.x == x && f.position.y == y && f.size.x == width && f.size.y == height
                    && f.width == thickness && f.color == Color::BLACK;
            });
        }
        bool raisedBevel(int x, int y, int width, int height) const {
            const auto line = [&](Vector start, Vector end, Color color) {
                return std::any_of(recorder.lines.begin(), recorder.lines.end(), [&](const auto &value) {
                    return value.start.x == start.x && value.start.y == start.y
                        && value.end.x == end.x && value.end.y == end.y
                        && value.width == 1 && value.color == color;
                });
            };
            for (int offset = 0; offset < 2; ++offset) {
                if (!line(Vector(x + offset, y + offset), Vector(x + offset, y + height - 1), Color(235))
                    || !line(Vector(x + offset, y + height - 1 - offset),
                             Vector(x + width - 1, y + height - 1 - offset), Color(235))
                    || !line(Vector(x + width - 1 - offset, y),
                             Vector(x + width - 1 - offset, y + height - 1 - offset), Color::BLACK)
                    || !line(Vector(x + offset, y + offset), Vector(x + width - 1, y + offset), Color::BLACK))
                    return false;
            }
            return true;
        }
        void key(SDL_Keycode key) { menu.keyEvent(KeyPressEvent(key, SysEvent::ButtonState::PRESSED, 0)); }
        void click(int x, int y, bool down = true) {
            menu.mouseButtonEvent(MouseButtonEvent(x, y, SysEvent::MouseButton::LEFT,
                down ? SysEvent::ButtonState::PRESSED : SysEvent::ButtonState::RELEASED, false));
        }
        void lobby(bool host = true, bool retained = false) {
            auto state = canonical(91, Network::Replication::Phase::Lobby);
            state.hostParticipantId = 1; state.settings.mode = "Deathmatch";
            state.participants = {{1, true, Network::Replication::ConnectionState::Connected, true, {101}},
                                  {2, false, Network::Replication::ConnectionState::Connected, false, {102}}};
            for (unsigned i = 0; i < 2; ++i) {
                Network::Replication::PlayerState player;
                player.playerId = 101 + i; player.ownerParticipantId = 1 + i;
                player.rosterPosition = i; player.displayName = i ? "Lin" : "Ada";
                state.players.push_back(player);
            }
            state.result.available = retained; state.result.state = retained ? "Completed" : "";
            menu.runtime.current.host = host; menu.runtime.current.localParticipantId = host ? 1 : 2;
            menu.runtime.current.journey = Client::NetworkJourney::Lobby; menu.runtime.current.canonical = state;
            menu.lastJourney = menu.lastStableJourney = Client::NetworkJourney::Lobby;
            menu.focus = 0;
        }
    };

    const Test::RecordingRenderer::Quad &reviewTextQuad(const ReviewMenuFixture &f, const std::string &text,
                                                        int height = 0) {
        for (const auto &quad: f.recorder.quads)
            for (const auto &entry: f.font.fontCache.entryList)
                if (entry.texture == quad.material.getTexture() && entry.text == text
                        && (!height || quad.vertices[2].y - quad.vertices[0].y == height)) return quad;
        Test::fail("text quad exists", __FILE__, __LINE__, text);
        throw std::runtime_error("missing text quad");
    }

    void requireNoStaticMatchNotices(const ReviewMenuFixture &f) {
        for (const auto &draw: f.recorder.draws)
            for (const auto &entry: f.font.fontCache.entryList) {
                if (entry.texture != draw.material.getTexture()) continue;
                D6R_REQUIRE(entry.text.find("Session only scores") == std::string::npos);
                D6R_REQUIRE(entry.text.find("Optional scripts disabled") == std::string::npos);
            }
    }

    void requireHostCountLabels(const ReviewMenuFixture &f, int expected) {
        int labels = 0;
        for (const auto &quad: f.recorder.quads)
            for (const auto &entry: f.font.fontCache.entryList) {
                if (entry.texture != quad.material.getTexture()) continue;
                D6R_REQUIRE(entry.text.find("Lobby 1–15") == std::string::npos);
                D6R_REQUIRE(entry.text.find("Match 1–15") == std::string::npos);
                if (entry.text.find("Local players: ") == 0) ++labels;
            }
        D6R_REQUIRE_EQ(expected, labels);
    }

    const Test::RecordingRenderer::Quad &requireHostRosterCount(const ReviewMenuFixture &f, int players) {
        const auto label = "Local players: " + std::to_string(players);
        const auto &title = reviewTextQuad(f, "LOCAL PLAYERS AND CONTROLS");
        const auto &count = reviewTextQuad(f, label);
        D6R_REQUIRE_EQ(432.0f, title.vertices[0].x);
        D6R_REQUIRE_EQ(386.0f, title.vertices[0].y);
        D6R_REQUIRE(title.vertices[2].x < count.vertices[0].x);
        D6R_REQUIRE_EQ(title.vertices[0].y, count.vertices[0].y);
        D6R_REQUIRE_EQ(402.0f, count.vertices[2].y);
        D6R_REQUIRE_EQ(Color::WHITE, count.material.getColor());
        D6R_REQUIRE_EQ(818.0f, count.vertices[2].x);
        D6R_REQUIRE_EQ(float(f.font.getTextWidth(label, 16)), count.vertices[2].x - count.vertices[0].x);
        requireHostCountLabels(f, 1);
        return count;
    }

    const Test::RecordingRenderer::Quad &requireScoreCounter(const ReviewMenuFixture &f, const std::string &text,
                                                            const std::string &next = "Next in 1s", int roundsHeight = 32) {
        const auto panel = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [](const auto &q) {
            return q.material.getTexture() == Texture{} && q.material.getColor() == Color(255,255,255,80);
        });
        D6R_REQUIRE(panel != f.recorder.quads.end());
        const auto &counter = reviewTextQuad(f, text);
        const auto &countdown = reviewTextQuad(f, next);
        const float left = panel->vertices[0].x - 5, right = panel->vertices[2].x + 5;
        const float mid = (left + right) / 2, bottom = panel->vertices[0].y + 12;
        for (const auto *quad : {&counter, &countdown}) {
            const bool isCounter = quad == &counter;
            const float halfLeft = isCounter ? left : mid, halfRight = isCounter ? mid : right;
            const int height = isCounter ? roundsHeight : 32;
            D6R_REQUIRE(std::abs(halfLeft + halfRight - quad->vertices[0].x - quad->vertices[2].x) <= 1);
            if (height == 32) D6R_REQUIRE_EQ(bottom + 2, quad->vertices[0].y);
            else D6R_REQUIRE(std::abs(2 * bottom + 36 - quad->vertices[0].y - quad->vertices[2].y) <= 1);
            D6R_REQUIRE_EQ(float(height), quad->vertices[2].y - quad->vertices[0].y);
            D6R_REQUIRE(quad->vertices[0].x >= halfLeft + 8 && quad->vertices[2].x <= halfRight - 8);
            D6R_REQUIRE_EQ(f.font.getTextWidth(isCounter ? text : next, float(height)),
                           quad->vertices[2].x - quad->vertices[0].x);
            D6R_REQUIRE_EQ(Color::WHITE, quad->material.getColor());
        }
        std::size_t labels = 0, countdowns = 0, backings = 0, headings = 0;
        for (const auto &draw: f.recorder.quads) {
            for (const auto &entry: f.font.fontCache.entryList) {
                if (entry.texture != draw.material.getTexture()) continue;
                if (entry.text.find("Rounds: ") == 0) ++labels;
                if (entry.text.find("Next in ") == 0) ++countdowns;
                D6R_REQUIRE(entry.text.find("Next round in") == std::string::npos);
            }
            if (draw.material.getTexture() != Texture{}) continue;
            if (draw.vertices[0].x != left || draw.vertices[2].x != right
                    || draw.vertices[2].y - draw.vertices[0].y != 36) continue;
            D6R_REQUIRE_EQ(Color::BLUE, draw.material.getColor());
            if (draw.vertices[0].y == bottom) {
                D6R_REQUIRE_EQ(BlendFunc::None, draw.blend);
                ++backings;
            } else if (draw.vertices[0].y == panel->vertices[2].y - 64) ++headings;
        }
        D6R_REQUIRE_EQ(std::size_t(1), labels);
        D6R_REQUIRE_EQ(std::size_t(1), countdowns);
        D6R_REQUIRE_EQ(std::size_t(1), backings);
        D6R_REQUIRE_EQ(std::size_t(1), headings);
        return counter;
    }

    struct ReviewController {
        ReviewMenuFixture &fixture;
        int device;
        SDL_Joystick *joystick;
        explicit ReviewController(ReviewMenuFixture &fixture) : fixture(fixture) {
            SDL_VirtualJoystickDesc descriptor{};
            descriptor.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
            descriptor.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
            descriptor.naxes = SDL_CONTROLLER_AXIS_MAX; descriptor.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
            descriptor.name = "Review controller";
            device = SDL_JoystickAttachVirtualEx(&descriptor); D6R_REQUIRE(device >= 0);
            joystick = SDL_JoystickOpen(device); D6R_REQUIRE(joystick != nullptr);
            fixture.application.processEvents(fixture.menu); fixture.menu.update(0);
            D6R_REQUIRE(!fixture.application.input.getJoys().empty());
        }
        ~ReviewController() { SDL_JoystickClose(joystick); SDL_JoystickDetachVirtual(device); }
        void setButton(SDL_GameControllerButton button, bool down) {
            D6R_REQUIRE_EQ(0, SDL_JoystickSetVirtualButton(joystick, button, down));
            SDL_JoystickUpdate(); fixture.application.processEvents(fixture.menu);
        }
        void pulse(SDL_GameControllerButton button) {
            for (bool down: {true, false}) {
                setButton(button, down);
                fixture.menu.update(0);
            }
        }
    };

    struct BrowserPresentationFixture : ReviewMenuFixture {
        Client::DirectoryListing row;
        BrowserPresentationFixture() {
            menu.setupScreen = NetworkMenu::SetupScreen::Browser;
            row.id = std::string(32, 'a'); row.sessionId = std::string(32, 'b');
            row.endpoint = {"192.168.1.24", 26660}; row.mode = "predator"; row.protection = "password";
            row.phase = "first-round"; row.passwordRequired = true; row.players = 2; row.capacity = 15;
            row.expiresAt = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count() + 60000;
        }
        void enterWithPendingRead(std::promise<Client::DirectoryPage> &response) {
            menu.setupScreen = NetworkMenu::SetupScreen::Entry;
            menu.entryRuntimeAvailable = true;
            menu.focus = 1;
            menu.browser.requested = std::chrono::steady_clock::now();
            menu.browser.pending = response.get_future();
            key(SDLK_RETURN);
            menu.update(0);
            D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser && menu.browser.loading());
            D6R_REQUIRE_EQ(3, menu.focus);
        }
        void deliver(Client::DirectoryPage page) {
            menu.browser.requested = std::chrono::steady_clock::now();
            std::promise<Client::DirectoryPage> response;
            menu.browser.pending = response.get_future(); response.set_value(std::move(page));
            menu.update(0); draw();
        }
        void selected() { deliver({true, {row}, {}}); menu.setBrowserSelection(row); menu.focus = 0; draw(); }
        std::vector<std::string> leftDetails() const {
            std::vector<std::string> lines;
            for (const auto &quad: recorder.quads) {
                if (quad.vertices[0].x != 40 || quad.vertices[0].y < 116 || quad.vertices[2].y > 228) continue;
                for (const auto &entry: font.fontCache.entryList)
                    if (entry.texture == quad.material.getTexture()) lines.push_back(entry.text);
            }
            return lines;
        }
        std::string detailText() const {
            std::string text;
            for (const auto &line: leftDetails()) text += (text.empty() ? "" : " ") + line;
            return text;
        }
        bool hasRosterFooter() const {
            return std::any_of(recorder.quads.begin(), recorder.quads.end(), [&](const auto &quad) {
                return quad.material.getTexture() != Texture{} && quad.vertices[0].x >= 429
                    && quad.vertices[0].y >= 116 && quad.vertices[2].y <= 132;
            });
        }
        bool fill(int x, int y, int width, int height, Color color) const {
            return std::any_of(recorder.quads.begin(), recorder.quads.end(), [&](const auto &quad) {
                return quad.material.getTexture() == Texture{} && quad.material.getColor() == color
                    && quad.vertices[0].x == x && quad.vertices[0].y == y
                    && quad.vertices[2].x == x + width && quad.vertices[2].y == y + height;
            });
        }
    };
}

D6R_TEST_CASE("NET-10 manual Refresh retains focus through pending updates and zero populated or failed completion") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    struct Case { bool populated; int outcome; };
    // Empty refresh reproduces F-01; retained rows and failures must not cause
    // a different focus jump, either during the request or at completion.
    for (const auto &test: {Case{false, 0}, Case{false, 1}, Case{true, 1}, Case{true, 2}, Case{false, 2}}) {
        menu.selectedListing.clear();
        f.deliver({true, test.populated ? std::vector{f.row} : std::vector<Client::DirectoryListing>{}, {}});
        if (test.populated) menu.selectedListing = f.row.id;
        menu.focus = 2; f.key(SDLK_RETURN); // Real manual Refresh dispatch.
        D6R_REQUIRE(menu.browser.loading());
        std::promise<Client::DirectoryPage> response;
        menu.browser.pending = response.get_future();
        for (int update = 0; update < 3; ++update) {
            menu.update(0); f.draw(); // Response remains genuinely pending.
            D6R_REQUIRE_EQ(2, menu.focus);
            D6R_REQUIRE(menu.browser.loading());
            D6R_REQUIRE(!menu.browserFocusEnabled(2) && !menu.browserFocusEnabled(1));
            D6R_REQUIRE(f.frame(706, 518, 112, 24, 1));
            D6R_REQUIRE(f.frame(704, 516, 116, 28, 2));
            f.key(SDLK_RETURN); f.click(766, 530); // Disabled duplicate activation stays blocked.
            D6R_REQUIRE(menu.browser.loading() && !menu.browserSelection);
        }
        response.set_value({test.outcome != 2,
            test.outcome == 1 ? std::vector{f.row} : std::vector<Client::DirectoryListing>{}, {}});
        menu.update(0); f.draw();
        D6R_REQUIRE_EQ(2, menu.focus);
        D6R_REQUIRE(!menu.browser.loading() && menu.browserFocusEnabled(2));
        D6R_REQUIRE(f.frame(704, 516, 116, 28, 2));
        D6R_REQUIRE_EQ(test.populated ? f.row.id : std::string{}, menu.selectedListing);
        D6R_REQUIRE_EQ(test.populated && test.outcome == 1, menu.browserFocusEnabled(1));
        if (test.outcome == 0) D6R_REQUIRE(f.text("No active sessions listed. You can host a session or connect directly."));
        if (test.outcome == 1) D6R_REQUIRE(f.text("Restricted") && f.text("Round 1"));
        if (test.outcome == 2) D6R_REQUIRE(f.text("Directory unavailable. Direct connection and local play are still available."));
    }
}

D6R_TEST_CASE("NET-10 pending Refresh focus retention preserves initial focus and disabled traversal") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    std::promise<Client::DirectoryPage> initial;
    f.enterWithPendingRead(initial);
    initial.set_value({true, {}, {}}); menu.update(0);
    D6R_REQUIRE_EQ(2, menu.focus);
    f.key(SDLK_RETURN);
    std::promise<Client::DirectoryPage> manual;
    menu.browser.pending = manual.get_future(); menu.update(0);
    D6R_REQUIRE_EQ(2, menu.focus);
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(3, menu.focus); // User can leave the retained disabled action.
    menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
    D6R_REQUIRE_EQ(6, menu.focus); // Reverse traversal skips disabled Refresh and Join.
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(3, menu.focus);
    menu.update(0); D6R_REQUIRE_EQ(3, menu.focus);
    manual.set_value({true, {}, {}}); menu.update(0);
    D6R_REQUIRE_EQ(3, menu.focus); // Completion must not steal focus back after navigation.
    menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
    D6R_REQUIRE_EQ(2, menu.focus); // Refresh re-enters traversal only once enabled.
}

D6R_TEST_CASE("NET-10 initial read follows the result default until the user navigates or selects") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    menu.browser.requested = std::chrono::steady_clock::now();
    ReviewController controller(f);
    {
        std::promise<Client::DirectoryPage> initial;
        f.enterWithPendingRead(initial);
        initial.set_value({true, {f.row}, {}}); menu.update(0);
        D6R_REQUIRE_EQ(0, menu.focus);
        D6R_REQUIRE(menu.selectedListing.empty());
        f.key(SDLK_RETURN);
        controller.pulse(SDL_CONTROLLER_BUTTON_A);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser && !menu.browserSelection);
        f.key(SDLK_DOWN);
        D6R_REQUIRE_EQ(f.row.id, menu.selectedListing);
        controller.pulse(SDL_CONTROLLER_BUTTON_A);
        D6R_REQUIRE(menu.boundSelection());
        D6R_REQUIRE_EQ(2, menu.focus); // Confirm opens bound Password setup, not Direct.
        menu.back();
    }
    f.deliver({});
    {
        std::promise<Client::DirectoryPage> initial;
        f.enterWithPendingRead(initial);
        initial.set_value({}); menu.update(0);
        D6R_REQUIRE_EQ(2, menu.focus);
        D6R_REQUIRE(!menu.browserFocusEnabled(0) && menu.browserFocusEnabled(2));
    }
    {
        std::promise<Client::DirectoryPage> initial;
        f.enterWithPendingRead(initial);
        f.key(SDLK_TAB); D6R_REQUIRE_EQ(6, menu.focus);
        f.key(SDLK_TAB); D6R_REQUIRE_EQ(3, menu.focus); // Deliberately return to Direct.
        initial.set_value({true, {f.row}, {}}); menu.update(0);
        D6R_REQUIRE_EQ(3, menu.focus);
    }
    {
        auto other = f.row;
        other.id = other.sessionId = std::string(32, 'c');
        f.deliver({true, {f.row, other}, {}});
        std::promise<Client::DirectoryPage> initial;
        f.enterWithPendingRead(initial);
        f.click(100, 452); // A retained row is inspectable during the initial read.
        D6R_REQUIRE_EQ(other.id, menu.selectedListing);
        D6R_REQUIRE(!menu.browserFocusEnabled(1));
        controller.pulse(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        D6R_REQUIRE_EQ(3, menu.focus);
        initial.set_value({true, {other, f.row}, {}}); menu.update(0);
        D6R_REQUIRE_EQ(3, menu.focus);
        D6R_REQUIRE_EQ(other.id, menu.selectedListing);
        D6R_REQUIRE_EQ(other.sessionId, menu.selectedSessionIdentity);
        D6R_REQUIRE(menu.browserFocusEnabled(1));
    }
}

D6R_TEST_CASE("NET-10 controller Confirm on initial completion activates the visible pending Direct action") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    f.selected();
    ReviewController controller(f);
    const auto directAddress = menu.address;
    const auto directPort = menu.port;
    for (auto result: {Client::DirectoryPage{true, {f.row}, {}}, Client::DirectoryPage{true, {}, {}},
                      Client::DirectoryPage{}}) {
        std::promise<Client::DirectoryPage> initial;
        f.enterWithPendingRead(initial);
        f.draw();
        D6R_REQUIRE(f.frame(298, 30, 254, 36, 2)); // The last visible focus is Direct connect.
        D6R_REQUIRE_EQ(f.row.id, menu.selectedListing); // Populated completion could otherwise open this binding.

        controller.setButton(SDL_CONTROLLER_BUTTON_A, true);
        initial.set_value(std::move(result)); // Read and controller edge become ready for the same update.
        menu.update(0);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join && !menu.joinFromBrowser && !menu.browserSelection);
        D6R_REQUIRE(!menu.browser.loading()); // No replacement Refresh was started.
        D6R_REQUIRE_EQ(0, menu.focus);
        D6R_REQUIRE_EQ(directAddress, menu.address);
        D6R_REQUIRE_EQ(directPort, menu.port);
        menu.update(0); // Holding Confirm must not re-trigger it in Direct setup.
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join && !menu.boundSelection());
        D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
        controller.setButton(SDL_CONTROLLER_BUTTON_A, false);
        menu.update(0);
    }
}

D6R_TEST_CASE("NET-10 focused unselected table draws a keyline without selecting or enabling Join") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    std::promise<Client::DirectoryPage> initial;
    f.enterWithPendingRead(initial);
    initial.set_value({true, {f.row}, {}}); menu.update(0);
    const auto tableKeyline = [&] { return f.frame(34, 250, 782, 238, 2); };
    const auto rowKeyline = [&] { return f.frame(32, 464, 786, 26, 2); };
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.draw();
        D6R_REQUIRE(tableKeyline() && !rowKeyline());
        D6R_REQUIRE(menu.selectedListing.empty() && !menu.browserFocusEnabled(1));
        D6R_REQUIRE(!f.fill(34, 466, 782, 22, Color(0, 0, 200)));
        f.key(SDLK_TAB); f.draw();
        D6R_REQUIRE(!tableKeyline() && !rowKeyline());
        menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
        D6R_REQUIRE_EQ(0, menu.focus);
    }
    f.key(SDLK_DOWN); f.draw();
    D6R_REQUIRE(!tableKeyline() && rowKeyline());
    D6R_REQUIRE(f.fill(34, 466, 782, 22, Color(0, 0, 200)) && menu.browserFocusEnabled(1));
    for (bool available: {false, true}) {
        f.deliver({available, {}, {}});
        D6R_REQUIRE(!tableKeyline() && !rowKeyline() && !menu.browserFocusEnabled(1));
        D6R_REQUIRE(f.frame(704, 516, 116, 28, 2)); // Refresh retains its own outline.
    }
}

D6R_TEST_CASE("NET-10 compact upper Refresh keeps caption clearance full scaled hitbox and cyclic focus") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    ReviewController controller(f);
    f.selected();
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        menu.focus = 2; f.draw();
        D6R_REQUIRE(f.frame(704, 516, 116, 28, 2));
        D6R_REQUIRE(!f.frame(290, 66, 260, 36, 2));
        D6R_REQUIRE(f.fill(24, 24, 802, 544, Color(192))); // Browse chrome is unchanged.
        D6R_REQUIRE(f.fill(32, 490, 786, 20, Color(170)));
        for (const auto &frame: f.recorder.frames) if (frame.position.x == 704 && frame.width == 2)
            D6R_REQUIRE(frame.position.x + frame.size.x <= 24 + 802 - 2 - 4);
        bool caption = false;
        for (const auto &quad: f.recorder.quads) {
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                [&](const auto &item) { return item.texture == quad.material.getTexture(); });
            if (entry == f.font.fontCache.entryList.end() || entry->text != "Refresh") continue;
            caption = true;
            D6R_REQUIRE_EQ(16.0f, quad.vertices[2].y - quad.vertices[0].y);
            D6R_REQUIRE_EQ(734.0f, quad.vertices[0].x);
            D6R_REQUIRE_EQ(522.0f, quad.vertices[0].y);
        }
        D6R_REQUIRE(caption);
        const float scale = std::min(1.35f, std::min(float(size.first) / 850, float(size.second) / 700));
        const int tx = (size.first - int(850 * scale)) / 2, ty = (size.second - int(700 * scale)) / 2;
        const auto click = [&](int x, int y) { f.click(tx + int(x * scale), ty + int(y * scale)); };
        for (const auto &point: {std::pair{707, 519}, std::pair{817, 541}}) {
            f.deliver({true, {f.row}, {}}); menu.focus = 0;
            click(point.first, point.second);
            D6R_REQUIRE_EQ(2, menu.focus); D6R_REQUIRE(menu.browser.loading());
            f.deliver({true, {f.row}, {}}); D6R_REQUIRE_EQ(2, menu.focus);
            D6R_REQUIRE_EQ(f.row.id, menu.selectedListing);
        }
        for (const auto &point: {std::pair{703, 530}, std::pair{821, 530}, std::pair{766, 515},
                                std::pair{766, 545}, std::pair{288, 76}}) {
            menu.focus = 0; click(point.first, point.second);
            D6R_REQUIRE_EQ(0, menu.focus); D6R_REQUIRE(!menu.browser.loading());
        }
    }
    menu.focus = 2;
    for (int expected: {0, 1, 3, 6, 2}) {
        controller.pulse(menu.focus == 0 ? SDL_CONTROLLER_BUTTON_DPAD_RIGHT : SDL_CONTROLLER_BUTTON_DPAD_DOWN);
        D6R_REQUIRE_EQ(expected, menu.focus);
    }
    for (int expected: {6, 3, 1, 0, 2}) {
        controller.pulse(menu.focus == 0 ? SDL_CONTROLLER_BUTTON_DPAD_LEFT : SDL_CONTROLLER_BUTTON_DPAD_UP);
        D6R_REQUIRE_EQ(expected, menu.focus);
    }
    std::promise<Client::DirectoryPage> pending;
    menu.browser.pending = pending.get_future(); menu.focus = 3;
    for (int expected: {6, 0, 3}) { f.key(SDLK_TAB); D6R_REQUIRE_EQ(expected, menu.focus); }
    f.draw();
    D6R_REQUIRE(f.frame(706, 518, 112, 24, 1));
    // Loading and age-stale status keep full-size text clear of upper Refresh focus.
    const auto statusClear = [&](const std::string &text) {
        D6R_REQUIRE(f.text(text));
        for (const auto &quad: f.recorder.quads) {
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                [&](const auto &item) { return item.texture == quad.material.getTexture(); });
            if (entry == f.font.fontCache.entryList.end() || entry->text != text) continue;
            D6R_REQUIRE_EQ(34.0f, quad.vertices[0].x);
            D6R_REQUIRE_EQ(16.0f, quad.vertices[2].y - quad.vertices[0].y);
            D6R_REQUIRE(quad.vertices[2].x <= 704 - 8);
        }
    };
    statusClear("Refreshing... Previous results may be out of date.");
    f.deliver({true, {f.row}, {}}); menu.browser.received -= std::chrono::seconds(31);
    menu.focus = 2; f.draw(); statusClear("Directory unavailable. Previous results may be out of date.");
}

D6R_TEST_CASE("NET-10 lowered footer keeps equal frames centered captions focus and full scaled targets") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    struct Action { int x, focus; const char *caption; };
    const Action actions[] = {{32, 1, "Join selected"}, {300, 3, "Direct connect"}, {568, 6, "Back"}};
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        const float scale = std::min(1.35f, std::min(float(size.first) / 850, float(size.second) / 700));
        const int tx = (size.first - int(850 * scale)) / 2, ty = (size.second - int(700 * scale)) / 2;
        const auto click = [&](int x, int y) { f.click(tx + int(x * scale), ty + int(y * scale)); };
        const auto reset = [&] {
            menu.setupScreen = NetworkMenu::SetupScreen::Browser;
            menu.browserSelection.reset(); menu.joinFromBrowser = false; menu.pointerHeld = false;
            f.selected();
        };
        for (const auto &action: actions) {
            reset(); menu.focus = action.focus; f.draw();
            D6R_REQUIRE(f.fill(action.x, 32, 250, 32, Color(192)));
            D6R_REQUIRE(f.frame(action.x - 2, 30, 254, 36, 2));
            for (const auto &frame: f.recorder.frames) if (frame.position.y == 30 && frame.width == 2) {
                D6R_REQUIRE(frame.position.x >= 24 + 2 + 4);
                D6R_REQUIRE(frame.position.x + frame.size.x <= 24 + 802 - 2 - 4);
                D6R_REQUIRE(frame.position.y >= 24 + 2 + 4);
            }
            D6R_REQUIRE(!f.fill(action.x, 28, 250, 32, Color(192)));
            bool caption = false;
            for (const auto &quad: f.recorder.quads) {
                const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                    [&](const auto &item) { return item.texture == quad.material.getTexture(); });
                if (entry == f.font.fontCache.entryList.end() || entry->text != action.caption) continue;
                caption = true;
                D6R_REQUIRE_EQ(16.0f, quad.vertices[2].y - quad.vertices[0].y);
                D6R_REQUIRE_EQ(40.0f, quad.vertices[0].y);
                D6R_REQUIRE_EQ(float(action.x + (250 - int(entry->text.size()) * 8) / 2), quad.vertices[0].x);
                D6R_REQUIRE(quad.vertices[2].x < action.x + 250);
            }
            D6R_REQUIRE(caption);
            // Corners outside the caption exercise the entire scaled rectangle.
            for (int x: {action.x + 1, action.x + 249}) for (int y: {33, 63}) {
                reset(); click(x, y);
                if (action.focus == 6) D6R_REQUIRE(menu.isClosed());
                else {
                    D6R_REQUIRE_EQ(action.focus == 1 ? 2 : 0, menu.focus);
                    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join);
                    D6R_REQUIRE_EQ(action.focus == 1, menu.joinFromBrowser);
                    D6R_REQUIRE_EQ(action.focus == 1, menu.browserSelection.has_value());
                }
            }
        }
        // Gaps, exterior edges and the former footer row never dispatch actions.
        for (const auto &point: {std::pair{28, 48}, std::pair{286, 48}, std::pair{296, 48},
                                std::pair{554, 48}, std::pair{564, 48}, std::pair{820, 48},
                                std::pair{154, 28}, std::pair{422, 68}, std::pair{690, 84}}) {
            reset(); click(point.first, point.second);
            D6R_REQUIRE_EQ(0, menu.focus);
            D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
            D6R_REQUIRE(!menu.browserSelection && !menu.browser.loading());
        }
        // Disabled Join retains its frame and cannot activate at either corner.
        reset(); f.deliver({true, {}, {}}); menu.focus = 3;
        for (const auto &point: {std::pair{33, 33}, std::pair{281, 63}}) {
            click(point.first, point.second);
            D6R_REQUIRE_EQ(3, menu.focus);
            D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
            D6R_REQUIRE(!menu.browserSelection);
        }
        menu.pointerHeld = false; f.draw(); D6R_REQUIRE(f.frame(32, 32, 250, 32, 1));
        reset(); menu.focus = 2;
        for (int expected: {0, 1, 3, 6, 2}) { f.key(SDLK_TAB); D6R_REQUIRE_EQ(expected, menu.focus); }
        for (int expected: {6, 3, 1, 0, 2}) {
            menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
            D6R_REQUIRE_EQ(expected, menu.focus);
        }
    }
}

D6R_TEST_CASE("NET-10 successful no-selection reason is blank while necessary explanations remain") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    const auto reasonLine = [&] {
        std::string result;
        for (const auto &line: f.leftDetails())
            if (!result.empty() || line.find("Session is ") == 0 || line.find("Admission is closed.") == 0
                || line.find("Session listing expired.") == 0 || line.find("Refresh successfully before joining.") == 0)
                result += (result.empty() ? "" : " ") + line;
        D6R_REQUIRE(!f.text("Select a session."));
        return result;
    };
    for (bool populated: {false, true}) {
        menu.selectedListing.clear(); f.deliver({true, populated ? std::vector{f.row} : std::vector<Client::DirectoryListing>{}, {}});
        D6R_REQUIRE(reasonLine().empty()); D6R_REQUIRE(!menu.browserFocusEnabled(1));
    }
    f.row.connectedPlayers = std::vector<std::string>{"Last connected player with an overflowing name"};
    f.selected();
    D6R_REQUIRE(f.text("1 connected  Col 1/3") && menu.browserFocusEnabled(8));
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(8, menu.focus);
    std::promise<Client::DirectoryPage> refresh;
    menu.browser.pending = refresh.get_future();
    menu.update(0); f.draw();
    D6R_REQUIRE_EQ(0, menu.focus); // A hidden roster viewport falls back to inspectable results.
    D6R_REQUIRE(!menu.browserFocusEnabled(8) && !menu.browserFocusEnabled(1));
    D6R_REQUIRE(f.text("Player names unavailable.") && !f.hasRosterFooter());
    refresh.set_value({true, {}, {}}); menu.update(0); f.draw();
    D6R_REQUIRE_EQ(2, menu.focus);
    D6R_REQUIRE_EQ(f.row.sessionId, menu.selectedSessionIdentity);
    D6R_REQUIRE(f.leftDetails().empty() && !f.hasRosterFooter() && !f.text("Player names unavailable."));
    D6R_REQUIRE(!menu.browserFocusEnabled(0) && !menu.browserFocusEnabled(1));
    auto other = f.row;
    other.id = other.sessionId = std::string(32, 'c');
    f.deliver({true, {other}, {}});
    D6R_REQUIRE_EQ(std::string("Session is no longer listed. Refresh and reselect."), reasonLine());
    D6R_REQUIRE(!f.hasRosterFooter() && !menu.browserFocusEnabled(1));
    for (const auto &test: {std::pair{"lobby", 15u}, std::pair{"closed", 2u}}) {
        auto row = f.row; row.phase = test.first; row.players = test.second;
        f.deliver({true, {row}, {}});
        D6R_REQUIRE(reasonLine().find(test.second == 15 ? "Session is full." : "Admission is closed.") != std::string::npos);
    }
    auto expired = f.row; expired.expiresAt = 1; f.deliver({true, {expired}, {}});
    D6R_REQUIRE_EQ(std::string("Session listing expired. Refresh before joining."), reasonLine());
    f.deliver({true, {f.row}, {}}); menu.browser.received -= std::chrono::seconds(31); f.draw();
    D6R_REQUIRE_EQ(std::string("Refresh successfully before joining. Availability unconfirmed."), reasonLine());
    menu.selectedListing.clear(); f.deliver({});
    D6R_REQUIRE_EQ(std::string("Refresh successfully before joining. Availability unconfirmed."), reasonLine());
    std::promise<Client::DirectoryPage> pending; menu.browser.pending = pending.get_future(); f.draw();
    D6R_REQUIRE_EQ(std::string("Refresh successfully before joining. Availability unconfirmed."), reasonLine());
}

D6R_TEST_CASE("NET-10 ten-row boundary keeps drawing scaled row targets scrolling and refreshed selection aligned") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    std::vector<Client::DirectoryListing> rows;
    for (int index = 0; index < 15; ++index) {
        auto row = f.row;
        row.id = row.sessionId = Client::directorySessionId(index + 1);
        row.endpoint.host = "192.168.1." + std::to_string(index + 1);
        rows.push_back(row);
    }
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        const float scale = std::min(1.35f, std::min(float(size.first) / 850, float(size.second) / 700));
        const int tx = (size.first - int(850 * scale)) / 2, ty = (size.second - int(700 * scale)) / 2;
        menu.selectedListing.clear(); menu.selectedSessionIdentity.clear(); menu.browserScroll = 0;
        f.deliver({true, rows, {}}); menu.focus = 0;
        const auto visible = [&](int first) {
            f.draw(); D6R_REQUIRE(f.fill(32, 248, 786, 242, Color::WHITE));
            for (int index = 0; index < 15; ++index) {
                const bool selected = rows[index].id == menu.selectedListing;
                const std::string text = (selected ? "> " : "  ") + rows[index].endpoint.host + ":26660";
                D6R_REQUIRE_EQ(index >= first && index < first + 10, f.text(text));
            }
        };
        visible(0);
        f.key(SDLK_DOWN);
        for (int index = 1; index < 10; ++index) f.key(SDLK_DOWN);
        D6R_REQUIRE_EQ(rows[9].id, menu.selectedListing); D6R_REQUIRE_EQ(0, menu.browserScroll);
        visible(0); D6R_REQUIRE(f.frame(32, 266, 786, 26, 2));
        f.key(SDLK_DOWN);
        D6R_REQUIRE_EQ(rows[10].id, menu.selectedListing); D6R_REQUIRE_EQ(1, menu.browserScroll);
        visible(1);
        for (int index = 11; index < 15; ++index) f.key(SDLK_DOWN);
        D6R_REQUIRE_EQ(rows[14].id, menu.selectedListing); D6R_REQUIRE_EQ(5, menu.browserScroll);
        visible(5);
        for (int index = 14; index > 0; --index) f.key(SDLK_UP);
        D6R_REQUIRE_EQ(rows[0].id, menu.selectedListing); D6R_REQUIRE_EQ(0, menu.browserScroll);
        menu.mouseWheelEvent(MouseWheelEvent(tx + int(100 * scale), ty + int(280 * scale), 0, -20));
        D6R_REQUIRE_EQ(5, menu.browserScroll); visible(5);
        menu.update(0); D6R_REQUIRE_EQ(5, menu.browserScroll); // Preserve deliberate wheel scrolling.
        menu.mouseWheelEvent(MouseWheelEvent(tx + int(100 * scale), ty + int(280 * scale), 0, 20));
        D6R_REQUIRE_EQ(0, menu.browserScroll);
        const auto click = [&](int x, int y) { f.click(tx + int(x * scale), ty + int(y * scale)); };
        for (int x: {35, 815}) for (int y: {269, 289}) {
            click(x, y);
            D6R_REQUIRE_EQ(rows[9].id, menu.selectedListing);
            D6R_REQUIRE_EQ(rows[9].sessionId, menu.selectedSessionIdentity);
            D6R_REQUIRE_EQ(0, menu.focus);
        }
        for (const auto &point: {std::pair{31, 280}, std::pair{819, 280}, std::pair{100, 265},
                                std::pair{100, 240}, std::pair{100, 180}}) {
            menu.focus = 2; click(point.first, point.second);
            D6R_REQUIRE_EQ(2, menu.focus); D6R_REQUIRE_EQ(rows[9].id, menu.selectedListing);
        }
        auto reordered = rows;
        std::swap(reordered[9], reordered[14]);
        f.deliver({true, reordered, {}});
        D6R_REQUIRE_EQ(rows[9].id, menu.selectedListing); D6R_REQUIRE_EQ(5, menu.browserScroll);
        f.deliver({true, rows, {}});
        D6R_REQUIRE_EQ(rows[9].id, menu.selectedListing); D6R_REQUIRE_EQ(5, menu.browserScroll);
        f.deliver({true, std::vector<Client::DirectoryListing>(rows.begin(), rows.begin() + 10), {}});
        D6R_REQUIRE_EQ(0, menu.browserScroll); D6R_REQUIRE_EQ(rows[9].id, menu.selectedListing);
    }
}

D6R_TEST_CASE("NET-10 mode and access describe validated listings without changing join eligibility") {
    BrowserPresentationFixture f;
    struct Case {
        const char *hosting, *mode, *phase, *admission, *modeLabel, *access;
        unsigned players;
        bool password;
    };
    const Case cases[] = {
        {"player-hosted", "teams", "lobby", "", "Team deathmatch", "Open", 2, false},
        {"player-hosted", "predator", "started", "open", "Predator", "Restricted", 4, true},
        {"dedicated", "deathmatch", "idle", "open", "Not set", "Open", 0, false},
        {"dedicated", "teams", "lobby", "open", "Team deathmatch", "Restricted", 2, true},
        {"dedicated", "deathmatch", "reserved", "closed", "Deathmatch", "Closed", 2, false},
        {"player-hosted", "deathmatch", "closed", "closed", "Deathmatch", "Closed", 15, true},
        {"player-hosted", "deathmatch", "closed", "", "Deathmatch", "Closed", 15, false},
        {"player-hosted", "predator", "first-round", "full", "Predator", "Full", 15, true},
        {"dedicated", "deathmatch", "cleanup", "busy", "Deathmatch", "Busy", 15, false}
    };
    for (const auto &test: cases) {
        f.row.hosting = test.hosting; f.row.mode = test.mode; f.row.phase = test.phase;
        f.row.admission = test.admission; f.row.players = test.players; f.row.passwordRequired = test.password;
        f.row.protection = test.password ? "password" : "none";
        f.selected();
        const auto details = [&] {
            return f.text("Session: " + f.row.sessionId) && f.text(std::string("Mode: ") + test.modeLabel)
                && f.text(test.password ? "Protection: Password" : "Protection: No password");
        };
        const auto &mode = reviewTextQuad(f, test.modeLabel);
        const auto &access = reviewTextQuad(f, test.access);
        D6R_REQUIRE_EQ(286.0f, mode.vertices[0].x);
        D6R_REQUIRE_EQ(702.0f, access.vertices[0].x);
        D6R_REQUIRE(reviewTextQuad(f, f.row.dedicated() ? "Dedicated" : "Player-hosted").vertices[2].x <= 526);
        D6R_REQUIRE(access.vertices[2].x <= 810);
        D6R_REQUIRE_EQ(470.0f, mode.vertices[0].y);
        D6R_REQUIRE_EQ(470.0f, access.vertices[0].y);
        D6R_REQUIRE(details() && !f.text("Unconfirmed"));
        D6R_REQUIRE_EQ(f.row.joinable(), f.menu.browserFocusEnabled(1));
        std::promise<Client::DirectoryPage> pending;
        f.menu.browser.pending = pending.get_future();
        f.draw();
        D6R_REQUIRE(f.text("Unconfirmed") && !f.text(test.access) && details());
        D6R_REQUIRE(reviewTextQuad(f, "Unconfirmed").vertices[2].x <= 810);
        D6R_REQUIRE(!f.menu.browserFocusEnabled(1));
        pending.set_value({true, {f.row}, {}}); f.menu.update(0);
        f.menu.browser.received -= std::chrono::seconds(31); f.draw();
        D6R_REQUIRE(f.text("Unconfirmed") && !f.text(test.access) && details());
        D6R_REQUIRE(!f.menu.browserFocusEnabled(1));
    }
}

D6R_TEST_CASE("NET-10 padded read-only details retain long endpoints and necessary reasons without removed captions") {
    BrowserPresentationFixture f;
    const std::string longHost = std::string(63, 'a') + "." + std::string(63, 'b') + "."
        + std::string(63, 'c') + "." + std::string(61, 'd');
    struct State { const char *phase, *admission, *reason; unsigned players; };
    const State states[] = {
        {"idle", "open", "", 0}, {"lobby", "open", "", 1}, {"reserved", "closed", "Admission is closed.", 1},
        {"cleanup", "busy", "Session is full. Cleanup in progress. Admission is temporarily unavailable.", 15},
        {"lobby", "full", "Session is full.", 15}, {"started", "closed", "Admission is closed.", 1},
        {"started", "open", "Match in progress. Your players join next round if admitted.", 1},
        {"final-round", "open", "Final round in progress. You may not play in this match if admitted.", 1}
    };
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1280, 900}, std::pair{1920, 1080}})
    for (const auto &host: {longHost, std::string("127.0.0.1")}) for (const auto &state: states) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.row.hosting = "dedicated"; f.row.protection = "none"; f.row.passwordRequired = false;
        f.row.endpoint = {host, 65535}; f.row.mode = state.players == 0 ? "deathmatch" : "teams";
        f.row.phase = state.phase; f.row.admission = state.admission; f.row.players = state.players;
        f.menu.browserDetailScroll = 0;
        f.selected();
        D6R_REQUIRE(f.frame(32, 108, 786, 128, 1));
        D6R_REQUIRE(!f.frame(30, 106, 790, 132, 2)); // Details never acquire action focus.
        D6R_REQUIRE(!f.text("Ready empty session. Your role is confirmed only after admission."));
        D6R_REQUIRE(!f.text("The host confirms availability when you connect."));
        D6R_REQUIRE(!f.text("A listing does not guarantee reachability."));
        const auto *modeLabel = state.players == 0 ? "Not set" : "Team deathmatch";
        D6R_REQUIRE(f.text("Session: " + f.row.sessionId) && f.text(std::string("Mode: ") + modeLabel));
        D6R_REQUIRE(reviewTextQuad(f, modeLabel).vertices[2].x <= 414);
        if (*state.reason) D6R_REQUIRE(f.detailText().find(state.reason) != std::string::npos);
        D6R_REQUIRE_EQ(f.row.joinable(), f.menu.browserFocusEnabled(1));
        bool selectedRow = false;
        std::vector<std::pair<float, float>> bounds;
        for (const auto &quad: f.recorder.quads) {
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                [&](const auto &item) { return item.texture == quad.material.getTexture(); });
            if (entry != f.font.fontCache.entryList.end() && quad.vertices[0].y == 470
                    && entry->text.find("> ") == 0) {
                selectedRow = true;
                D6R_REQUIRE_EQ(38.0f, quad.vertices[0].x);
                D6R_REQUIRE(quad.vertices[2].x <= 282); // Do not enter the Mode column.
            }
            if (entry == f.font.fontCache.entryList.end() || quad.vertices[0].x != 40
                || quad.vertices[0].y < 108 || quad.vertices[0].y >= 236) continue;
            D6R_REQUIRE(quad.vertices[2].x <= 421);
            D6R_REQUIRE(quad.vertices[0].y >= 116 && quad.vertices[2].y <= 228);
            D6R_REQUIRE_EQ(16.0f, quad.vertices[2].y - quad.vertices[0].y);
            for (const auto &vertex: quad.vertices) {
                const auto point = quad.view * vertex;
                D6R_REQUIRE(point.x >= 0 && point.x <= size.first && point.y >= 0 && point.y <= size.second);
            }
            bounds.emplace_back(quad.vertices[0].y, quad.vertices[2].y);
        }
        D6R_REQUIRE(selectedRow);
        f.menu.focus = 7;
        auto allLines = f.leftDetails();
        while (f.menu.browserFocusEnabled(7)) {
            const int offset = f.menu.browserDetailScroll;
            f.key(SDLK_DOWN); f.draw();
            if (*state.reason) D6R_REQUIRE(f.detailText().find(state.reason) != std::string::npos);
            if (f.menu.browserDetailScroll == offset) break;
            for (const auto &line: f.leftDetails())
                if (std::find(allLines.begin(), allLines.end(), line) == allLines.end()) allLines.push_back(line);
        }
        std::string spaced;
        for (const auto &line: allLines) spaced += line + ' ';
        const auto text = "Endpoint: " + host + ":65535";
        for (std::size_t at = 0; at < text.size(); at += 47)
            D6R_REQUIRE(std::find(allLines.begin(), allLines.end(), text.substr(at, 47)) != allLines.end());
        D6R_REQUIRE(std::find(allLines.begin(), allLines.end(), "Protection: No password") != allLines.end());
        if (host == "127.0.0.1") {
            D6R_REQUIRE(spaced.find("Same-machine endpoint.") != std::string::npos);
            D6R_REQUIRE(spaced.find("Loopback address; not verified") != std::string::npos);
        }
        std::sort(bounds.begin(), bounds.end());
        for (std::size_t index = 1; index < bounds.size(); ++index)
            D6R_REQUIRE(bounds[index - 1].second <= bounds[index].first);
    }
}

D6R_TEST_CASE("NET-10 connected names are read-only scrollable and cleared across freshness and identity changes") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    ReviewController controller(f);
    f.row.players = f.row.capacity;
    const std::string prefix(43, 'A');
    const std::string longName = prefix + u8"é Last";
    f.row.connectedPlayers.emplace();
    for (auto index = 1; index < 15; ++index)
        f.row.connectedPlayers->push_back("Connected " + std::to_string(index));
    f.row.connectedPlayers->push_back(longName);
    const auto selection = f.row.id;
    f.selected();
    D6R_REQUIRE(!f.text("Connected players") && f.text("Connected 1") && f.text("Session is full. "));
    D6R_REQUIRE(!menu.browserFocusEnabled(7) && menu.browserFocusEnabled(8) && !menu.browserFocusEnabled(1));
    D6R_REQUIRE(f.fill(429, 134, 381, 94, Color::WHITE));
    D6R_REQUIRE(f.text("1–5 / 15  Col 1/6") && !f.text("15 connected"));
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(8, menu.focus);
    f.key(SDLK_RETURN); controller.pulse(SDL_CONTROLLER_BUTTON_A);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser && !menu.browserSelection);
    controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN); D6R_REQUIRE_EQ(1, menu.browserRosterScroll);
    controller.pulse(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER); D6R_REQUIRE_EQ(3, menu.focus);
    controller.pulse(SDL_CONTROLLER_BUTTON_LEFTSHOULDER); D6R_REQUIRE_EQ(8, menu.focus);
    menu.mouseWheelEvent(MouseWheelEvent(500, 150, 0, -50)); f.draw();
    D6R_REQUIRE(f.text("Connected 11") && f.text(prefix + u8"é"));
    D6R_REQUIRE(f.text("11–15 / 15  Col 1/6"));
    D6R_REQUIRE(!f.text("Connected 10"));
    D6R_REQUIRE(reviewTextQuad(f, prefix + u8"é").vertices[2].x <= 802);
    menu.mouseWheelEvent(MouseWheelEvent(500, 150, 50, 0)); f.draw();
    D6R_REQUIRE(f.text(std::string(38, 'A') + u8"é Last"));
    D6R_REQUIRE(f.text("11–15 / 15  Col 6/6"));
    D6R_REQUIRE_EQ(0, menu.browserScroll); D6R_REQUIRE_EQ(selection, menu.selectedListing);

    auto assertUnavailable = [&] {
        f.draw();
        D6R_REQUIRE(f.text("Player names unavailable.") && !f.text("Connected 1") && !f.hasRosterFooter());
        D6R_REQUIRE(!menu.browserFocusEnabled(8));
    };
    menu.browser.received -= std::chrono::seconds(31); assertUnavailable();
    f.selected();
    std::promise<Client::DirectoryPage> pending; menu.browser.pending = pending.get_future();
    assertUnavailable();
    pending.set_value({}); menu.update(0); f.draw();
    D6R_REQUIRE(!f.hasRosterFooter() && !f.text("Player names unavailable."));
    f.deliver({true, {f.row}, {}}); D6R_REQUIRE(f.text("Connected 1"));
    auto replaced = f.row; replaced.sessionId = Client::directorySessionId(99);
    replaced.connectedPlayers = std::vector<std::string>{"Replacement"};
    f.deliver({true, {replaced}, {}});
    D6R_REQUIRE(!f.hasRosterFooter() && !f.text("Replacement"));
    menu.selectBrowserRow(1); f.draw();
    D6R_REQUIRE(f.text("Replacement") && !f.text("Connected 1") && f.text("1 connected"));
    D6R_REQUIRE(!menu.browserFocusEnabled(8));
    replaced.expiresAt = 1; f.deliver({true, {replaced}, {}}); assertUnavailable();
    replaced.expiresAt = f.row.expiresAt; replaced.connectedPlayers.emplace();
    f.deliver({true, {replaced}, {}});
    D6R_REQUIRE(f.text("No connected players.") && f.text("0 connected") && !f.text("Player names unavailable."));
    menu.selectedListing.clear(); f.draw(); D6R_REQUIRE(!f.hasRosterFooter() && !menu.browserFocusEnabled(8));
}

D6R_TEST_CASE("NET-10 roster footer stays below the box and never receives scaled pointer input") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    f.row.players = f.row.capacity;
    f.row.connectedPlayers.emplace();
    for (int index = 1; index <= 15; ++index) f.row.connectedPlayers->push_back("Name " + std::to_string(index));
    f.selected();
    for (const auto &[width, height]: {std::pair{850, 700}, {1280, 720}, {1280, 900}, {1920, 1080}}) {
        f.video.screen = ScreenParameters(width, height, 24, 24, 0, false);
        const float scale = std::min(1.35f, std::min(float(width) / 850, float(height) / 700));
        const int tx = (width - int(850 * scale)) / 2, ty = (height - int(700 * scale)) / 2;
        const auto click = [&](int x, int y) {
            f.click(tx + int(x * scale), ty + int(y * scale));
            f.click(tx + int(x * scale), ty + int(y * scale), false);
        };
        const auto wheel = [&](int x, int y, int delta) {
            menu.mouseWheelEvent(MouseWheelEvent(tx + int(x * scale), ty + int(y * scale), 0, delta));
        };
        menu.focus = 0;
        menu.browserRosterScroll = 0;
        click(780, 124);
        wheel(780, 124, -5);
        D6R_REQUIRE_EQ(0, menu.focus);
        D6R_REQUIRE_EQ(0, menu.browserRosterScroll);
        click(550, 221); // Former heading height is now part of the viewport.
        D6R_REQUIRE_EQ(8, menu.focus);
        wheel(550, 221, -10);
        f.draw();
        D6R_REQUIRE(f.fill(429, 134, 381, 94, Color::WHITE) && f.frame(427, 134, 385, 96, 2));
        D6R_REQUIRE(!f.text("Connected players") && !f.text("15 connected"));
        D6R_REQUIRE(!f.text("Name 10") && f.text("Name 11") && f.text("Name 15"));
        const auto &footer = reviewTextQuad(f, "11–15 / 15");
        D6R_REQUIRE_EQ(810.0f, footer.vertices[2].x);
        D6R_REQUIRE_EQ(116.0f, footer.vertices[0].y);
        D6R_REQUIRE_EQ(132.0f, footer.vertices[2].y);
        for (const auto &label: {"Name 11", "Name 15"}) {
            const auto &name = reviewTextQuad(f, label);
            D6R_REQUIRE(name.vertices[0].y >= 134 && name.vertices[2].y <= 228);
        }
        f.key(SDLK_RETURN);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser && !menu.browserFocusEnabled(1));
        D6R_REQUIRE_EQ(f.row.id, menu.selectedListing);
        D6R_REQUIRE_EQ(0, menu.browserScroll);
    }
}

D6R_TEST_CASE("NET-10 single-page pagination is absent from drawing pointer and traversal; multi-page group persists") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    f.selected();
    const auto noPaging = [&] {
        f.draw(); D6R_REQUIRE(!f.text("Sessions listed"));
        D6R_REQUIRE(!f.text("Previous page") && !f.text("Next page") && !f.text("Page 1"));
        D6R_REQUIRE(!menu.browserFocusEnabled(4) && !menu.browserFocusEnabled(5));
    };
    noPaging();
    f.click(100, 80); f.click(100, 80, false);
    f.click(600, 80); f.click(600, 80, false); D6R_REQUIRE_EQ(0, menu.focus);
    D6R_REQUIRE(!menu.browser.loading()); D6R_REQUIRE_EQ(f.row.id, menu.selectedListing);
    for (int expected: {1, 3, 6, 2, 0}) { f.key(SDLK_TAB); D6R_REQUIRE_EQ(expected, menu.focus); }
    for (int expected: {2, 6, 3, 1, 0}) {
        menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
        D6R_REQUIRE_EQ(expected, menu.focus);
    }
    ReviewController controller(f);
    controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_RIGHT); D6R_REQUIRE_EQ(1, menu.focus);
    f.deliver({true, {f.row}, "next-page"}); menu.focus = 0; f.draw();
    D6R_REQUIRE(f.text("Page 1") && f.text("Previous page") && f.text("Next page"));
    D6R_REQUIRE(f.frame(32, 72, 250, 24, 1) && f.raisedBevel(568, 72, 250, 24));
    D6R_REQUIRE(!menu.browserFocusEnabled(4) && menu.browserFocusEnabled(5));
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(5, menu.focus);
    // Actual navigation updates the bounded cursor stack; promise responses avoid a live backend.
    menu.activate(); f.deliver({true, {f.row}, "last-page"});
    D6R_REQUIRE(f.text("Page 2") && menu.browserFocusEnabled(4) && menu.browserFocusEnabled(5));
    menu.focus = 5; menu.activate(); f.deliver({true, {f.row}, {}});
    D6R_REQUIRE(f.text("Page 3") && f.text("Previous page") && f.text("Next page"));
    D6R_REQUIRE(menu.browserFocusEnabled(4) && !menu.browserFocusEnabled(5));
    menu.focus = 4; menu.activate(); f.deliver({true, {f.row}, {}});
    D6R_REQUIRE(f.text("Page 2") && f.text("Previous page") && f.text("Next page"));
    menu.focus = 4; menu.activate(); f.deliver({true, {f.row}, {}}); noPaging();
    // A refresh can remove the last forward direction and normalize hidden focus.
    f.deliver({true, {f.row}, "next-page"}); menu.focus = 5;
    f.deliver({true, {f.row}, {}}); noPaging(); D6R_REQUIRE_EQ(0, menu.focus);
}

D6R_TEST_CASE("NET-10 lowered paging has complete scaled targets and preserves both traversal directions") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    ReviewController controller(f);
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        const float scale = std::min(1.35f, std::min(float(size.first) / 850, float(size.second) / 700));
        const int tx = (size.first - int(850 * scale)) / 2, ty = (size.second - int(700 * scale)) / 2;
        const auto reset = [&] {
            menu.browser.cursors = {""}; menu.browser.cursor = "page-two";
            f.deliver({true, {f.row}, "page-three"});
            menu.selectedListing = f.row.id; menu.focus = 0; menu.pointerHeld = false;
        };
        reset(); f.draw();
        D6R_REQUIRE(f.raisedBevel(32, 72, 250, 24) && f.raisedBevel(568, 72, 250, 24));
        D6R_REQUIRE(!f.frame(28, 68, 252, 24, 1) && !f.frame(560, 68, 256, 24, 1));
        D6R_REQUIRE(f.fill(32, 32, 250, 32, Color(192)));
        const auto buttonFill = [&](int x, int y) {
            return std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
                return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color(192)
                    && quad.vertices[0].x == x && quad.vertices[0].y == y;
            });
        };
        const auto footer = buttonFill(32, 32), paging = buttonFill(32, 72);
        D6R_REQUIRE(footer != f.recorder.quads.end() && paging != f.recorder.quads.end());
        D6R_REQUIRE_EQ(8.0f, paging->vertices[0].y - footer->vertices[2].y);
        D6R_REQUIRE(f.text("Page 2"));
        for (const auto &quad: f.recorder.quads) for (const auto &entry: f.font.fontCache.entryList)
            if (entry.texture == quad.material.getTexture() && entry.text == "Page 2") {
                D6R_REQUIRE_EQ(76.0f, quad.vertices[0].y);
                D6R_REQUIRE(quad.vertices[0].x > 284 && quad.vertices[2].x < 566);
            }
        for (int expected: {4, 5, 1, 3, 6, 2, 0}) { f.key(SDLK_TAB); D6R_REQUIRE_EQ(expected, menu.focus); }
        for (int expected: {2, 6, 3, 1, 5, 4, 0}) {
            menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
            D6R_REQUIRE_EQ(expected, menu.focus);
        }
        for (int expected: {4, 5, 1, 3, 6, 2, 0}) {
            controller.pulse(menu.focus == 0 ? SDL_CONTROLLER_BUTTON_DPAD_RIGHT : SDL_CONTROLLER_BUTTON_DPAD_DOWN);
            D6R_REQUIRE_EQ(expected, menu.focus);
        }
        for (int expected: {2, 6, 3, 1, 5, 4, 0}) {
            controller.pulse(menu.focus == 0 ? SDL_CONTROLLER_BUTTON_DPAD_LEFT : SDL_CONTROLLER_BUTTON_DPAD_UP);
            D6R_REQUIRE_EQ(expected, menu.focus);
        }
        for (int x: {33, 281, 569, 817}) for (int y: {73, 95}) {
            reset(); f.click(tx + int(x * scale), ty + int(y * scale));
            D6R_REQUIRE(menu.browser.loading());
            D6R_REQUIRE_EQ(x < 568 ? std::size_t(1) : std::size_t(3), menu.browser.pageNumber());
            D6R_REQUIRE(menu.selectedListing.empty());
        }
        for (const auto &point: {std::pair{100, 100}, std::pair{600, 120}, std::pair{100, 69},
                                std::pair{422, 84}, std::pair{565, 84}, std::pair{821, 84}, std::pair{31, 84}}) {
            reset(); f.click(tx + int(point.first * scale), ty + int(point.second * scale));
            D6R_REQUIRE(!menu.browser.loading()); D6R_REQUIRE_EQ(0, menu.focus);
            D6R_REQUIRE_EQ(f.row.id, menu.selectedListing);
        }
    }
}

D6R_TEST_CASE("NET-10 named results wrap full text and preserve identity through refresh and fallback") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    f.row.sessionName = std::string(25, 'k') + u8"é" + std::string(37, 'x');
    auto duplicate = f.row;
    duplicate.id = std::string(32, 'c'); duplicate.sessionId = Client::directorySessionId(89);
    duplicate.endpoint = {"192.168.1.25", 27660};
    auto unnamed = f.row;
    unnamed.id = std::string(32, 'd'); unnamed.sessionId = Client::directorySessionId(91);
    unnamed.endpoint = {"192.168.1.26", 28660}; unnamed.sessionName.reset();
    menu.setBrowserSelection(f.row);
    f.deliver({true, {f.row, duplicate, unnamed}, {}});
    const auto detail = "Session name: " + *f.row.sessionName;
    const auto first = detail.substr(0, 48); // 47 code points, including é.
    const auto last = detail.substr(48);
    const auto label = "> " + f.row.sessionName->substr(0, 28) + "…";
    D6R_REQUIRE(f.text(first) && f.text(last) && f.text(label));
    D6R_REQUIRE(reviewTextQuad(f, label).vertices[2].x <= 286);
    D6R_REQUIRE(f.text("  192.168.1.26:28660") && f.text("Endpoint: 192.168.1.24:26660"));
    D6R_REQUIRE(f.text("Session: " + f.row.sessionId) && menu.browserFocusEnabled(1));
    std::promise<Client::DirectoryPage> pending;
    menu.browser.pending = pending.get_future();
    f.draw();
    D6R_REQUIRE(f.text(first) && f.text("Unconfirmed") && !menu.browserFocusEnabled(1));
    pending.set_value({true, {duplicate, f.row, unnamed}, {}});
    menu.update(0);
    D6R_REQUIRE_EQ(f.row.id, menu.selectedListing);
    f.draw(); D6R_REQUIRE(f.text("Endpoint: 192.168.1.24:26660"));
    menu.browser.received -= std::chrono::seconds(31);
    f.draw(); D6R_REQUIRE(f.text(first) && f.text("Unconfirmed") && !menu.browserFocusEnabled(1));
    f.deliver({}); D6R_REQUIRE(!f.text(first) && !f.text(label) && !menu.browserFocusEnabled(1));
    auto fallback = f.row; fallback.sessionName.reset();
    f.deliver({true, {duplicate, fallback}, {}});
    D6R_REQUIRE(f.text("> 192.168.1.24:26660") && !f.text(first));
    menu.joinSelected();
    D6R_REQUIRE(menu.browserSelection && menu.browserSelection->id == f.row.id);
    D6R_REQUIRE_EQ(f.row.sessionId, menu.browserSelection->sessionId);
    D6R_REQUIRE_EQ(f.row.endpoint.host, menu.address);
    D6R_REQUIRE_EQ(std::to_string(f.row.endpoint.port), menu.port);
    menu.setupScreen = NetworkMenu::SetupScreen::Browser;
    f.deliver({true, {duplicate}, {}});
    D6R_REQUIRE(!f.text(first) && !menu.browserFocusEnabled(1));
    f.deliver({true, {}, {}});
    D6R_REQUIRE(!f.text(first) && !f.text(label));

    // At 47 columns the continuation is all BOM characters. On SDL_ttf
    // builds that report no surface, the other details still render.
    std::string noGlyphSuffix;
    for (int i = 0; i < 10; ++i) noGlyphSuffix += u8"\ufeff";
    f.row.sessionName = std::string(33, 'k') + noGlyphSuffix;
    f.selected();
    D6R_REQUIRE(menu.selectedBrowserListing()->sessionName == f.row.sessionName);
    D6R_REQUIRE(f.text("Session name: " + std::string(33, 'k')) && f.text("Endpoint: 192.168.1.24:26660"));
}

D6R_TEST_CASE("NET-10 failure hides cached rows and details rejects every browser join and recovers identity only") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    ReviewController controller(f);
    f.selected(); f.deliver({});
    const std::string error = "Directory unavailable. Direct connection and local play are still available.";
    const auto details = [&] {
        return f.text("Session: " + f.row.sessionId) && f.text("Mode: Predator") && f.text("Protection: Password");
    };
    D6R_REQUIRE(f.text(error)); D6R_REQUIRE_EQ(2, menu.focus);
    D6R_REQUIRE_EQ(f.row.id, menu.selectedListing); // Retained internally, not rendered or interactive.
    D6R_REQUIRE_EQ(std::size_t(1), menu.browser.result().listings.size());
    D6R_REQUIRE(!menu.browserFocusEnabled(0) && !menu.browserFocusEnabled(1));
    D6R_REQUIRE(f.text("Session / endpoint") && !f.text("Restricted") && !f.text("Round 1"));
    for (const auto &draw: f.recorder.draws) for (const auto &entry: f.font.fontCache.entryList) {
        if (entry.texture != draw.material.getTexture()) continue;
        D6R_REQUIRE(entry.text.find(f.row.sessionId) == std::string::npos);
        D6R_REQUIRE(entry.text.find(f.row.endpoint.host) == std::string::npos);
        D6R_REQUIRE(entry.text.find("Predator") == std::string::npos);
        D6R_REQUIRE(entry.text.find("Protection:") == std::string::npos);
    }
    f.click(100, 474); D6R_REQUIRE_EQ(2, menu.focus);
    menu.selectBrowserRow(1); D6R_REQUIRE_EQ(f.row.id, menu.selectedListing);
    menu.browserScroll = 1; menu.mouseWheelEvent(MouseWheelEvent(100, 474, 0, 1));
    D6R_REQUIRE_EQ(1, menu.browserScroll); menu.browserScroll = 0;
    for (int focus: {0, 1}) {
        menu.focus = focus; f.key(SDLK_RETURN);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
        controller.pulse(SDL_CONTROLLER_BUTTON_A);
        // Update normalizes unreachable disabled focus to a valid footer action.
        // Confirm may refresh or open independent direct setup, never a browser-selected join.
        D6R_REQUIRE(!menu.browserSelection && !menu.joinFromBrowser);
        D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
        menu.setupScreen = NetworkMenu::SetupScreen::Browser;
        f.deliver({});
    }
    f.click(100, 40); menu.joinSelected();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    menu.focus = 2;
    for (int expected: {3, 6, 2}) { f.key(SDLK_TAB); D6R_REQUIRE_EQ(expected, menu.focus); }
    // Loading a retry must not expose cached identity or enable joining before success.
    std::promise<Client::DirectoryPage> retry; menu.browser.pending = retry.get_future(); f.draw();
    D6R_REQUIRE(!details() && !menu.browserFocusEnabled(0) && !menu.browserFocusEnabled(1));
    retry.set_value({true, {f.row}, {}}); menu.update(0); f.draw();
    D6R_REQUIRE_EQ(f.row.id, menu.selectedListing); D6R_REQUIRE(menu.browserFocusEnabled(1));
    D6R_REQUIRE(details() && f.text("Restricted") && f.text("Round 1"));
    f.deliver({}); auto other = f.row; other.id = std::string(32, 'c'); other.sessionId = other.id;
    f.deliver({true, {other}, {}});
    D6R_REQUIRE_EQ(f.row.id, menu.selectedListing); D6R_REQUIRE(!menu.browserFocusEnabled(1));
    D6R_REQUIRE(f.text("Session is no longer listed. Refresh and reselect."));
    f.selected(); menu.browser.received -= std::chrono::seconds(31); f.draw();
    D6R_REQUIRE(details() && f.text("Unconfirmed") && f.text("Round 1"));
    D6R_REQUIRE(menu.browserFocusEnabled(0) && !menu.browserFocusEnabled(1));
    menu.joinSelected(); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    f.deliver({}); menu.focus = 3; menu.activate();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join);
    D6R_REQUIRE(!menu.browserSelection.has_value() && !menu.joinFromBrowser);
}

D6R_TEST_CASE("NET-10 empty and initial error retain headings and subdued inline status inside white bodies at desktop scales") {
    BrowserPresentationFixture f;
    const std::string empty = "No active sessions listed. You can host a session or connect directly.";
    const std::string error = "Directory unavailable. Direct connection and local play are still available.";
    for (const auto &size: {std::pair{850,700}, std::pair{1280,720}, std::pair{1920,1080}}) {
        f.video.screen = ScreenParameters(size.first,size.second,24,24,0,false);
        for (bool available: {true, false}) {
            f.menu.focus = 0; f.deliver({available, {}, {}});
            const auto &message = available ? empty : error;
            D6R_REQUIRE(f.text(message) && !f.text(available ? error : empty));
            D6R_REQUIRE(!f.text("A listing does not guarantee reachability."));
            D6R_REQUIRE(!f.fill(28,200,794,310,Color(192)));
            D6R_REQUIRE(f.fill(32,248,786,242,Color::WHITE));
            D6R_REQUIRE(f.frame(32,108,786,128,1));
            D6R_REQUIRE(f.fill(32,490,786,20,Color(170)));
            const std::pair<const char *, float> headings[] = {{"Session / endpoint", 34}, {"Mode", 286},
                {"Hosting", 418}, {"Players", 530}, {"Phase", 602}, {"Access", 702}};
            for (const auto &[heading, x]: headings) {
                const auto &quad = reviewTextQuad(f, heading);
                D6R_REQUIRE_EQ(x, quad.vertices[0].x);
                D6R_REQUIRE_EQ(494.0f, quad.vertices[0].y);
            }
            D6R_REQUIRE(!f.text("Admission"));
            D6R_REQUIRE_EQ(2, f.menu.focus); D6R_REQUIRE(f.frame(704,516,116,28,2));
            D6R_REQUIRE(!f.text("Page 1") && !f.text("Sessions listed"));
            unsigned count = 0;
            for (const auto &quad: f.recorder.quads) {
                const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                    [&](const auto &entry) { return entry.texture == quad.material.getTexture() && entry.text == message; });
                if (entry == f.font.fontCache.entryList.end()) continue;
                ++count; D6R_REQUIRE(quad.material.getColor() == Color(89)); // #595959 on white.
                D6R_REQUIRE(quad.vertices[0].x == 40 && quad.vertices[2].x <= 814);
                D6R_REQUIRE(quad.vertices[0].y == 470 && quad.vertices[2].y < 490);
                D6R_REQUIRE(std::abs(quad.vertices[2].y - quad.vertices[0].y) == 16);
                // View transform places the same complete line inside the physical list at each scale.
                const auto left = quad.view * Vector(32,248); const auto right = quad.view * Vector(818,490);
                for (unsigned i: {0u,2u}) {
                    const auto point = quad.view * quad.vertices[i];
                    D6R_REQUIRE(point.x >= left.x && point.x <= right.x);
                    D6R_REQUIRE(point.y >= left.y && point.y <= right.y);
                    D6R_REQUIRE(point.x >= 0 && point.x <= size.first && point.y >= 0 && point.y <= size.second);
                }
            }
            D6R_REQUIRE_EQ(1u, count);
            // The body has only its inset boundary, white fill, and status text:
            // no row fill/selection, internal dividers, scrollbar, or action/focus frame.
            for (const auto &quad: f.recorder.quads) {
                if (quad.material.getTexture() != Texture{}) continue;
                if (quad.vertices[0].x >= 32 && quad.vertices[0].y >= 248
                        && quad.vertices[2].x <= 818 && quad.vertices[2].y <= 490)
                    D6R_REQUIRE(quad.material.getColor() == Color::WHITE);
            }
            for (const auto &frame: f.recorder.frames)
                D6R_REQUIRE(frame.position.x < 30 || frame.position.x >= 820
                    || frame.position.y < 246 || frame.position.y >= 492);
            for (const auto &line: f.recorder.lines) {
                const auto interior = [](const Vector &point) {
                    return point.x > 34 && point.x < 815 && point.y > 250 && point.y < 487;
                };
                D6R_REQUIRE(!interior(line.start) && !interior(line.end));
            }
        }
    }
    // Initial loading keeps the existing status allocation and table geometry, without false empty/error.
    std::promise<Client::DirectoryPage> pending; f.menu.browser.pending = pending.get_future(); f.draw();
    D6R_REQUIRE(f.text("Loading sessions...") && f.text("Session / endpoint"));
    D6R_REQUIRE(!f.text(empty) && !f.text(error)); pending.set_value({}); f.menu.update(0);
}

D6R_TEST_CASE("NET-10 empty and unavailable body status cannot acquire pointer keyboard or controller selection") {
    BrowserPresentationFixture f;
    ReviewController controller(f);
    for (bool available: {true, false}) {
        f.menu.focus = 0;
        f.deliver({available, {}, {}});
        auto &menu = f.menu;
        D6R_REQUIRE_EQ(2, menu.focus);
        D6R_REQUIRE(!menu.browserFocusEnabled(0) && !menu.browserFocusEnabled(1));
        for (const auto &point: {std::pair{40,474}, std::pair{400,474}, std::pair{800,220}, std::pair{100,500}}) {
            menu.mouseMotionEvent(MouseMotionEvent(point.first, point.second, 0, 0, 0));
            f.click(point.first, point.second); f.click(point.first, point.second, false);
            menu.mouseButtonEvent(MouseButtonEvent(point.first, point.second, SysEvent::MouseButton::LEFT,
                SysEvent::ButtonState::PRESSED, true));
            f.click(point.first, point.second, false);
            menu.mouseWheelEvent(MouseWheelEvent(point.first, point.second, 0, -1));
            D6R_REQUIRE_EQ(2, menu.focus); D6R_REQUIRE(menu.selectedListing.empty());
            D6R_REQUIRE_EQ(0, menu.browserScroll); D6R_REQUIRE(!menu.browser.loading());
            D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
            D6R_REQUIRE(!menu.browserSelection && !menu.joinFromBrowser);
        }
        for (int expected: {3,6,2}) { f.key(SDLK_TAB); D6R_REQUIRE_EQ(expected, menu.focus); }
        for (int expected: {6,3,2}) {
            menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
            D6R_REQUIRE_EQ(expected, menu.focus);
        }
        for (int expected: {3,6,2}) {
            controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN); D6R_REQUIRE_EQ(expected, menu.focus);
        }
        menu.selectBrowserRow(1); menu.joinSelected();
        D6R_REQUIRE(menu.selectedListing.empty()); D6R_REQUIRE(!menu.browserSelection);
        D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
    }
}

D6R_TEST_CASE("NET-ENTRY modal geometry navigation controller and runtime-unavailable recovery") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    int backdropCalls = 0;
    menu.renderMainMenu = [&] { ++backdropCalls; };
    const auto enter = [&] {
        f.pushFreshContext();
        menu.setupScreen = NetworkMenu::SetupScreen::Entry; menu.focus = 0;
    };
    const auto entryCaptions = [&] {
        std::vector<std::string> captions;
        for (const auto &quad: f.recorder.quads)
            for (const auto &entry: f.font.fontCache.entryList)
                if (entry.texture == quad.material.getTexture()) captions.push_back(entry.text);
        return captions;
    };
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        const float scale = std::min(1.35f, std::min(float(size.first) / 850, float(size.second) / 700));
        const int tx = (size.first - int(850 * scale)) / 2, ty = (size.second - int(700 * scale)) / 2;
        const auto click = [&](int x, int y) { f.click(tx + int(x * scale), ty + int(y * scale)); };
        enter();
        f.draw();
        D6R_REQUIRE(std::any_of(f.recorder.quads.begin(), f.recorder.quads.end(), [](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color(192)
                && quad.vertices[0].x == 235 && quad.vertices[0].y == 245
                && quad.vertices[2].x == 615 && quad.vertices[2].y == 455;
        }));
        D6R_REQUIRE(f.frame(273, 379, 304, 36, 2));
        D6R_REQUIRE(entryCaptions() == (std::vector<std::string>{"NETWORK PLAY", "Host", "Join", "Back"}));
        D6R_REQUIRE(!f.frame(273, 334, 304, 36, 2) && !f.frame(273, 289, 304, 36, 2));
        click(425, 270); D6R_REQUIRE_EQ(0, menu.focus);
        D6R_REQUIRE(!f.text("Directory or direct address"));
        D6R_REQUIRE(!f.text("Use the same supported release and gameplay content"));
        D6R_REQUIRE(!f.text("Browse sessions") && !f.text("Direct connect"));
        click(100, 45); f.key(SDLK_F1); f.key(SDLK_F2); f.key(SDLK_F3);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Entry);
        D6R_REQUIRE_EQ(0, menu.focus);
        menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
        D6R_REQUIRE_EQ(2, menu.focus);
        f.key(SDLK_TAB); D6R_REQUIRE_EQ(0, menu.focus);
        click(425, 395); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host);
        D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
        f.key(SDLK_TAB); f.key(SDLK_RETURN);
        D6R_REQUIRE(menu.hostAddressSelectorOpen);
        f.key(SDLK_ESCAPE);
        D6R_REQUIRE(!menu.hostAddressSelectorOpen && !menu.isClosed());
        f.key(SDLK_ESCAPE); D6R_REQUIRE(menu.isClosed());
        enter();
        click(425, 350); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
        D6R_REQUIRE(menu.browser.pending.valid()); // Original current-listings request.
        menu.browser.pending.wait(); menu.browser.update(); // Unchannelled fixture: directory unavailable.
        D6R_REQUIRE(!menu.browser.result().available);
        menu.focus = 3; menu.activate();
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join);
        D6R_REQUIRE(!menu.browserSelection && !menu.joinFromBrowser);
        menu.back(); D6R_REQUIRE(menu.isClosed());
        enter();
        menu.entryRuntimeAvailable = false; menu.pointerHeld = false;
        f.draw();
        D6R_REQUIRE(entryCaptions() == (std::vector<std::string>{
            "NETWORK PLAY", "Host", "Join", "Back", "Network runtime unavailable"}));
        click(425, 395); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Entry);
        click(425, 350); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Entry);
        click(425, 305); D6R_REQUIRE(menu.isClosed());
        menu.entryRuntimeAvailable = true;
    }
    D6R_REQUIRE_EQ(6, backdropCalls);
    enter();
    ReviewController controller(f);
    controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_UP); D6R_REQUIRE_EQ(2, menu.focus);
    controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN); D6R_REQUIRE_EQ(0, menu.focus);
    controller.pulse(SDL_CONTROLLER_BUTTON_A); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host);
    controller.pulse(SDL_CONTROLLER_BUTTON_B); D6R_REQUIRE(menu.isClosed());
    enter();
    controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN); D6R_REQUIRE_EQ(1, menu.focus);
    controller.pulse(SDL_CONTROLLER_BUTTON_A); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    controller.pulse(SDL_CONTROLLER_BUTTON_B); D6R_REQUIRE(menu.isClosed());
}

D6R_TEST_CASE("NET-ENTRY actual main menu backdrop and context dispatch isolate local actions and retain return state") {
    char name[] = "network-modal-context-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    auto &main = *application.menu;
    Context::push(main);
    struct PopContexts { ~PopContexts() { while (Context::exists()) Context::pop(); } } pop;
    const auto key = [&](SDL_Keycode value) {
        application.keyEvent(Context::getCurrent(), KeyPressEvent(value, SysEvent::ButtonState::PRESSED, 0));
        application.keyEvent(Context::getCurrent(), KeyPressEvent(value, SysEvent::ButtonState::RELEASED, 0));
    };
    const auto click = [&](int x, int y) {
        const int px = main.menuTranslationX + int(x * main.menuScale);
        const int py = main.menuTranslationY + int(y * main.menuScale);
        for (bool down: {true, false}) application.mouseButtonEvent(Context::getCurrent(),
            MouseButtonEvent(px, py, SysEvent::MouseButton::LEFT,
                down ? SysEvent::ButtonState::PRESSED : SysEvent::ButtonState::RELEASED, false));
    };
    main.roundsTextbox->setText("7"); main.applyRoundsTextbox();
    const auto players = main.playerListBox->size(), persons = main.personListBox->size();
    const auto mode = main.gameModeSwitch->currentValue();
    const auto checkRetained = [&] {
        D6R_REQUIRE_EQ(players, main.playerListBox->size()); D6R_REQUIRE_EQ(persons, main.personListBox->size());
        D6R_REQUIRE_EQ(std::string("7"), main.roundsTextbox->getText());
        D6R_REQUIRE_EQ(7, application.gameSettings.getMaxRounds());
        D6R_REQUIRE(main.gameModeSwitch->currentValue() == mode);
    };
    key(SDLK_F2);
    auto &menu = *main.networkMenu;
    D6R_REQUIRE(Context::getCurrent().is(menu)); D6R_REQUIRE_EQ(0, menu.focus);
    menu.render(); // Actual Menu::render callback, not a replica or captured screenshot.
    key(SDLK_F1); key(SDLK_F2); key(SDLK_F3);
    for (int x: {100, 300, 500, 700}) click(x, 45);
    application.textInputEvent(Context::getCurrent(), TextInputEvent("blocked"));
    D6R_REQUIRE(Context::getCurrent().is(menu)); D6R_REQUIRE(!menu.isClosed()); checkRetained();
    key(SDLK_ESCAPE); D6R_REQUIRE(menu.isClosed()); Context::pop(); checkRetained();
    click(300, 45); D6R_REQUIRE(Context::getCurrent().is(menu)); D6R_REQUIRE_EQ(0, menu.focus);
    menu.focus = 2; key(SDLK_SPACE); D6R_REQUIRE(menu.isClosed()); Context::pop(); checkRetained();
    key(SDLK_F2); key(SDLK_RETURN); // Editable Host, not startup.
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host);
    key(SDLK_ESCAPE); D6R_REQUIRE(menu.isClosed()); Context::pop();
    D6R_REQUIRE(Context::getCurrent().is(main)); checkRetained();

    main.roundsTextbox->setText("0"); main.applyRoundsTextbox();
    const auto focusRounds = [&] {
        click(main.roundsTextbox->getX() + 8, main.roundsTextbox->getY() - 8);
        D6R_REQUIRE(main.roundsTextbox->isFocused());
    };
    focusRounds();
    application.textInputEvent(main, TextInputEvent("7"));
    click(24, 674); // Clicking away from nonempty text does not apply the draft.
    D6R_REQUIRE(!main.roundsTextbox->isFocused());
    const auto checkDraft = [&] {
        D6R_REQUIRE_EQ(std::string("7"), main.roundsTextbox->getText());
        D6R_REQUIRE_EQ(0, application.gameSettings.getMaxRounds());
    };
    checkDraft();
    for (bool browser : {false, true}) {
        key(SDLK_F2);
        D6R_REQUIRE(menu.isCurrent() && menu.setupScreen == NetworkMenu::SetupScreen::Entry && menu.focus == 0);
        menu.render();
        if (browser) {
            click(425, 352);
            D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
        }
        checkDraft();
        if (browser) click(693, 48); else click(425, 305);
        D6R_REQUIRE(menu.isClosed()); Context::pop();
        D6R_REQUIRE(main.isCurrent());
        checkDraft();
    }
    focusRounds(); key(SDLK_RETURN);
    checkRetained(); // The usual Enter action, not the Network round trip, applied 7.

    key(SDLK_F2);
    D6R_REQUIRE(menu.isCurrent());
    key(SDLK_BACKQUOTE); D6R_REQUIRE(application.console.isActive());
    application.textInputEvent(menu, TextInputEvent("rounds 9"));
    key(SDLK_RETURN);
    key(SDLK_BACKQUOTE); D6R_REQUIRE(!application.console.isActive());
    D6R_REQUIRE_EQ(9, application.gameSettings.getMaxRounds());
    click(425, 305);
    D6R_REQUIRE(menu.isClosed()); Context::pop();
    D6R_REQUIRE(main.isCurrent());
    D6R_REQUIRE_EQ(std::string("9"), main.roundsTextbox->getText());
    focusRounds(); key(SDLK_RETURN);
    D6R_REQUIRE_EQ(9, application.gameSettings.getMaxRounds()); // A clean field cannot reapply the old 7.
}

D6R_TEST_CASE("Confirmed guest departure keeps pending delivery inert and never renders entry") {
    using Journey = Client::NetworkJourney;
    using Phase = Network::Replication::Phase;
    using Confirmation = NetworkMenu::Confirmation;
    ReviewMenuFixture f;
    auto &menu = f.menu;
    int mainBackdropCalls = 0;
    menu.renderMainMenu = [&] { ++mainBackdropCalls; };
    for (auto journey: {Journey::Lobby, Journey::Match, Journey::Summary, Journey::Reconnecting}) {
        menu.open(menu.localPlayers, {}, {}, {});
        menu.setupScreen = NetworkMenu::SetupScreen::Join;
        f.lobby(false);
        auto &snapshot = menu.runtime.current;
        snapshot.journey = menu.lastJourney = journey;
        if (journey == Journey::Match || journey == Journey::Reconnecting)
            snapshot.canonical->phase = Phase::ActiveRound;
        else if (journey == Journey::Summary) snapshot.canonical->phase = Phase::FinalSummary;
        f.draw();
        const auto openConfirmation = [&] {
            f.key(SDLK_ESCAPE);
            if (journey == Journey::Lobby) {
                D6R_REQUIRE(menu.confirmation == Confirmation::None && !menu.isClosed());
                D6R_REQUIRE_EQ(3, menu.focus); // Escape focuses Leave, not the dialog.
                f.key(SDLK_RETURN);
            }
            D6R_REQUIRE(menu.confirmation == Confirmation::Leave);
            f.draw();
            if (journey == Journey::Lobby || journey == Journey::Summary)
                D6R_REQUIRE(f.text("Your players will be removed and you will return to the main menu."));
        };
        openConfirmation();
        f.key(SDLK_ESCAPE);
        D6R_REQUIRE(menu.confirmation == Confirmation::None && !menu.isClosed());
        D6R_REQUIRE(snapshot.journey == journey && menu.runtime.pendingGuestCommands.empty());
        f.draw();
        openConfirmation();
        menu.password = "synthetic-review-only";
        menu.update(0); f.draw(); // Release and render before Confirm.
        f.key(SDLK_RETURN);
        D6R_REQUIRE(!menu.isClosed() && menu.password.empty());
        D6R_REQUIRE(snapshot.journey == Journey::Cancelling);
        D6R_REQUIRE_EQ(1u, menu.runtime.pendingGuestCommands.size());
        const auto leave = Network::Lifecycle::deserializeParticipantAction(menu.runtime.pendingGuestCommands.front());
        D6R_REQUIRE(leave && leave->kind == Network::Lifecycle::ParticipantActionKind::Leave);
        menu.update(0);
        D6R_REQUIRE(!menu.isClosed()); // Cancellation of delivery would strand the guest on the host.

        // Guest worker finishes just before Application renders, not in menu.update().
        snapshot = {};
        f.key(SDLK_ESCAPE); f.key(SDLK_RETURN); f.click(425, 395);
        f.draw();
        D6R_REQUIRE_EQ(0, mainBackdropCalls);
        D6R_REQUIRE(f.text("Leaving session…") && !f.text("Host") && !f.text("Join"));
        D6R_REQUIRE_EQ(1u, menu.runtime.pendingGuestCommands.size());
        menu.update(0);
        D6R_REQUIRE(menu.isClosed());
        Context::pop();
        D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
        D6R_REQUIRE(!menu.runtime.snapshot().canonical);
    }
}

D6R_TEST_CASE("Direct failure and host-ended screens close to main menu without replacing recovery actions") {
    using Journey = Client::NetworkJourney;
    ReviewMenuFixture f;
    auto &menu = f.menu;
    for (auto journey: {Journey::Failure, Journey::HostEnded}) for (bool pointer: {false, true}) {
        f.pushFreshContext();
        menu.setupScreen = NetworkMenu::SetupScreen::Join;
        menu.runtime.current.journey = journey;
        menu.focus = 0;
        menu.password = "synthetic-review-only";
        if (journey == Journey::HostEnded) {
            // An armed Leave from the previous screen must not obscure NET-09.
            menu.renderingJourney = Journey::Lobby;
            menu.showConfirmation(NetworkMenu::Confirmation::Leave);
            menu.confirmationInputArmed = true;
            f.key(SDLK_RETURN);
            D6R_REQUIRE(!menu.isClosed() && menu.runtime.pendingGuestCommands.empty());
        }
        f.draw();
        D6R_REQUIRE(f.text("Return to main menu") && !f.text("Return to browser"));
        D6R_REQUIRE_EQ(journey == Journey::Failure, f.text("Edit setup"));
        if (pointer) f.click(journey == Journey::Failure ? 686 : 425, journey == Journey::Failure ? 285 : 260);
        else f.key(SDLK_ESCAPE);
        D6R_REQUIRE(menu.isClosed());
        Context::pop();
        D6R_REQUIRE(menu.password.empty() && menu.runtime.snapshot().journey == Journey::Inactive);
    }
}

D6R_TEST_CASE("Failure supersedes an armed network departure and does not inherit its input") {
    using Journey = Client::NetworkJourney;
    using Confirmation = NetworkMenu::Confirmation;
    ReviewMenuFixture f;
    auto &menu = f.menu;
    for (bool host : {false, true}) for (bool afterDispatch : {false, true}) {
        f.pushFreshContext();
        f.lobby(host);
        menu.setupScreen = host ? NetworkMenu::SetupScreen::Host : NetworkMenu::SetupScreen::Join;
        menu.showConfirmation(host ? Confirmation::End : Confirmation::Leave);
        menu.update(0); f.draw();
        D6R_REQUIRE(menu.confirmationInputArmed);
        auto &state = menu.runtime.current;
        if (afterDispatch) {
            state.publicSession = host;
            f.key(SDLK_RETURN);
            D6R_REQUIRE(state.journey == Journey::Cancelling && menu.departure != Confirmation::None);
            f.draw(); // The last visible screen is now the inert status panel.
        }
        state.journey = Journey::Failure;
        state.failure = "The session cannot be restored.";
        state.retryBlockReason = Client::NetworkRetryBlockReason::TerminalReconnect;
        f.key(SDLK_RETURN);
        D6R_REQUIRE(state.journey == Journey::Failure);
        D6R_REQUIRE(!menu.runtime.pendingHostEnd);
        D6R_REQUIRE_EQ(afterDispatch ? 1u : 0u, menu.runtime.pendingGuestCommands.size());
        menu.update(0); // An already drawn confirmation cannot now activate Edit setup.
        f.key(SDLK_RETURN);
        D6R_REQUIRE(state.journey == Journey::Failure && menu.departure == Confirmation::None && !menu.isClosed());
        f.draw();
        D6R_REQUIRE(f.text("The session cannot be restored.") && f.text("Edit setup"));
        D6R_REQUIRE(!f.text("Leave session?") && !f.text("End session for everyone?"));
        f.key(SDLK_RETURN); // A fresh input on the rendered Failure retains Edit setup.
        D6R_REQUIRE(state.journey == Journey::Inactive && !menu.isClosed());
    }
}

D6R_TEST_CASE("Reconnect cannot dismiss a failure before rendering its contextual actions") {
    using Journey = Client::NetworkJourney;
    ReviewMenuFixture f;
    ReviewController controller(f);
    auto &menu = f.menu;
    for (auto button : {SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_BACK})
    for (bool browser : {false, true}) for (bool heldBeforeRender : {false, true}) {
        f.pushFreshContext();
        f.lobby(false);
        menu.setupScreen = NetworkMenu::SetupScreen::Join;
        menu.joinFromBrowser = browser;
        menu.runtime.current.journey = menu.lastJourney = Journey::Reconnecting;
        f.draw();
        D6R_REQUIRE(f.text("RECONNECTING"));
        menu.runtime.observeGuestRecovery(Network::Lifecycle::GuestJourney::ConnectionFailure, std::nullopt,
                                          Network::Lifecycle::ReconnectExpiredCopy);
        f.key(SDLK_ESCAPE);
        f.key(SDLK_RETURN);
        f.key(SDLK_TAB);
        f.click(686, 285);
        f.click(425, 285);
        D6R_REQUIRE(!menu.isClosed() && menu.runtime.snapshot().journey == Journey::Failure && menu.focus == 0);

        menu.update(0); // Observe Failure before the next render.
        controller.setButton(button, heldBeforeRender); // Also exercises an empty pre-render batch.
        f.draw();
        D6R_REQUIRE(f.text(browser ? "Return to browser" : "Return to main menu"));
        controller.setButton(button, true); // Fresh only if the pre-render batch did not see a press.
        if (heldBeforeRender) {
            menu.update(0);
            D6R_REQUIRE(!menu.isClosed() && menu.runtime.snapshot().journey == Journey::Failure);
            controller.setButton(button, false);
            controller.setButton(button, true); // Observe release and fresh press without an intervening update.
        }
        menu.update(0);
        if (browser) {
            D6R_REQUIRE(!menu.isClosed() && menu.setupScreen == NetworkMenu::SetupScreen::Browser);
            D6R_REQUIRE(menu.browser.requested != std::chrono::steady_clock::time_point{});
            D6R_REQUIRE(menu.runtime.snapshot().journey == Journey::Inactive);
        } else D6R_REQUIRE(menu.isClosed());
        controller.setButton(button, false);
    }
}

D6R_TEST_CASE("NET-ENTRY production SDL queue hands off entry release shortcuts pointers and return to the current context") {
    char name[] = "network-modal-queue-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    auto &main = *application.menu;
    Context::push(main);
    struct PopContexts { ~PopContexts() { while (Context::exists()) Context::pop(); } } pop;
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    const auto queueKey = [&](SDL_Keycode code, bool down = true, bool repeat = false) {
        SDL_Event event{};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
        event.key.keysym.sym = code;
        event.key.repeat = repeat;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event));
    };
    const auto queuePointer = [&](int x, int y, bool down) {
        const auto &screen = application.video->getScreen();
        float scale = main.menuScale;
        int tx = main.menuTranslationX, ty = main.menuTranslationY;
        if (Context::getCurrent().is(*main.networkMenu)) {
            scale = std::min(1.35f, std::min(float(screen.getClientWidth()) / 850, float(screen.getClientHeight()) / 700));
            tx = (screen.getClientWidth() - int(850 * scale)) / 2;
            ty = (screen.getClientHeight() - int(700 * scale)) / 2;
        }
        SDL_Event event{};
        event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        event.button.button = SDL_BUTTON_LEFT;
        event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
        event.button.x = tx + int(x * scale);
        event.button.y = screen.getClientHeight() - ty - int(y * scale);
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event));
    };
    const auto queued = [&] { return SDL_HasEvents(SDL_KEYDOWN, SDL_MOUSEBUTTONUP) == SDL_TRUE; };
    const auto frameEvents = [&] {
        // Select once, exactly as run() does; production processEvents must
        // stop at ownership transitions, not rely on a test re-fetch per event.
        application.processEvents(Context::getCurrent());
        auto &current = Context::getCurrent();
        if (current.isClosed()) Context::pop();
    };
    const auto initialDepth = Context::contextStack.size();
    main.roundsTextbox->setText("7"); main.applyRoundsTextbox();
    const auto players = main.playerListBox->size(), persons = main.personListBox->size();
    const auto mode = main.gameModeSwitch->currentValue();
    auto &menu = *main.networkMenu;
    const auto retained = [&] {
        D6R_REQUIRE_EQ(initialDepth + 1, Context::contextStack.size());
        D6R_REQUIRE(Context::getCurrent().is(menu)); D6R_REQUIRE(!menu.isClosed());
        D6R_REQUIRE_EQ(0, menu.focus);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Entry);
        D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
        D6R_REQUIRE_EQ(players, main.playerListBox->size()); D6R_REQUIRE_EQ(persons, main.personListBox->size());
        D6R_REQUIRE_EQ(std::string("7"), main.roundsTextbox->getText());
        D6R_REQUIRE(main.gameModeSwitch->currentValue() == mode);
    };

    queueKey(SDLK_F2); queueKey(SDLK_F2, false);
    for (int x: {100, 300, 500, 700}) { queuePointer(x, 45, true); queuePointer(x, 45, false); }
    queueKey(SDLK_F1); queueKey(SDLK_F1, false);
    queueKey(SDLK_F2); queueKey(SDLK_F2, false);
    frameEvents(); retained(); D6R_REQUIRE(queued()); // Entry must leave its release and remaining batch queued.
    frameEvents(); retained(); D6R_REQUIRE(!queued());
    D6R_REQUIRE(!application.input.isPressed(SDLK_F1) && !application.input.isPressed(SDLK_F2));

    // Actual GL readback of the unpressed Back control, not a saved screenshot
    // or manufactured menu. Compare this same control after ownership changes.
    auto &renderer = application.video->getRenderer();
    renderer.clearBuffers(); menu.render();
    const auto initialEntry = renderer.makeScreenshot();
    const auto &screen = application.video->getScreen();
    const float scale = std::min(1.35f, std::min(float(screen.getClientWidth()) / 850, float(screen.getClientHeight()) / 700));
    const int tx = (screen.getClientWidth() - int(850 * scale)) / 2;
    const int ty = (screen.getClientHeight() - int(700 * scale)) / 2;
    const int backLeft = tx + int(276 * scale), backRight = tx + int(573 * scale);
    const int backTop = screen.getClientHeight() - ty - int(321 * scale);
    const int backBottom = screen.getClientHeight() - ty - int(292 * scale);

    queueKey(SDLK_ESCAPE); queueKey(SDLK_ESCAPE, false);
    frameEvents(); D6R_REQUIRE(Context::getCurrent().is(main)); D6R_REQUIRE(queued());
    frameEvents(); D6R_REQUIRE_EQ(initialDepth, Context::contextStack.size());
    D6R_REQUIRE(!main.isClosed()); D6R_REQUIRE(!application.input.isPressed(SDLK_ESCAPE));

    // Pointer entry activates on release in the native GUI. A second release
    // in the same batch must go to the modal, not push it a second time.
    queuePointer(300, 45, true); queuePointer(300, 45, false); queuePointer(300, 45, false);
    queueKey(SDLK_F1); queueKey(SDLK_F1, false); queueKey(SDLK_F2); queueKey(SDLK_F2, false);
    frameEvents(); retained(); D6R_REQUIRE(queued());
    frameEvents(); retained(); D6R_REQUIRE(!queued()); D6R_REQUIRE(!menu.pointerHeld);

    // A Back press closes the modal; its release is owned by the restored menu.
    queuePointer(425, 305, true); queuePointer(425, 305, false);
    frameEvents(); D6R_REQUIRE(Context::getCurrent().is(main)); D6R_REQUIRE(queued());
    frameEvents(); D6R_REQUIRE_EQ(initialDepth, Context::contextStack.size()); D6R_REQUIRE(!main.isClosed());
    queueKey(SDLK_F2); queueKey(SDLK_F2, false);
    frameEvents(); frameEvents(); retained();
    renderer.clearBuffers(); menu.render();
    const auto reopenedEntry = renderer.makeScreenshot();
    for (int y = backTop; y < backBottom; ++y) for (int x = backLeft; x < backRight; ++x)
        D6R_REQUIRE(initialEntry.at(y * initialEntry.getWidth() + x)
                    == reopenedEntry.at(y * reopenedEntry.getWidth() + x));
    D6R_REQUIRE(!menu.pointerHeld); // The release was correctly consumed by the parent, not this context.
    queueKey(SDLK_RETURN); queueKey(SDLK_RETURN, false); frameEvents();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host);
    queueKey(SDLK_ESCAPE);
    queueKey(SDLK_ESCAPE, true, true);
    queueKey(SDLK_ESCAPE, false);
    frameEvents(); D6R_REQUIRE(Context::getCurrent().is(main)); D6R_REQUIRE(queued());
    frameEvents();
    D6R_REQUIRE_EQ(initialDepth, Context::contextStack.size());
    D6R_REQUIRE(!main.isClosed() && !application.input.isPressed(SDLK_ESCAPE));
    D6R_REQUIRE_EQ(std::string("7"), main.roundsTextbox->getText());
    queueKey(SDLK_ESCAPE); frameEvents();
    D6R_REQUIRE(!Context::exists()); // A fresh Escape still quits MENU-01.
}

D6R_TEST_CASE("NET-ENTRY common Direct return retains one endpoint and clears scoped secrets") {
    char name[] = "network-direct-return-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    auto &main = *application.menu;
    auto &menu = *main.networkMenu;
    Context::push(main);
    struct PopContexts { ~PopContexts() { while (Context::exists()) Context::pop(); } } pop;
    const auto key = [&](SDL_Keycode code) {
        application.keyEvent(Context::getCurrent(), KeyPressEvent(code, SysEvent::ButtonState::PRESSED, 0));
        if (Context::getCurrent().isClosed()) Context::pop();
        application.keyEvent(Context::getCurrent(), KeyPressEvent(code, SysEvent::ButtonState::RELEASED, 0));
    };
    const auto openBrowser = [&] {
        key(SDLK_F2);
        D6R_REQUIRE(menu.isCurrent() && menu.setupScreen == NetworkMenu::SetupScreen::Entry);
        key(SDLK_TAB); key(SDLK_RETURN);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    };
    const auto direct = [&] {
        menu.focus = 3; key(SDLK_RETURN);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join && !menu.browserSelection);
    };
    openBrowser(); direct();
    menu.address = "operator.example.test"; menu.port = "45678";
    menu.focus = 2; menu.enterText("A B");
    D6R_REQUIRE(menu.password == "A B");
    key(SDLK_ESCAPE);
    D6R_REQUIRE(main.isCurrent() && menu.isClosed());
    D6R_REQUIRE(menu.password.empty());

    // A prior browser binding must not transfer its endpoint, authority or
    // secrets when the user exits the browser and explicitly opens Host.
    openBrowser();
    menu.playerHostedAddress = menu.address; menu.playerHostedPort = menu.port;
    menu.address = "different.example.test"; menu.port = "56789";
    menu.browserSelection = Client::DirectoryListing{}; menu.joinFromBrowser = true;
    menu.password = "synthetic-private-only";
    menu.hostSetup.password = std::make_shared<Network::SessionPassword>(menu.password);
    key(SDLK_ESCAPE);
    D6R_REQUIRE(main.isCurrent() && !menu.browserSelection && !menu.hostSetup.password && menu.password.empty());
    key(SDLK_F2); key(SDLK_RETURN);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host && menu.focus == 0);
    D6R_REQUIRE(!menu.browserSelection && !menu.joinFromBrowser);
    D6R_REQUIRE(menu.passwordFeedback.empty());
    D6R_REQUIRE(menu.password.empty() && !menu.hostSetup.password);
    D6R_REQUIRE_EQ(std::string("operator.example.test"), menu.address);
    D6R_REQUIRE_EQ(std::string("45678"), menu.port);
    D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
    key(SDLK_ESCAPE);
    D6R_REQUIRE(main.isCurrent());
    openBrowser(); direct();
    D6R_REQUIRE(menu.address == "operator.example.test" && menu.port == "45678");
    D6R_REQUIRE(menu.password.empty());
}

D6R_TEST_CASE("NET-02 editable footer keeps one action row conditional feedback and matching input bounds") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    const auto click = [&](int x, int y) {
        const auto &screen = f.video.getScreen();
        const float scale = std::min(1.35f, std::min(float(screen.getClientWidth()) / 850,
                                                   float(screen.getClientHeight()) / 700));
        const int tx = (screen.getClientWidth() - int(850 * scale)) / 2;
        const int ty = (screen.getClientHeight() - int(700 * scale)) / 2;
        menu.mouseButtonEvent(MouseButtonEvent(tx + int(x * scale), ty + int(y * scale),
            SysEvent::MouseButton::LEFT, SysEvent::ButtonState::PRESSED, false));
    };
    const auto omitted = [&] {
        D6R_REQUIRE(!f.text("Listing does not guarantee reachability. Direct play remains available."));
        D6R_REQUIRE(!f.text("Ready to start a player-hosted session."));
        D6R_REQUIRE(!f.text("Password optional"));
    };
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720},
                           std::pair{1280, 900}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.pushFreshContext();
        menu.setupScreen = NetworkMenu::SetupScreen::Host; menu.focus = 2;
        menu.port = "26660"; menu.pointerHeld = false;
        f.key(SDLK_RETURN); menu.enterText("masked");
        const int footer = menu.setupFields() + static_cast<int>(menu.localPlayers.size()) * 2;
        f.draw(); omitted();
        D6R_REQUIRE(f.text("******_") && !f.text("Configure"));
        requireHostRosterCount(f, 1);
        D6R_REQUIRE(f.text("Start session") && f.text("Back"));
        // Equal surfaces, a centered pair and a 16px gap; focus adds 2px outside.
        for (int left: {117, 433})
            D6R_REQUIRE(std::any_of(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &q) {
                return q.material.getTexture() == Texture{} && q.material.getColor() == Color(192)
                    && q.vertices[0].x == left && q.vertices[0].y == 38
                    && q.vertices[2].x == left + 300 && q.vertices[2].y == 70;
            }));
        D6R_REQUIRE_EQ(850, 117 + 433 + 300);
        std::string reason = "stale";
        D6R_REQUIRE(menu.setupValid(reason) && reason.empty());
        menu.port.clear(); f.draw(); omitted();
        D6R_REQUIRE(f.text("Enter a valid port (1–65535)."));
        D6R_REQUIRE(f.frame(117, 38, 300, 32, 1)); // Flat disabled Start.
        click(250, 50);
        D6R_REQUIRE_EQ(2, menu.focus);
        D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
        menu.port = "2666"; menu.focus = 0; menu.enterText("0"); f.draw(); omitted();
        D6R_REQUIRE(!f.text("Enter a valid port (1–65535)."));
        D6R_REQUIRE(f.text("Configure"));
        menu.focus = 2; f.key(SDLK_RETURN); menu.enterText("\n");
        f.draw(); D6R_REQUIRE(f.text(menu.passwordFeedback)); omitted();
        menu.focus = 0;
        // Start dispatch can be observed without launching a service: the disclosed
        // invalid composition is rejected by the existing serializer before startup.
        menu.hostSetup.mode = "invalid-test-mode"; menu.hostSetup.localPlayerNames.clear();
        click(267, 96); click(425, 50); // Retired upper row and current gap are inert.
        D6R_REQUIRE_EQ(0, menu.focus);
        D6R_REQUIRE(menu.hostSetup.localPlayerNames.empty());
        click(250, 50);
        D6R_REQUIRE_EQ(std::size_t(1), menu.hostSetup.localPlayerNames.size());
        D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
        menu.focus = footer; f.key(SDLK_TAB); D6R_REQUIRE_EQ(footer + 1, menu.focus);
        f.key(SDLK_RETURN); D6R_REQUIRE(menu.isClosed());
        f.pushFreshContext();
        menu.setupScreen = NetworkMenu::SetupScreen::Host; menu.focus = 0;
        click(600, 50); D6R_REQUIRE(menu.isClosed());
    }
    // Join retains its original stacked actions and idle/status copy.
    f.pushFreshContext();
    menu.setupScreen = NetworkMenu::SetupScreen::Join; menu.focus = 0;
    menu.password.clear(); f.draw(); D6R_REQUIRE(f.text("Ready to connect."));
    f.video.screen = ScreenParameters(850, 700, 24, 24, 0, false);
    click(425, 50); D6R_REQUIRE(menu.isClosed());
}

D6R_TEST_CASE("NET-02 lower row and taller host lists retain ten rows scrolling and separate pointer targets") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    const auto &controls = f.service.getControlsManager().get(0);
    const auto fill = [&](int x, int y, int width, int height, Color color) {
        return std::any_of(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == color
                && quad.vertices[0].x == x && quad.vertices[0].y == y
                && quad.vertices[2].x == x + width && quad.vertices[2].y == y + height;
        });
    };
    const auto textOrigin = [&](const std::string &text) {
        for (const auto &quad: f.recorder.quads)
            for (const auto &entry: f.font.fontCache.entryList)
                if (entry.texture == quad.material.getTexture() && entry.text == text) return quad.vertices[0];
        Test::fail("caption rendered", __FILE__, __LINE__, text); return Vector();
    };
    const auto click = [&](int x, int y) {
        const auto &screen = f.video.getScreen();
        const float scale = std::min(1.35f, std::min(float(screen.getClientWidth()) / 850,
                                                   float(screen.getClientHeight()) / 700));
        const int px = (screen.getClientWidth() - int(850 * scale)) / 2 + int(x * scale);
        const int py = (screen.getClientHeight() - int(700 * scale)) / 2 + int(y * scale);
        f.click(px, py); f.click(px, py, false);
    };
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        for (auto screen: {NetworkMenu::SetupScreen::Host, NetworkMenu::SetupScreen::Join}) {
            const bool host = screen == NetworkMenu::SetupScreen::Host;
            const int bottom = host ? 158 : 202, visible = host ? 10 : 8;
            menu.setupScreen = screen; menu.availablePersons.clear(); menu.localPlayers.clear();
            menu.setupPersonsScroll = menu.setupPlayersScroll = 0; menu.focus = 0; menu.port = "26660";
            for (int slot = 0; slot < 15; ++slot) {
                const auto name = "Person " + std::to_string(slot + 1);
                menu.availablePersons.push_back(name);
                menu.localPlayers.push_back({name, &controls, controls.getDescription()});
            }
            f.draw();
            D6R_REQUIRE_EQ(visible, menu.setupVisibleRows());
            D6R_REQUIRE(fill(46, bottom, 358, 404 - bottom, Color(192)));
            D6R_REQUIRE(fill(426, bottom, 398, 404 - bottom, Color(192)));
            D6R_REQUIRE(fill(48, bottom + 4, 354, 378 - bottom, Color::WHITE));
            D6R_REQUIRE(fill(428, bottom + 4, 394, 378 - bottom, Color::WHITE));
            if (host) {
                const auto &count = requireHostRosterCount(f, 15);
                D6R_REQUIRE(f.text("26660 <") && f.frame(582, 492, 76, 28, 2));
                click(800, 394); // The header count does not take focus or change the roster.
                D6R_REQUIRE_EQ(0, menu.focus);
                D6R_REQUIRE_EQ(std::size_t(15), menu.localPlayers.size());
                D6R_REQUIRE(count.vertices[0].y >= 382 && count.vertices[2].y <= 404);
            } else {
                const auto &count = reviewTextQuad(f, "Local players: 15 • Lobby 1–15 • Match 1–15");
                D6R_REQUIRE_EQ(50.0f, count.vertices[0].x);
                D6R_REQUIRE_EQ(182.0f, count.vertices[0].y);
                D6R_REQUIRE(count.vertices[2].y <= bottom);
                D6R_REQUIRE(!f.text("Local players: 15"));
            }
            menu.port.clear(); f.draw();
            const auto reason = textOrigin(host ? "Enter a valid port (1–65535)."
                                                : "Enter a valid address and port (1–65535).");
            D6R_REQUIRE_EQ(float(bottom - 64), reason.y);
            D6R_REQUIRE(reason.y + 16 < (host ? bottom : bottom - 20));
            D6R_REQUIRE(reason.y > (host ? 70 : 114));
            menu.port = "26660";
            const int base = menu.setupFields() + static_cast<int>(menu.availablePersons.size());
            for (int slot = 0; slot < 15; ++slot) {
                menu.focus = menu.setupFields() + slot; menu.syncSetupScroll(); f.draw();
                D6R_REQUIRE_EQ(std::max(0, slot - visible + 1), menu.setupPersonsScroll);
                const auto person = textOrigin("> Person " + std::to_string(slot + 1) + " • Selected");
                D6R_REQUIRE(person.y - 3 >= bottom + 4 && person.y + 18 <= 382);
                menu.focus = base + slot * 2; menu.syncSetupScroll(); f.draw();
                D6R_REQUIRE_EQ(std::max(0, slot - visible + 1), menu.setupPlayersScroll);
                const int baseline = 364 - (slot - menu.setupPlayersScroll) * 22;
                D6R_REQUIRE(f.frame(428, baseline - 4, 294, 22, 2));
                D6R_REQUIRE(baseline - 4 >= bottom + 4 && baseline + 18 <= 382);
                unsigned rows = 0;
                for (const auto &quad: f.recorder.quads)
                    if (quad.material.getTexture() == Texture{} && quad.material.getColor() == Color::WHITE
                        && quad.vertices[0].x == 430 && quad.vertices[2].x == 720) ++rows;
                D6R_REQUIRE_EQ(unsigned(visible), rows);
            }
            const int last = 364 - (visible - 1) * 22;
            const auto before = menu.localPlayers.back().controlDescription;
            click(550, last + 6); // Assignment target must not remove the last player.
            D6R_REQUIRE_EQ(std::size_t(15), menu.localPlayers.size());
            D6R_REQUIRE(menu.localPlayers.back().controlDescription != before);
            click(722, last + 6); click(770, bottom - 1); // Gap and below-list space are inert.
            D6R_REQUIRE_EQ(std::size_t(15), menu.localPlayers.size());
            menu.focus = base + 29; f.draw();
            D6R_REQUIRE(f.frame(722, last - 4, 100, 22, 2));
            click(770, last + 6);
            D6R_REQUIRE_EQ(std::size_t(14), menu.localPlayers.size());
            D6R_REQUIRE_EQ(std::size_t(15), menu.availablePersons.size());
            if (host) {
                f.draw(); requireHostRosterCount(f, 14);
                D6R_REQUIRE(!f.text("Local players: 15"));
            }
        }
    }
}

D6R_TEST_CASE("NET-02 multiselect popup confines input retains independent choices and exposes recovery") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    menu.setupScreen = NetworkMenu::SetupScreen::Host; menu.focus = 0;
    menu.sessionName = "Rooftop Duels";
    f.draw(); requireHostRosterCount(f, 1);
    D6R_REQUIRE(f.text("Rooftop Duels"));
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(1, menu.focus);
    f.key(SDLK_RETURN);
    D6R_REQUIRE(menu.hostAddressSelectorOpen && menu.listening.all);
    D6R_REQUIRE_EQ(0u, menu.hostAddressHighlight); // Opening input cannot toggle mode.
    // Disclosed deterministic draw/input fixture, not OS enumeration or capture evidence.
    menu.listening.available = std::vector<std::string>{"127.0.0.1", "10.1.2.3", "192.168.1.2"};
    menu.hostAddresses = menu.listening.rows();
    const auto requireOverlay = [&] {
        f.draw();
        // The right edge of the count would extend beyond the opaque popup.
        requireHostCountLabels(f, 0);
        const auto &title = reviewTextQuad(f, "LOCAL PLAYERS AND CONTROLS");
        const auto field = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color::WHITE
                && quad.vertices[0].x == 224 && quad.vertices[0].y == 462
                && quad.vertices[2].x == 810 && quad.vertices[2].y == 486;
        });
        D6R_REQUIRE(field != f.recorder.quads.end());
        const auto popup = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color(192)
                && quad.vertices[0].y == 202 && quad.vertices[2].y == 462;
        });
        D6R_REQUIRE(popup != f.recorder.quads.end());
        D6R_REQUIRE_EQ(field->vertices[0].x, popup->vertices[0].x);
        D6R_REQUIRE_EQ(field->vertices[2].x, popup->vertices[2].x);
        D6R_REQUIRE_EQ(field->vertices[0].y, popup->vertices[2].y);
        D6R_REQUIRE(!f.frame(222, 460, 590, 28, 2)); // Only a popup control has focus while open.
        D6R_REQUIRE(&title < &*popup);
        const auto &nameQuad = reviewTextQuad(f, "Rooftop Duels");
        D6R_REQUIRE(&nameQuad < &*popup && nameQuad.vertices[0].y > popup->vertices[2].y);
        const auto &caption = reviewTextQuad(f, "Interface:");
        D6R_REQUIRE(&caption < &*popup && caption.vertices[0].x == 50 && caption.vertices[0].y == 466);
        D6R_REQUIRE(&reviewTextQuad(f, "LISTENING INTERFACE") > &*popup);
        D6R_REQUIRE(!f.text("Listening interface:"));
        D6R_REQUIRE(!f.text("Changes are kept when closed."));
        const auto listbox = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color::WHITE
                && quad.vertices[0].x == 232 && quad.vertices[0].y == 256
                && quad.vertices[2].x == 802 && quad.vertices[2].y == 384;
        });
        const auto closeButton = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color(192)
                && quad.vertices[0].x == 690 && quad.vertices[2].x == 798
                && quad.vertices[2].y - quad.vertices[0].y == 28;
        });
        D6R_REQUIRE(listbox != f.recorder.quads.end());
        D6R_REQUIRE(closeButton != f.recorder.quads.end());
        D6R_REQUIRE_EQ(7.0f, listbox->vertices[0].y - closeButton->vertices[2].y);
        D6R_REQUIRE(f.raisedBevel(690, 221, 108, 28) && f.text("Close"));
    };
    requireOverlay(); D6R_REQUIRE(f.text("Listen on all (0.0.0.0)"));
    f.click(300, 506); menu.textInputEvent(TextInputEvent("ignored"));
    D6R_REQUIRE_EQ(std::string("Rooftop Duels"), menu.sessionName);
    D6R_REQUIRE(!f.text("Uses 0.0.0.0. The operating system controls coverage."));
    D6R_REQUIRE(!f.text("Turn off Listen on all to choose individual addresses."));
    D6R_REQUIRE(!f.text("Only checked addresses will listen on the selected port."));
    D6R_REQUIRE(!f.text("Every selected bind must succeed."));
    f.click(300, 344); D6R_REQUIRE(menu.listening.all && menu.listening.selected.empty());
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(menu.hostAddresses.size() + 1, menu.hostAddressHighlight);
    menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
    D6R_REQUIRE_EQ(0u, menu.hostAddressHighlight);
    f.key(SDLK_SPACE); D6R_REQUIRE(!menu.listening.all);
    D6R_REQUIRE_EQ(*menu.listening.available, menu.listening.selected);
    f.key(SDLK_DOWN); f.key(SDLK_DOWN); f.key(SDLK_SPACE);
    D6R_REQUIRE(menu.hostAddressSelectorOpen && !menu.listening.contains("10.1.2.3"));
    D6R_REQUIRE_EQ(std::string("Explicit: 2 addresses"), menu.listeningSummary());
    requireOverlay();
    D6R_REQUIRE(!f.text("Only checked addresses will listen on the selected port."));
    D6R_REQUIRE(!f.text("Every selected bind must succeed."));
    f.click(267, 50); D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
    f.key(SDLK_ESCAPE); D6R_REQUIRE(!menu.hostAddressSelectorOpen); D6R_REQUIRE_EQ(1, menu.focus);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host && menu.listening.selected.size() == 2);
    f.draw(); requireHostRosterCount(f, 1);
    f.key(SDLK_RETURN); f.key(SDLK_SPACE); D6R_REQUIRE(menu.listening.all);
    f.key(SDLK_SPACE); D6R_REQUIRE(!menu.listening.all && menu.listening.selected.size() == 2);
    menu.listening.available = std::vector<std::string>{"127.0.0.1", "10.1.2.3"};
    menu.hostAddresses = menu.listening.rows();
    std::string reason; D6R_REQUIRE(!menu.setupValid(reason));
    f.draw(); D6R_REQUIRE(f.text("192.168.1.2 (Private LAN) • Unavailable"));
    f.click(300, 331); D6R_REQUIRE(!menu.listening.contains("192.168.1.2")); // Third row's new upper edge.
    D6R_REQUIRE(menu.setupValid(reason));
    menu.listening.available.reset(); menu.hostAddresses = menu.listening.rows();
    D6R_REQUIRE(!menu.setupValid(reason));
    D6R_REQUIRE_EQ("Listening interfaces could not be verified. Use Listen on all or correct the selection.", reason);
    menu.hostAddressHighlight = 0; f.key(SDLK_SPACE);
    D6R_REQUIRE(menu.setupValid(reason)); f.draw();
    const auto &unlisted = reviewTextQuad(f, "Individual addresses could not be listed.");
    D6R_REQUIRE_EQ(336.0f, unlisted.vertices[0].y);
    D6R_REQUIRE(unlisted.vertices[2].y < 384);
    f.click(744, 217); f.click(744, 217, false); // The vacated bottom of the Close target is inert.
    D6R_REQUIRE(menu.hostAddressSelectorOpen && menu.listening.all);
    f.click(744, 246); f.click(744, 246, false); // The moved Close target extends above its old bounds.
    D6R_REQUIRE(!menu.hostAddressSelectorOpen && menu.focus == 1);
    f.draw(); requireHostRosterCount(f, 1);
    D6R_REQUIRE(f.frame(222, 460, 590, 28, 2));
}

D6R_TEST_CASE("NET-02 session name accepts exact bounded text and preserves independent draft lifecycle") {
    using Journey = Client::NetworkJourney;
    ReviewMenuFixture f;
    auto &menu = f.menu;
    f.pushFreshContext();
    f.key(SDLK_RETURN);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host && menu.focus == 0);
    f.draw();
    D6R_REQUIRE(f.text("Name:") && f.text(menu.port + " <"));
    D6R_REQUIRE(!f.text("LAN-first") && !f.text("LAN-first • Linux/Windows x86-64"));
    menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
    D6R_REQUIRE(menu.editingSessionName());
    f.draw();
    D6R_REQUIRE(f.frame(222, 492, 296, 28, 2));
    menu.textInputEvent(TextInputEvent(u8"\ufeff"));
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(0, menu.focus);
    f.draw(); // Unfocused BOM-only text may have no renderable surface.
    D6R_REQUIRE(f.text(menu.port + " <") && menu.sessionName == u8"\ufeff");
    f.click(300, 506); D6R_REQUIRE(menu.editingSessionName());
    f.key(SDLK_BACKSPACE); D6R_REQUIRE(menu.sessionName.empty());
    const auto paste = [&](const std::string &text) {
        D6R_REQUIRE_EQ(0, SDL_SetClipboardText(text.c_str()));
        menu.keyEvent(KeyPressEvent(SDLK_v, SysEvent::ButtonState::PRESSED, KMOD_CTRL));
        D6R_REQUIRE_EQ(0, SDL_SetClipboardText(""));
    };
    const std::string name = " " + std::string(30, 'x') + u8"é" + std::string(28, 'x') + u8"é ";
    std::string reason;
    paste(name);
    D6R_REQUIRE_EQ(name, menu.sessionName);
    f.draw();
    const auto &value = reviewTextQuad(f, std::string(u8"…xxé") + std::string(28, 'x') + u8"é _");
    D6R_REQUIRE(value.vertices[0].x == 228 && value.vertices[2].x <= 512);
    f.key(SDLK_TAB);
    f.draw();
    const auto &leading = reviewTextQuad(f, " " + std::string(30, 'x') + u8"éxx…");
    D6R_REQUIRE(leading.vertices[0].x == 228 && leading.vertices[2].x <= 512);
    D6R_REQUIRE_EQ(name, menu.sessionName);
    f.key(SDLK_UP);
    f.key(SDLK_BACKSPACE); f.key(SDLK_BACKSPACE);
    const auto prefix = name.substr(0, name.size() - 3);
    D6R_REQUIRE_EQ(prefix, menu.sessionName);
    paste(u8"é XX");
    D6R_REQUIRE_EQ(prefix, menu.sessionName);
    D6R_REQUIRE(menu.setupValid(reason));
    paste("text\n");
    D6R_REQUIRE_EQ(prefix, menu.sessionName);
    menu.textInputEvent(TextInputEvent(u8"\u202e"));
    D6R_REQUIRE_EQ(prefix, menu.sessionName);
    f.draw();
    D6R_REQUIRE(f.text("Session name is too long or contains unsupported characters."));
    const auto port = menu.port;
    menu.port.clear();
    D6R_REQUIRE(!menu.setupValid(reason));
    f.draw(); D6R_REQUIRE(f.text(reason) && f.text("Session name is too long or contains unsupported characters."));
    menu.port = port;
    paste(u8"é ");
    D6R_REQUIRE_EQ(name, menu.sessionName);
    D6R_REQUIRE(!menu.sessionNameRejected);
    menu.runtime.current.host = true; menu.runtime.current.journey = Journey::Starting;
    menu.focus = 0;
    menu.textInputEvent(TextInputEvent("ignored"));
    f.key(SDLK_ESCAPE);
    D6R_REQUIRE(menu.runtime.snapshot().journey == Journey::Cancelling);
    f.click(300, 506); menu.textInputEvent(TextInputEvent("ignored"));
    Client::HostServiceSnapshot stopped{};
    stopped.state = Client::HostServiceState::NoService;
    menu.runtime.observeHostLifecycle(stopped);
    D6R_REQUIRE(menu.runtime.snapshot().journey == Journey::Inactive && menu.sessionName == name);
    menu.runtime.current.host = true; menu.runtime.current.journey = Journey::Failure;
    menu.focus = 0; f.draw(); f.key(SDLK_RETURN); // Edit setup after non-retriable failure.
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host && menu.focus == 0 && menu.sessionName == name);
    f.key(SDLK_ESCAPE);
    D6R_REQUIRE(menu.isClosed()); Context::pop();
    D6R_REQUIRE(menu.sessionName.empty());
    menu.open(menu.localPlayers, {}, {}, {}, menu.resolveAppearance);
    f.key(SDLK_RETURN);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host && menu.sessionName.empty());
    D6R_REQUIRE(Network::Trust::validSessionName(u8" \u00a0\u3000") && !Network::Trust::validPublicSessionName(u8" \u00a0\u3000"));
}

D6R_TEST_CASE("NET-02 editable Port accepts ASCII digits and rejects invalid text and paste atomically") {
    using Journey = Client::NetworkJourney;
    ReviewMenuFixture f;
    auto &menu = f.menu;
    f.key(SDLK_RETURN);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host && menu.focus == 0);
    menu.sessionName = "Retained";
    const auto paste = [&](const std::string &text) {
        D6R_REQUIRE_EQ(0, SDL_SetClipboardText(text.c_str()));
        menu.keyEvent(KeyPressEvent(SDLK_v, SysEvent::ButtonState::PRESSED, KMOD_CTRL));
        D6R_REQUIRE_EQ(0, SDL_SetClipboardText(""));
    };
    const auto type = [&](const std::string &text) { menu.textInputEvent(TextInputEvent(text)); };
    const auto clear = [&] { for (int i = 0; i < 5; ++i) f.key(SDLK_BACKSPACE); };
    const std::string feedback = "Use 1–5 digits.";
    std::string reason;
    Network::Endpoint endpoint;
    clear();
    D6R_REQUIRE(!menu.setupValid(reason) && reason == "Enter a valid port (1–65535).");
    type("0"); paste("001");
    D6R_REQUIRE(menu.port == "0001" && menu.setupValid(reason));
    D6R_REQUIRE(menu.endpoint(endpoint) && endpoint.host == "0.0.0.0" && endpoint.port == 1);
    f.key(SDLK_TAB); f.key(SDLK_TAB); f.key(SDLK_RETURN); type("retained password");
    f.key(SDLK_UP); f.key(SDLK_UP);
    D6R_REQUIRE_EQ(0, menu.focus);
    for (const auto *invalid : {"3a", "12", u8"３", " ", "+1", "3\n"}) {
        paste(invalid);
        D6R_REQUIRE(menu.port == "0001" && menu.password == "retained password" && menu.hostPasswordEditorOpen);
        D6R_REQUIRE(menu.setupValid(reason) && menu.runtime.snapshot().journey == Journey::Inactive);
        f.draw(); D6R_REQUIRE(f.text(feedback));
    }
    type("x"); D6R_REQUIRE_EQ(std::string("0001"), menu.port);
    type("2"); D6R_REQUIRE(menu.port == "00012" && menu.password.empty() && !menu.hostPasswordEditorOpen);
    f.draw(); D6R_REQUIRE(!f.text(feedback));
    type("6"); D6R_REQUIRE_EQ(std::string("00012"), menu.port);
    f.click(300, 506); f.click(650, 506);
    f.draw(); D6R_REQUIRE(!f.text(feedback));
    type("6"); f.key(SDLK_UP); f.key(SDLK_TAB);
    f.draw(); D6R_REQUIRE(!f.text(feedback));
    clear(); paste("65536"); type("x");
    D6R_REQUIRE(!menu.setupValid(reason) && reason == "Enter a valid port (1–65535).");
    f.draw(); D6R_REQUIRE(f.text(reason) && f.text(feedback));
    f.key(SDLK_BACKSPACE); type("5");
    D6R_REQUIRE(menu.endpoint(endpoint) && endpoint.host == "0.0.0.0" && endpoint.port == 65535);
    f.draw(); D6R_REQUIRE(!f.text(feedback));
    menu.runtime.current.host = true; menu.runtime.current.journey = Journey::Starting;
    type("6"); paste("7"); f.key(SDLK_BACKSPACE); f.key(SDLK_ESCAPE);
    D6R_REQUIRE(menu.runtime.snapshot().journey == Journey::Cancelling);
    Client::HostServiceSnapshot stopped{};
    stopped.state = Client::HostServiceState::NoService;
    menu.runtime.observeHostLifecycle(stopped);
    D6R_REQUIRE(menu.port == "65535" && menu.sessionName == "Retained" && menu.setupValid(reason));
    menu.runtime.current.host = true; menu.runtime.current.journey = Journey::Failure;
    menu.focus = 0; f.draw(); f.key(SDLK_RETURN);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host && menu.focus == 0 && menu.port == "65535");
}

D6R_TEST_CASE("NET-02 fresh Host and Direct Join round-trip incompatible port drafts independently") {
    BrowserPresentationFixture f;
    auto &menu = f.menu;
    const auto reopen = [&] {
        if (menu.isCurrent()) {
            f.key(SDLK_ESCAPE); D6R_REQUIRE(menu.isClosed());
            Context::pop();
        }
        menu.open(menu.localPlayers, menu.hostSetup, {}, {}, menu.resolveAppearance);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Entry);
    };
    const auto direct = [&] {
        reopen();
        std::promise<Client::DirectoryPage> response;
        f.enterWithPendingRead(response);
        response.set_value({true, {}, {}});
        menu.update(0);
        f.click(425, 48); // Direct connect.
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join && !menu.boundSelection());
        f.key(SDLK_TAB);
        D6R_REQUIRE_EQ(1, menu.focus);
    };
    const auto host = [&] {
        reopen();
        f.key(SDLK_RETURN);
        D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host && menu.focus == 0);
    };
    const auto clear = [&] { for (int i = 0; i < 6; ++i) f.key(SDLK_BACKSPACE); };
    const auto type = [&](const std::string &text) { menu.textInputEvent(TextInputEvent(text)); };
    Network::Endpoint endpoint;
    for (const std::string invalid : {"+1", "123456"}) {
        // Start from a different admissible draft each time (blank or padded).
        direct(); clear();
        type(invalid == "+1" ? "0001" : "");
        host();
        const auto hostDraft = menu.port;
        direct(); clear(); type(invalid);
        D6R_REQUIRE_EQ(invalid, menu.port);
        D6R_REQUIRE(!menu.endpoint(endpoint));
        host();
        D6R_REQUIRE_EQ(hostDraft, menu.port);
        type("2");
        D6R_REQUIRE_EQ(hostDraft + "2", menu.port);
        D6R_REQUIRE(menu.endpoint(endpoint) && endpoint.host == "0.0.0.0");
        direct();
        D6R_REQUIRE_EQ(invalid, menu.port);
        D6R_REQUIRE(!menu.endpoint(endpoint));
        clear(); type("06553"); // Direct Join still corrects the retained draft.
        D6R_REQUIRE(menu.endpoint(endpoint) && endpoint.host == "127.0.0.1" && endpoint.port == 6553);
        host(); D6R_REQUIRE_EQ(std::string("06553"), menu.port);
    }
}

D6R_TEST_CASE("PA-NET-02-01 popup checked enabled frames remain reversed while disabled coverage stays flat") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    menu.setupScreen = NetworkMenu::SetupScreen::Host; menu.focus = 1;
    f.key(SDLK_RETURN);
    menu.listening.available = std::vector<std::string>{"127.0.0.1", "10.1.2.3"};
    menu.hostAddresses = menu.listening.rows();
    const auto topFrameColor = [&](int bottom) {
        // Last submitted edge is the visible frame, including the persistent checked treatment.
        const auto edge = std::find_if(f.recorder.lines.rbegin(), f.recorder.lines.rend(), [&](const auto &line) {
            return line.start.x == 238 && line.start.y == bottom + 19
                    && line.end.x == 253 && line.end.y == bottom + 19;
        });
        D6R_REQUIRE(edge != f.recorder.lines.rend());
        return edge->color;
    };
    menu.pointerHeld = false; menu.controllerConfirm = false;
    f.draw();
    D6R_REQUIRE(topFrameColor(404) == Color::BLACK); // Checked mode persists when idle.
    D6R_REQUIRE(f.frame(238, 360, 16, 16, 1)); // Checked disabled address remains flat.
    D6R_REQUIRE(f.frame(232, 402, 570, 28, 2));
    f.click(300, 399); f.click(300, 399, false); // The vacated bottom of the mode target is inert.
    D6R_REQUIRE(menu.listening.all);
    f.click(300, 424); f.click(300, 424, false); // The moved mode target toggles above its old bounds.
    f.draw(); D6R_REQUIRE(topFrameColor(404) == Color(235));
    D6R_REQUIRE(topFrameColor(356) == Color::BLACK);
    D6R_REQUIRE(topFrameColor(332) == Color::BLACK);
    f.click(300, 368); f.click(300, 368, false); // Label target toggles on press only.
    f.draw(); D6R_REQUIRE(topFrameColor(356) == Color(235));
    D6R_REQUIRE(topFrameColor(332) == Color::BLACK);
    D6R_REQUIRE(!menu.listening.contains("127.0.0.1") && menu.listening.contains("10.1.2.3"));
    D6R_REQUIRE(menu.hostAddressSelectorOpen && menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
    D6R_REQUIRE(f.frame(232, 354, 570, 28, 2)); // The moved row takes focus.
}

D6R_TEST_CASE("NET-02 popup traversal and overflow retain fixed bounds at supported desktop scales") {
    ReviewMenuFixture f;
    ReviewController controller(f);
    auto &menu = f.menu;
    menu.setupScreen = NetworkMenu::SetupScreen::Host; menu.focus = 1;
    controller.pulse(SDL_CONTROLLER_BUTTON_A);
    D6R_REQUIRE(menu.hostAddressSelectorOpen && menu.listening.all);
    menu.listening.available = std::vector<std::string>{
        "127.0.0.1", "10.1.2.3", "10.2.3.4", "192.168.244.254", "192.168.245.254", "223.255.255.254"};
    menu.hostAddresses = menu.listening.rows();
    constexpr std::array labels{"127.0.0.1 (Same machine)", "10.1.2.3 (Private LAN)", "10.2.3.4 (Private LAN)",
                                "192.168.244.254 (Private LAN)", "192.168.245.254 (Private LAN)",
                                "223.255.255.254 (Public IPv4)"};
    const auto requireViewport = [&](std::size_t first) {
        for (std::size_t row = 0; row < labels.size(); ++row) {
            if (row < first || row >= first + 5) {
                D6R_REQUIRE(!f.text(labels[row]));
                continue;
            }
            const int bottom = 356 - static_cast<int>(row - first) * 24;
            const auto &text = reviewTextQuad(f, labels[row]);
            D6R_REQUIRE_EQ(float(bottom + 4), text.vertices[0].y);
            D6R_REQUIRE(text.vertices[2].y <= bottom + 24 && text.vertices[2].x < 802);
            D6R_REQUIRE(std::any_of(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
                return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color(192)
                    && quad.vertices[0].x == 238 && quad.vertices[0].y == bottom + 4
                    && quad.vertices[2].x == 254 && quad.vertices[2].y == bottom + 20;
            }));
        }
        for (const auto &quad: f.recorder.quads)
            for (const auto &entry: f.font.fontCache.entryList)
                if (entry.texture == quad.material.getTexture() && entry.text.find("Addresses ") == 0)
                    Test::fail("no address-position text", __FILE__, __LINE__, entry.text);
        D6R_REQUIRE(f.text("Close"));
    };
    f.draw();
    requireViewport(0);
    D6R_REQUIRE(f.frame(238, 264, 16, 16, 1));
    f.click(300, 272); f.click(300, 272, false);
    D6R_REQUIRE(menu.listening.all && menu.listening.selected.empty() && menu.hostAddressHighlight == 0);
    menu.mouseWheelEvent(MouseWheelEvent(300, 272, 0, -1));
    D6R_REQUIRE_EQ(1u, menu.hostAddressScroll);
    f.draw(); requireViewport(1);
    controller.pulse(SDL_CONTROLLER_BUTTON_A); D6R_REQUIRE(!menu.listening.all);
    f.draw(); requireViewport(0);
    for (unsigned row = 0; row < 5; ++row) f.key(SDLK_TAB);
    D6R_REQUIRE_EQ(5u, menu.hostAddressHighlight); D6R_REQUIRE_EQ(0u, menu.hostAddressScroll);
    menu.port = "0";
    const auto click = [&](int y) {
        const auto &screen = f.video.getScreen();
        const int width = screen.getClientWidth(), height = screen.getClientHeight();
        const float scale = std::min(1.35f, std::min(float(width) / 850, float(height) / 700));
        const int x = (width - int(850 * scale)) / 2 + int(300 * scale);
        const int clientY = (height - int(700 * scale)) / 2 + int(y * scale);
        f.click(x, clientY); f.click(x, clientY, false);
    };
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1280, 900}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.draw();
        requireViewport(0);
        const auto &validation = reviewTextQuad(f, "Enter a valid port (1–65535).");
        D6R_REQUIRE(validation.vertices[2].y < 202 && f.text("Start session") && f.text("Back"));
        D6R_REQUIRE(f.frame(232, 258, 570, 28, 2));

        click(253); // Between the five rows and Close: no row or underlying roster action.
        D6R_REQUIRE_EQ(6u, menu.listening.selected.size());
        click(272); // Fifth row's label, at the same scaled position as its paint.
        D6R_REQUIRE_EQ(5u, menu.listening.selected.size());
        D6R_REQUIRE(!menu.listening.contains("192.168.245.254"));
        D6R_REQUIRE_EQ(5u, menu.hostAddressHighlight); D6R_REQUIRE_EQ(0u, menu.hostAddressScroll);
        click(272); // Restore for the next scale.
        D6R_REQUIRE_EQ(6u, menu.listening.selected.size());
    }
    controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    D6R_REQUIRE_EQ(6u, menu.hostAddressHighlight); D6R_REQUIRE_EQ(1u, menu.hostAddressScroll);
    f.draw(); requireViewport(1);
    D6R_REQUIRE(f.frame(232, 258, 570, 28, 2)); // The scrolled row and its full keyline are visible.
    controller.pulse(SDL_CONTROLLER_BUTTON_A); D6R_REQUIRE(!menu.listening.contains("223.255.255.254"));
    click(272); // The bottom hit target now belongs to the sixth address.
    D6R_REQUIRE(menu.listening.contains("223.255.255.254") && menu.listening.contains("192.168.245.254"));
    D6R_REQUIRE_EQ(6u, menu.hostAddressHighlight); D6R_REQUIRE_EQ(1u, menu.hostAddressScroll);
    controller.pulse(SDL_CONTROLLER_BUTTON_B);
    D6R_REQUIRE(!menu.hostAddressSelectorOpen && menu.focus == 1);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host);
}

D6R_TEST_CASE("UX-NET geometry keeps endpoint gaps Host password controls Join help and Ready hit bounds aligned") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    const auto textPosition = [&](const std::string &text) {
        for (const auto &quad: f.recorder.quads) {
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                [&](const auto &entry) { return entry.texture == quad.material.getTexture() && entry.text == text; });
            if (entry != f.font.fontCache.entryList.end()) return quad.vertices[0];
        }
        Test::fail("text rendered", __FILE__, __LINE__, text); return Vector();
    };
    const auto fill = [&](int x, int y, int w, int h, Color color) {
        return std::any_of(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == color
                && quad.vertices[0].x == x && quad.vertices[0].y == y
                && quad.vertices[2].x == x+w && quad.vertices[2].y == y+h;
        });
    };
    const auto requireHostEndpoints = [&] {
        // These exact inset bounds leave eight pixels between the unfocused row borders.
        D6R_REQUIRE(fill(224,494,292,24,Color::WHITE) && fill(584,494,72,24,Color::WHITE));
        D6R_REQUIRE(fill(224,462,586,24,Color::WHITE));
        const auto caption = textPosition("Interface:");
        D6R_REQUIRE(caption.x == 50 && caption.y == 466);
        D6R_REQUIRE(!f.text("Listening interface:"));
    };
    const auto requireHostFirstRowFocus = [&](int x, int width) {
        const auto frame = std::find_if(f.recorder.frames.begin(), f.recorder.frames.end(), [&](const auto &candidate) {
            return candidate.position.x == x && candidate.position.y == 492
                && candidate.size.x == width && candidate.size.y == 28
                && candidate.width == 2 && candidate.color == Color::BLACK;
        });
        D6R_REQUIRE(frame != f.recorder.frames.end());
        // Include half the stroke on both sides when checking the selector and title clearance.
        D6R_REQUIRE(frame->position.y - frame->width / 2 > 486);
        D6R_REQUIRE(frame->position.y + frame->size.y + frame->width / 2 < 548);
        D6R_REQUIRE(fill(26,548,798,18,Color(0,0,200)));
    };
    const auto click = [&](int x, int y, bool down = true) {
        const auto &screen = f.video.getScreen();
        const float scale = std::min(1.35f, std::min(float(screen.getClientWidth())/850, float(screen.getClientHeight())/700));
        const int tx = (screen.getClientWidth()-int(850*scale))/2;
        const int ty = (screen.getClientHeight()-int(700*scale))/2;
        menu.mouseButtonEvent(MouseButtonEvent(tx+int(x*scale), ty+int(y*scale), SysEvent::MouseButton::LEFT,
            down ? SysEvent::ButtonState::PRESSED : SysEvent::ButtonState::RELEASED, false));
    };
    for (const auto &size: {std::pair{850,700}, std::pair{1280,720}, std::pair{1920,1080}}) {
        f.video.screen = ScreenParameters(size.first,size.second,24,24,0,false);
        for (auto setup: {NetworkMenu::SetupScreen::Host, NetworkMenu::SetupScreen::Join}) {
            menu.runtime.current = {}; menu.clearPassword(); menu.setupScreen = setup; menu.focus = 0;
            const bool host = setup == NetworkMenu::SetupScreen::Host;
            menu.listening = {}; menu.address = "127.0.0.1"; menu.port = "26660";
            menu.hostAddresses.clear();
            menu.browserSelection = Client::DirectoryListing{};
            menu.browserSelection->passwordRequired = true;
            if (host) {
                f.draw(); D6R_REQUIRE(f.text("Configure") && fill(224,430,586,24,Color(192)));
                requireHostEndpoints();
                requireHostFirstRowFocus(582, 76);
                D6R_REQUIRE(!fill(224,430,586,24,Color::WHITE) && !f.text("Password optional"));
                click(300,455); D6R_REQUIRE_EQ(0, menu.focus); // Gap above the Password row is inert.
                click(800,442); D6R_REQUIRE_EQ(2, menu.focus); // Configure owns the entire allocation.
                D6R_REQUIRE(menu.hostPasswordEditorOpen && menu.password.empty());
            }
            menu.focus = 2; menu.enterText("masked");
            f.draw();
            D6R_REQUIRE(fill(224,462,586,24,Color::WHITE));
            if (host) requireHostEndpoints();
            else D6R_REQUIRE(fill(224,494,586,24,Color::WHITE));
            D6R_REQUIRE_EQ(8,462-(430+24));
            D6R_REQUIRE(f.text("******_") && !f.text("masked"));
            D6R_REQUIRE_EQ(!host, f.text("Password required"));
            if (!host) {
                D6R_REQUIRE(fill(224,430,586,24,Color::WHITE));
                const auto cue = textPosition("Password required");
                D6R_REQUIRE_EQ(50.0f,cue.x); D6R_REQUIRE_EQ(410.0f,cue.y);
                D6R_REQUIRE(cue.y+16 <= 430); // Common required/optional help remains outside the inset.
                D6R_REQUIRE(cue.x+f.font.getTextWidth("Password required",16) < 810);
                menu.browserSelection->passwordRequired = false; f.draw();
                D6R_REQUIRE(!f.text("Password required") && f.text("Password optional"));
            } else {
                D6R_REQUIRE(fill(224,430,474,24,Color::WHITE) && fill(706,430,104,24,Color(192)));
                D6R_REQUIRE(f.frame(222,428,478,28,2) && !f.text("Configure") && !f.text("Password optional"));
                D6R_REQUIRE(!f.frame(222,492,296,28,2) && !f.frame(582,492,76,28,2));
                menu.enterText(std::string(122, 'x')); f.draw();
                const auto &mask = reviewTextQuad(f, std::string(57, '*') + "_");
                D6R_REQUIRE(mask.vertices[0].x >= 228 && mask.vertices[2].x <= 694);
                D6R_REQUIRE(mask.vertices[0].y >= 430 && mask.vertices[2].y <= 454);
                menu.focus = 0;
                click(701,442); D6R_REQUIRE_EQ(0, menu.focus); // Eight-pixel gap is not a control.
                click(696,442); D6R_REQUIRE_EQ(2, menu.focus);
                click(708,442,false); D6R_REQUIRE(menu.hostPasswordEditorOpen);
                click(708,442); D6R_REQUIRE_EQ(2, menu.focus);
                D6R_REQUIRE(!menu.hostPasswordEditorOpen && menu.password.empty());
                f.draw(); D6R_REQUIRE(f.text("Configure") && f.frame(222,428,590,28,2));
            }
            menu.focus = 2; click(host ? 620 : 300, 506, false); D6R_REQUIRE_EQ(2,menu.focus);
            if (host) {
                for (const auto &point: {std::pair{65,506}, std::pair{518,506}, std::pair{546,506},
                                          std::pair{658,506}, std::pair{300,526}, std::pair{620,526},
                                          std::pair{300,490}, std::pair{620,490}}) {
                    click(point.first, point.second); D6R_REQUIRE_EQ(2,menu.focus);
                }
                click(225,506); D6R_REQUIRE(menu.editingSessionName());
                menu.enterText(std::string(64, 'x')); f.draw();
                requireHostFirstRowFocus(222, 296);
                const auto &name = reviewTextQuad(f, "…" + std::string(33, 'x') + "_");
                D6R_REQUIRE(name.vertices[0].x == 228 && name.vertices[0].y == 498 && name.vertices[2].x <= 512);
                click(655,506); D6R_REQUIRE_EQ(0,menu.focus);
                menu.enterText("x"); f.draw();
                requireHostFirstRowFocus(582, 76);
                D6R_REQUIRE(f.text(std::string(34, 'x') + "…"));
                const auto n = textPosition("Name:"), p = textPosition("Port:"), err = textPosition("Use 1–5 digits.");
                D6R_REQUIRE(n.x == 50 && p.x == 532 && err.x == 668 && n.y == 498 && p.y == n.y && err.y == n.y);
                const auto &digits = reviewTextQuad(f, "26660 <");
                D6R_REQUIRE(digits.vertices[0].x == 588 && digits.vertices[0].y == 498 && digits.vertices[2].x <= 652);
            } else {
                click(300,506); D6R_REQUIRE_EQ(0,menu.focus);
            }
            click(300,474); D6R_REQUIRE_EQ(1,menu.focus);
            if (host) menu.back();
            click(300,442); D6R_REQUIRE_EQ(2,menu.focus);
            click(300,490); D6R_REQUIRE_EQ(2,menu.focus); // Eight-pixel gaps are not controls.
            click(300,458); D6R_REQUIRE_EQ(2,menu.focus);
            if (host) {
                menu.focus = 1; f.key(SDLK_RETURN); D6R_REQUIRE(menu.hostAddressSelectorOpen);
                f.draw(); D6R_REQUIRE(fill(232,256,570,128,Color::WHITE));
                const auto name = menu.sessionName, port = menu.port;
                click(330,506); click(620,506);
                menu.textInputEvent(TextInputEvent("2"));
                menu.keyEvent(KeyPressEvent(SDLK_v, SysEvent::ButtonState::PRESSED, KMOD_CTRL));
                D6R_REQUIRE(menu.sessionName == name && menu.port == port);
                click(740,442); D6R_REQUIRE(menu.hostAddressSelectorOpen && menu.hostPasswordEditorOpen);
                D6R_REQUIRE_EQ(1, menu.focus); // Popup owns clicks even over the password Remove action.
                click(744,226); D6R_REQUIRE(!menu.hostAddressSelectorOpen);
                D6R_REQUIRE(menu.listening.all);
                D6R_REQUIRE_EQ(1,menu.focus);
                menu.clearSessionName();
            }
        }
        f.lobby(false); menu.runtime.pendingGuestCommands.clear(); f.draw();
        const auto order = textPosition("Order");
        D6R_REQUIRE_EQ(520.0f,order.x);
        D6R_REQUIRE(order.x+f.font.getTextWidth("Order",16) <= 564-4); // Inner heading right padding.
        D6R_REQUIRE(fill(40,54,220,24,Color(192)));
        click(150,190); D6R_REQUIRE_EQ(0,menu.focus); D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
        click(150,166); D6R_REQUIRE_EQ(0,menu.focus); D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
        click(150,66); D6R_REQUIRE_EQ(2,menu.focus);
        D6R_REQUIRE_EQ(std::size_t(1),menu.runtime.pendingGuestCommands.size());
        click(150,66,false); D6R_REQUIRE_EQ(std::size_t(1),menu.runtime.pendingGuestCommands.size());
        const auto ready = Network::Lifecycle::deserializeParticipantAction(menu.runtime.pendingGuestCommands.front());
        D6R_REQUIRE(ready && ready->kind == Network::Lifecycle::ParticipantActionKind::Ready);
        f.lobby(false,true); f.draw(); D6R_REQUIRE(fill(40,54,220,24,Color(192))); // Accepted retained layout unchanged.
    }
}

D6R_TEST_CASE("UX-NET-04 ordinary panels align and retained settings sit beside the result") {
    ReviewMenuFixture f;
    const auto fill = [&](int x, int y, int width, int height, Color color) {
        return std::any_of(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == color
                && quad.vertices[0].x == x && quad.vertices[0].y == y
                && quad.vertices[2].x == x + width && quad.vertices[2].y == y + height;
        });
    };
    for (const auto &size: {std::pair{850,700}, std::pair{1280,720},
                            std::pair{1280,900}, std::pair{1920,1080}}) {
        f.video.screen = ScreenParameters(size.first,size.second,24,24,0,false);
        for (bool dedicated: {false, true}) for (bool host: {true, false}) for (bool retained: {false, true})
            for (const auto &mode: {"Deathmatch", "Team deathmatch"}) {
                f.lobby(host, retained);
                f.menu.runtime.current.publicSession = dedicated;
                f.menu.runtime.current.endpoint = {"operator.example.test", 26660};
                f.menu.runtime.current.canonical->settings.mode = mode;
                const auto before = lobbyConfigurationFingerprint(f.menu.runtime.snapshot());
                f.draw();
                const int top = retained ? (host || dedicated ? 476 : 500) : (host ? (dedicated ? 540 : 520) : 512);
                const int bottom = retained ? 410 : (host ? 380 : 392);
                const int width = retained ? 358 : 526;
                D6R_REQUIRE(fill(40, bottom, width, top - bottom, Color(192)));
                D6R_REQUIRE(fill(42, top - 40, width - 4, 20, Color(170)));
                D6R_REQUIRE(fill(42, bottom + 2, width - 4, top - 42 - bottom, Color::WHITE));
                if (!retained) {
                    const int rosterBottom = host ? 160 : 196;
                    const int rosterTop = bottom - 8;
                    D6R_REQUIRE(fill(40, rosterBottom, width, rosterTop - rosterBottom, Color(192)));
                    const auto &settingsHeading = reviewTextQuad(f, "HOST MATCH SETTINGS");
                    D6R_REQUIRE_EQ(float(top - 18), settingsHeading.vertices[0].y);
                    D6R_REQUIRE(top > 482 && fill(578, rosterBottom, 238, top - rosterBottom, Color(192)));
                    D6R_REQUIRE(fill(42, rosterBottom + 2, 522, host ? 170 : 146, Color::WHITE));
                    D6R_REQUIRE(!fill(40, host ? 84 : 164, 220, 24, Color(192)));
                } else {
                    D6R_REQUIRE(fill(578, 196, 238, 286, Color(192)));
                    D6R_REQUIRE(fill(32, 135, 534, 215, Color(192)));
                    D6R_REQUIRE(fill(42, 145, 514, 156, Color::WHITE));
                    D6R_REQUIRE(!fill(406, 350, 410, 132, Color(192)));
                }
                D6R_REQUIRE(fill(40, 54, host ? 88 : 220, 24, Color(192)));
                D6R_REQUIRE_EQ(before, lobbyConfigurationFingerprint(f.menu.runtime.snapshot()));
                D6R_REQUIRE(f.menu.runtime.pendingHostCommands.empty());
                D6R_REQUIRE(f.menu.runtime.pendingGuestCommands.empty());
                if (dedicated) {
                    D6R_REQUIRE(!f.text("You control this session. Leaving ends it for everyone."));
                    D6R_REQUIRE_EQ(!host, f.text("The host controls this session. It ends when the host leaves."));
                    D6R_REQUIRE(!f.text("Directory: Unavailable • Retry publication (F5)"));
                }
                if (!host) {
                    D6R_REQUIRE(f.text("Host settings and authoritative roster order are read-only."));
                    D6R_REQUIRE(f.text("Leave session") && !f.text("End for All") && !f.text("End session"));
                    D6R_REQUIRE(!f.text("↻") && !f.text("Start match") && !f.text("Start match (disabled)"));
                    const float scale = std::min(1.35f, std::min(size.first / 850.0f, size.second / 700.0f));
                    const int x = (size.first - int(850 * scale)) / 2 + int(750 * scale);
                    const int y = (size.second - int(700 * scale)) / 2 + int(66 * scale);
                    f.click(x, y); f.click(x, y, false);
                    f.draw();
                    D6R_REQUIRE(f.menu.confirmation == NetworkMenu::Confirmation::Leave && f.text("Leave session?"));
                    D6R_REQUIRE(f.menu.runtime.pendingGuestCommands.empty());
                    f.menu.confirmation = NetworkMenu::Confirmation::None;
                }
                if (!retained) {
                    for (auto journey: {Client::NetworkJourney::Reconnecting, Client::NetworkJourney::HostEnded}) {
                        f.menu.runtime.current.journey = journey;
                        f.draw();
                        const int rosterBottom = host ? 160 : 196;
                        D6R_REQUIRE(fill(578, rosterBottom, 238, 482 - rosterBottom, Color(192)));
                        D6R_REQUIRE(!fill(578, rosterBottom, 238, top - rosterBottom, Color(192)));
                        D6R_REQUIRE_EQ(464.0f, reviewTextQuad(f, "HOST MATCH SETTINGS").vertices[0].y);
                        D6R_REQUIRE(fill(40, rosterBottom, 526, bottom - 8 - rosterBottom, Color(192)));
                    }
                }
            }
    }
}

D6R_TEST_CASE("UX-NET-04 confirmed role titles and details stay in the live or frozen lobby header") {
    using Journey = Client::NetworkJourney;
    ReviewMenuFixture f;
    auto &snap = f.menu.runtime.current;
    const auto textAt = [&](const std::string &text, int x, int y) {
        return std::any_of(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
            return quad.vertices[0].x == x && quad.vertices[0].y == y
                && std::any_of(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(), [&](const auto &entry) {
                    return entry.texture == quad.material.getTexture() && entry.text == text;
                });
        });
    };
    const std::string endpoint = "127.0.0.1:26660";
    constexpr auto guidance = "The host controls this session. It ends when the host leaves.";
    constexpr auto listed = "Directory: Listed";
    constexpr auto registering = "Directory: Registering…";
    constexpr auto unavailable = "Directory: Unavailable • Retry publication (F5)";
    for (const auto &size : {std::pair{850, 700}, std::pair{1280, 720}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        for (bool dedicated : {false, true}) for (bool host : {false, true}) for (bool retained : {false, true}) {
            f.lobby(host, retained);
            f.menu.setupScroll = 0;
            snap.publicSession = dedicated;
            snap.endpoint = {"127.0.0.1", 26660};
            snap.directoryAvailable = true;
            std::vector<std::string> legacyDetails;
            if (dedicated) {
                if (!host) legacyDetails.push_back("Guest");
                legacyDetails.push_back("Endpoint: " + endpoint);
            } else {
                legacyDetails.push_back(std::string(host ? "" : "Guest • ") + "Network session • " + endpoint);
            }
            for (const auto journey : {Journey::Lobby, Journey::Reconnecting, Journey::HostEnded}) {
                snap.journey = journey;
                const bool live = journey == Journey::Lobby && !retained;
                f.draw();
                const std::string expectedTitle = std::string(host ? "Network Lobby (Host)" : "NETWORK LOBBY")
                    + (journey == Journey::Lobby ? "" : " • LAST CONFIRMED");
                unsigned titles = 0, endpoints = 0;
                std::vector<std::string> details;
                for (const auto &quad : f.recorder.quads) for (const auto &entry : f.font.fontCache.entryList) {
                    if (entry.texture != quad.material.getTexture()) continue;
                    const auto &text = entry.text;
                    const auto &position = quad.vertices[0];
                    if (text.find(endpoint) != std::string::npos) ++endpoints;
                    if (text.find("Network Lobby") == 0 || text.find("NETWORK LOBBY") == 0) {
                        ++titles;
                        D6R_REQUIRE_EQ(expectedTitle, text);
                        D6R_REQUIRE(position.x == 30 && position.y == 550);
                        D6R_REQUIRE(quad.vertices[2].x <= 824 && quad.vertices[2].y <= 566);
                        D6R_REQUIRE_EQ(Color::WHITE, quad.material.getColor());
                    }
                    if (position.x >= 24 && position.x < 826 && position.y >= 508 && position.y < 548) {
                        D6R_REQUIRE(text != "Host" && text.find("Host • ") != 0);
                        D6R_REQUIRE(text.find("Dedicated session") == std::string::npos);
                    }
                    if (position.x == 42 && position.y >= 508 && position.y <= 528 && text != listed) {
                        details.push_back(text);
                        D6R_REQUIRE(quad.vertices[2].x <= 816);
                    }
                }
                D6R_REQUIRE_EQ(1u, titles);
                if (live) {
                    D6R_REQUIRE_EQ(1u, endpoints);
                    D6R_REQUIRE(details.empty());
                    const auto &title = reviewTextQuad(f, expectedTitle);
                    const auto &address = reviewTextQuad(f, endpoint);
                    D6R_REQUIRE_EQ(title.vertices[0].y, address.vertices[0].y);
                    D6R_REQUIRE(address.vertices[0].x >= title.vertices[2].x + 12);
                    D6R_REQUIRE_EQ(820.0f, address.vertices[2].x);
                    D6R_REQUIRE_EQ(Color::WHITE, address.material.getColor());
                    D6R_REQUIRE_EQ(!host, textAt("Guest", 42, 532));
                } else if (dedicated) {
                    D6R_REQUIRE_EQ(legacyDetails, details);
                    D6R_REQUIRE(textAt("Endpoint: " + endpoint, 42, 508));
                    D6R_REQUIRE_EQ(!host, textAt("Guest", 42, 528));
                } else {
                    D6R_REQUIRE_EQ(legacyDetails, details);
                    D6R_REQUIRE(textAt(legacyDetails.front(), 42, host ? 528 : 516));
                }
                D6R_REQUIRE_EQ(dedicated && !host, textAt(guidance, live ? 104 : 42, live ? 532 : 488));
                D6R_REQUIRE_EQ(host && !dedicated, textAt(listed, 42, live ? 528 : 504));
                D6R_REQUIRE(!f.text(registering) && !f.text(unavailable));
                if (journey == Journey::Reconnecting)
                    D6R_REQUIRE(f.text(dedicated && host ? "HOST • RECONNECTING" : "RECONNECTING"));
                if (journey == Journey::HostEnded)
                    D6R_REQUIRE(f.text("HOST ENDED SESSION") && f.text("Return to main menu"));

                const int firstRoleY = live ? (host ? (dedicated ? 484 : 464) : 456)
                        : retained && !host && !dedicated ? 440 : !retained && host ? 422 : 416;
                D6R_REQUIRE(textAt("Host", 42, firstRoleY));
                D6R_REQUIRE(textAt("Connected", 142, firstRoleY) && textAt("Ready", 254, firstRoleY));
                if (!retained || (!host && !dedicated))
                    D6R_REQUIRE(textAt("Guest 2", 42, firstRoleY - 18));
                if (!retained) {
                    const int firstOwnerY = host ? 310 : 322;
                    D6R_REQUIRE(textAt("Host", 78, firstOwnerY));
                    D6R_REQUIRE(textAt("Guest 2", 78, firstOwnerY - 24));
                }
            }
            if (host && !dedicated) {
                snap.journey = Journey::Lobby;
                snap.directoryAvailable = false;
                snap.directoryRegistering = true;
                f.draw();
                D6R_REQUIRE(textAt(registering, 42, retained ? 504 : 528) && !f.text(listed) && !f.text(unavailable));
                snap.directoryRegistering = false;
                f.draw();
                D6R_REQUIRE(f.text(unavailable) && !f.text(listed) && !f.text(registering));
            }
        }
        for (bool host : {false, true}) {
            f.lobby(host);
            snap.publicSession = true;
            snap.journey = Journey::Match;
            snap.canonical->phase = Network::Replication::Phase::ActiveRound;
            f.draw();
            D6R_REQUIRE(textAt(host ? "Host • Dedicated session • Connected" : "Guest • Dedicated session • Connected",
                               20, 20));
            D6R_REQUIRE(!f.text("Network Lobby (Host)") && !f.text("NETWORK LOBBY"));
        }
    }
}

D6R_TEST_CASE("UX-NET-04 current totals and first readiness blocker stay in their own regions") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    for (bool retained: {false, true}) {
        f.lobby(true, retained);
        menu.runtime.current.endpoint = {"127.0.0.1", 26660};
        auto &state = *menu.runtime.current.canonical;
        // A reserved guest stays in the two admitted participants and owns two
        // slots even though it is not connected and some rows are offscreen.
        auto third = state.players.back();
        third.playerId = 103; third.rosterPosition = 2;
        state.players.push_back(third);
        if (retained) {
            // The retained departure update can precede the roster rebuild.
            auto historical = third;
            historical.playerId = 104; historical.ownerParticipantId = 3; historical.rosterPosition = 3;
            historical.lifeState = Network::Replication::LifeState::Departed;
            state.players.push_back(historical);
            state.participants.push_back({3, false, Network::Replication::ConnectionState::Connected, false, {104}});
        }
        auto &guest = state.participants[1];
        guest.ownedPlayerIds.push_back(third.playerId);
        guest.connection = Network::Replication::ConnectionState::Reconnecting;
        if (!retained) state.messages.status = "Lobby updated.";
        f.draw();

        const auto requireText = [&](const std::string &text, int x, int y) {
            auto count = 0;
            for (const auto &quad: f.recorder.quads)
                for (const auto &entry: f.font.fontCache.entryList)
                    if (entry.texture == quad.material.getTexture() && entry.text == text
                        && quad.vertices[0].x == x && quad.vertices[0].y == y)
                        ++count;
            D6R_REQUIRE_EQ(1, count);
        };
        requireText("2", retained ? 384 : 552, retained ? 458 : 502);
        requireText("3", retained ? 384 : 552, retained ? 394 : 354);
        requireText("Waiting for Guest 2 to reconnect.", 42, 116);
        if (!retained) requireText("Lobby updated.", 42, 144);
        requireText("Not Ready", 48, 58);
        if (retained) requireText("Network session • 127.0.0.1:26660", 42, 528);
        else {
            D6R_REQUIRE_EQ(550.0f, reviewTextQuad(f, "127.0.0.1:26660").vertices[0].y);
            D6R_REQUIRE(f.text("Reconnecting") && !f.text("Network Lobby (Host) • LAST CONFIRMED"));
        }
        D6R_REQUIRE(f.text("Directory: Unavailable • Retry publication (F5)"));
        D6R_REQUIRE(!f.text("Session is still running. Share the endpoint for direct connection."));
        D6R_REQUIRE(!f.text("Optional scripts are disabled for network play."));
        D6R_REQUIRE(!f.text("Ready / Not ready"));

        guest.connection = Network::Replication::ConnectionState::Connected;
        for (bool hostReady: {false, true}) {
            state.participants.front().ready = hostReady;
            f.draw();
            const std::string reason = hostReady ? "Waiting for Guest 2 to be ready."
                                                 : "Waiting for Host to be ready.";
            const auto &quad = reviewTextQuad(f, reason);
            requireText(reason, 136, 58);
            D6R_REQUIRE(quad.vertices[2].x <= 400); // Start's focus outline begins at x=406.
            const auto copies = std::count_if(f.recorder.quads.begin(), f.recorder.quads.end(),
                    [&](const auto &draw) { return draw.material.getTexture() == quad.material.getTexture(); });
            D6R_REQUIRE_EQ(1, copies);
            requireText(hostReady ? "Not Ready" : "Ready", hostReady ? 48 : 64, 58);
        }
        f.lobby(false, retained);
        f.draw();
        requireText("Ready", 130, 58);
        D6R_REQUIRE(!f.text("Waiting for Guest 2 to be ready."));
        D6R_REQUIRE(f.text("Host settings and authoritative roster order are read-only."));

        // Exercise the full critical copy at the largest possible guest ordinal.
        f.lobby(true, retained);
        auto &full = *menu.runtime.current.canonical;
        full.participants[1].ready = true;
        for (unsigned id = 3; id <= 15; ++id) {
            auto player = full.players.front();
            player.playerId = 100 + id; player.ownerParticipantId = id; player.rosterPosition = id - 1;
            full.players.push_back(player);
            full.participants.push_back(
                    {id, false, Network::Replication::ConnectionState::Connected, id != 15, {player.playerId}});
        }
        f.draw();
        const std::string longest = "Waiting for Guest 15 to be ready.";
        requireText(longest, 136, 58);
        const auto &reason = reviewTextQuad(f, longest);
        D6R_REQUIRE(reason.vertices[2].x <= 400);
        const auto copies = std::count_if(f.recorder.quads.begin(), f.recorder.quads.end(),
                [&](const auto &draw) { return draw.material.getTexture() == reason.material.getTexture(); });
        D6R_REQUIRE_EQ(1, copies);
    }
}

D6R_TEST_CASE("UX-NET-04 readiness uses the same footer hit region per role in both layouts") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    const auto click = [&](int x, int y) { f.click(x, y); f.click(x, y, false); };
    for (bool dedicated: {false, true}) for (bool retained: {false, true}) for (bool host: {false, true}) {
        f.lobby(host, retained);
        menu.runtime.current.publicSession = dedicated;
        if (host && !dedicated) menu.runtime.supervisor = std::make_unique<Client::HostServiceSupervisor>();
        auto &commands = host && !dedicated ? menu.runtime.pendingHostCommands : menu.runtime.pendingGuestCommands;
        const auto inert = [&](int x, int y) {
            click(x, y);
            D6R_REQUIRE_EQ(0, menu.focus);
            D6R_REQUIRE(commands.empty());
        };
        if (!retained) inert(100, host ? 96 : 176); // Former button position.
        inert(host ? 128 : 260, 66); // Right edge is exclusive.
        if (host) inert(150, 66); // The named reason and the old width are not part of the target.

        click(host ? 127 : 259, 66);
        D6R_REQUIRE_EQ(2, menu.focus);
        D6R_REQUIRE_EQ(std::size_t(1), commands.size());
        if (host && !dedicated) {
            D6R_REQUIRE(commands.front() == Network::HostComposition::serializeAction(Network::HostComposition::Kind::NotReady));
        } else {
            const auto action = Network::Lifecycle::deserializeParticipantAction(commands.front());
            D6R_REQUIRE(action && action->kind == (host ? Network::Lifecycle::ParticipantActionKind::NotReady
                                                         : Network::Lifecycle::ParticipantActionKind::Ready));
        }
        f.draw();
        D6R_REQUIRE(f.frame(38, 52, host ? 92 : 224, 28, 2));
        commands.clear();
        menu.runtime.supervisor.reset();
    }
}

D6R_TEST_CASE("UX-NET-04 all-ready feedback shares the Start row without taking an action target") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    const std::string ready = "All participants are ready.";
    const auto click = [&](int x, int y) { f.click(x, y); f.click(x, y, false); };
    for (bool dedicated: {false, true}) for (bool retained: {false, true}) {
        f.lobby(true, retained);
        menu.runtime.current.publicSession = dedicated;
        if (!dedicated) menu.runtime.supervisor = std::make_unique<Client::HostServiceSupervisor>();
        auto &commands = dedicated ? menu.runtime.pendingGuestCommands : menu.runtime.pendingHostCommands;
        auto &state = *menu.runtime.current.canonical;
        state.participants[1].ready = true;
        f.draw();
        const auto &status = reviewTextQuad(f, ready);
        const auto &start = reviewTextQuad(f, "Start match");
        D6R_REQUIRE_EQ(58, status.vertices[0].y);
        D6R_REQUIRE_EQ(start.vertices[0].y, status.vertices[0].y);
        D6R_REQUIRE_EQ(400, status.vertices[2].x); // Eight pixels clear of Start match.
        D6R_REQUIRE_EQ(1, std::count_if(f.recorder.quads.begin(), f.recorder.quads.end(),
                [&](const auto &quad) { return quad.material.getTexture() == status.material.getTexture(); }));
        D6R_REQUIRE(!f.text("Waiting for Guest 2 to be ready."));
        D6R_REQUIRE(!f.text("End session") && f.text("End for All"));
        click(300, 66);
        D6R_REQUIRE_EQ(0, menu.focus);
        D6R_REQUIRE(menu.runtime.pendingHostCommands.empty() && menu.runtime.pendingGuestCommands.empty());
        click(500, 66);
        D6R_REQUIRE_EQ(14, menu.focus);
        D6R_REQUIRE_EQ(std::size_t(1), commands.size());
        D6R_REQUIRE(commands.front() == Network::HostComposition::serializeAction(Network::HostComposition::Kind::StartMatch));
        commands.clear();
        click(720, 66); f.draw();
        D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::End);
        D6R_REQUIRE(f.text("End session for everyone?") && f.text("End session"));
        menu.confirmation = NetworkMenu::Confirmation::None;
        menu.runtime.supervisor.reset();

        f.lobby(false, retained);
        menu.runtime.current.canonical->participants[1].ready = true;
        f.draw();
        D6R_REQUIRE(!f.text(ready) && !f.text("Start match") && !f.text("End for All"));
        D6R_REQUIRE(f.text("Leave session"));
    }
}

D6R_TEST_CASE("UX-NET-04 composed lobby keeps fifteen owned slots pointer targets and Guest permissions independent of layout") {
    ReviewMenuFixture f;
    const auto &controls = f.service.getControlsManager().get(0);
    // Deterministic draw/input extremes, not live admission or native capture evidence.
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1920, 1080}})
        for (bool dedicated: {false, true}) for (bool host: {true, false}) for (bool retained: {false, true}) {
            f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
            f.lobby(host, retained); f.menu.runtime.current.publicSession = dedicated;
            auto &state = *f.menu.runtime.current.canonical;
            state.players.clear(); f.menu.localPlayers.clear();
            for (auto &participant: state.participants) participant.ownedPlayerIds.clear();
            const auto local = host ? 1u : 2u;
            for (unsigned slot = 0; slot < 15; ++slot) {
                Network::Replication::PlayerState player;
                player.playerId = 101 + slot; player.ownerParticipantId = local;
                player.rosterPosition = slot; player.displayName = "Slot " + std::to_string(slot + 1);
                state.players.push_back(player); state.participants[host ? 0 : 1].ownedPlayerIds.push_back(player.playerId);
                f.menu.localPlayers.push_back({player.displayName, &controls, controls.getDescription()});
            }
            f.menu.runtime.players = f.menu.localPlayers;
            f.menu.runtime.sampledActions.resize(15);
            const auto fingerprint = lobbyConfigurationFingerprint(f.menu.runtime.snapshot());
            const float scale = std::min(1.35f, std::min(float(size.first) / 850, float(size.second) / 700));
            const int tx = (size.first - int(850 * scale)) / 2, ty = (size.second - int(700 * scale)) / 2;
            const auto click = [&](int x, int y) {
                f.menu.pointerHeld = false;
                f.click(tx + int(x * scale), ty + int(y * scale));
                f.click(tx + int(x * scale), ty + int(y * scale), false);
            };
            const auto wheel = [&](int x, int y, int amount) {
                f.menu.mouseWheelEvent(MouseWheelEvent(tx + int(x * scale), ty + int(y * scale), 0, amount));
            };
            const int rows = host ? 7 : 6;
            const int firstRow = host ? 310 : 322;
            const int lastRow = firstRow - (rows - 1) * 24;
            if (!retained) {
                wheel(360, firstRow, 100);
                f.draw();
                D6R_REQUIRE(f.text("Slot " + std::to_string(rows)));
                D6R_REQUIRE(!f.text("Slot " + std::to_string(rows + 1)));
                const auto headingY = reviewTextQuad(f, "Order").vertices[0].y;
                click(360, lastRow - 6); // Below the last field is not an edit or ready target.
                D6R_REQUIRE_EQ(30, f.menu.focus);
                click(170, lastRow + 3);
                D6R_REQUIRE_EQ(2 * (rows - 1), f.menu.focus);
                f.key(SDLK_TAB); f.key(SDLK_TAB);
                f.draw();
                D6R_REQUIRE_EQ(2 * rows, f.menu.focus);
                D6R_REQUIRE_EQ(1, f.menu.setupScroll);
                D6R_REQUIRE(f.text("Slot " + std::to_string(rows + 1)));
                D6R_REQUIRE_EQ(headingY, reviewTextQuad(f, "Order").vertices[0].y);
                D6R_REQUIRE(f.frame(164, lastRow - 5, 184, 24, 2));
                wheel(360, lastRow, -100);
                D6R_REQUIRE_EQ(15 - rows, f.menu.setupScroll);
                f.draw();
                D6R_REQUIRE(f.text("Slot 15"));
                if (host) {
                    if (!dedicated) f.menu.runtime.supervisor = std::make_unique<Client::HostServiceSupervisor>();
                    auto &commands = dedicated ? f.menu.runtime.pendingGuestCommands : f.menu.runtime.pendingHostCommands;
                    commands.clear();
                    click(545, lastRow - 6);
                    D6R_REQUIRE(commands.empty());
                    click(545, lastRow + 3);
                    D6R_REQUIRE_EQ(54, f.menu.focus); // Last of fifteen reorder actions.
                    D6R_REQUIRE_EQ(std::size_t(1), commands.size());
                    D6R_REQUIRE(commands.front() == Network::HostComposition::serializeRosterMove(115, -1));
                    commands.clear();
                    f.menu.runtime.supervisor.reset();
                } else {
                    click(545, lastRow + 3);
                    D6R_REQUIRE_EQ(30, f.menu.focus); // Read-only Order column for Guest.
                }
            }
            for (unsigned slot = 0; slot < 15; ++slot) {
                f.menu.focus = slot * 2; f.menu.syncLobbyScroll(f.menu.runtime.snapshot()); f.draw();
                if (retained) {
                    D6R_REQUIRE(f.text("Person: Slot " + std::to_string(slot + 1)));
                    D6R_REQUIRE(f.frame(46, 350, 180, 22, 2));
                    D6R_REQUIRE(f.text("State: Completed"));
                    D6R_REQUIRE_EQ(0, f.menu.retainedResultPlan(state).layout.navigation.height);
                    D6R_REQUIRE(!f.text("<") && !f.text(">"));
                    click(230, 376); // The old controls location no longer activates the field.
                    D6R_REQUIRE_EQ(static_cast<int>(slot * 2), f.menu.focus);
                    click(230, 359);
                } else {
                    const int first = std::min(f.menu.setupScroll, 15 - rows);
                    const int row = firstRow - (static_cast<int>(slot) - first) * 24;
                    D6R_REQUIRE(row >= lastRow && row <= firstRow);
                    D6R_REQUIRE(f.text("Slot " + std::to_string(slot + 1)));
                    D6R_REQUIRE(f.frame(164, row - 5, 184, 24, 2));
                    click(360, row + 3);
                }
                D6R_REQUIRE_EQ(static_cast<int>(slot * 2 + 1), f.menu.focus);
                D6R_REQUIRE_EQ(fingerprint, lobbyConfigurationFingerprint(f.menu.runtime.snapshot()));
            }
            if (retained) {
                const int ownedControlFocus = f.menu.focus;
                const int membershipScroll = f.menu.setupScroll;
                wheel(100, 200, -1); // The fitting scoreboard is not a membership surface.
                D6R_REQUIRE_EQ(ownedControlFocus, f.menu.focus);
                D6R_REQUIRE_EQ(membershipScroll, f.menu.setupScroll);
                D6R_REQUIRE_EQ(0, f.menu.retainedScroll.vertical);
                wheel(100, 422, -1); // Scrolling membership still advances its offset and focus.
                D6R_REQUIRE_EQ(30, f.menu.focus);
                D6R_REQUIRE_EQ(membershipScroll + 1, f.menu.setupScroll);
            }
            if (!host) {
                f.menu.runtime.pendingHostCommands.clear(); f.menu.runtime.pendingGuestCommands.clear();
                click(retained ? 420 : 600, retained ? 448 : 438); // A host-only Mode row is inert for Guest.
                D6R_REQUIRE(f.menu.runtime.pendingHostCommands.empty() && f.menu.runtime.pendingGuestCommands.empty());
                D6R_REQUIRE_EQ(fingerprint, lobbyConfigurationFingerprint(f.menu.runtime.snapshot()));
                f.draw(); D6R_REQUIRE(f.text("Leave session") && !f.text("End for All") && !f.text("End session"));
                D6R_REQUIRE(!f.text("↻") && !f.text("Directory: Unavailable • Retry publication (F5)"));
            }
        }
}

D6R_TEST_CASE("UX-NET-04 aligned participant body contains maximum membership at both scroll extremes") {
    ReviewMenuFixture f;
    for (bool dedicated: {false, true}) for (bool host: {true, false}) for (bool retained: {false, true}) {
        f.lobby(host, retained);
        f.menu.runtime.current.publicSession = dedicated;
        auto &state = *f.menu.runtime.current.canonical;
        state.participants.clear();
        for (unsigned index = 0; index < 15; ++index)
            state.participants.push_back({index + 1, index == 0,
                Network::Replication::ConnectionState::Connected, false, {101 + index}});
        for (unsigned scroll: {0, 7, 14}) {
            f.menu.setupScroll = scroll;
            f.recorder.quads.clear(); f.recorder.draws.clear();
            f.menu.drawPlayers(f.menu.runtime.snapshot());
            const unsigned visible = retained ? (host || dedicated ? 1 : 2) : (host ? (dedicated ? 6 : 5) : 4);
            std::size_t columns = 0;
            for (const auto &quad: f.recorder.quads) {
                if (quad.material.getTexture() == Texture{}) continue;
                ++columns;
                // All four textual columns fit the white body, not its fixed heading.
                D6R_REQUIRE(quad.vertices[0].y >= (retained ? 412 : (host ? 382 : 394)));
                D6R_REQUIRE(quad.vertices[2].y <= (retained ? (host || dedicated ? 434 : 458)
                                                           : (host ? (dedicated ? 500 : 480) : 472)));
            }
            D6R_REQUIRE_EQ(std::size_t(visible * 4), columns);
            if (scroll == 14) D6R_REQUIRE(f.text("Guest 15"));
        }
    }
}

D6R_TEST_CASE("UX-NET-04 wheel handler reaches every participant in three and fifteen person lobbies") {
    ReviewMenuFixture f;
    for (unsigned count: {3, 15}) for (bool dedicated: {false, true}) for (bool host: {true, false}) for (bool retained: {false, true}) {
        f.lobby(host, retained);
        f.menu.runtime.current.publicSession = dedicated;
        auto &state = *f.menu.runtime.current.canonical;
        const auto examplePlayer = state.players.front();
        state.participants.clear(); state.players.clear();
        for (unsigned index = 0; index < count; ++index) {
            state.participants.push_back({index + 1, index == 0,
                index % 2 ? Network::Replication::ConnectionState::Reconnecting
                          : Network::Replication::ConnectionState::Connected, false, {101 + index}});
            auto player = examplePlayer;
            player.playerId = 101 + index; player.ownerParticipantId = index + 1;
            player.rosterPosition = index; player.displayName = "Person " + std::to_string(index + 1);
            state.players.push_back(player);
        }
        const auto wheel = [&](int amount) {
            f.menu.mouseWheelEvent(MouseWheelEvent(200, 420, 0, amount));
            f.menu.syncLobbyScroll(f.menu.runtime.snapshot()); // Same production clamp after traversal/update.
        };
        const auto drawParticipants = [&] {
            f.recorder.quads.clear(); f.recorder.draws.clear();
            f.menu.drawPlayers(f.menu.runtime.snapshot()); // Do not mistake a roster owner label for a participant row.
        };
        wheel(100); // Reset through input, not setupScroll injection.
        D6R_REQUIRE_EQ(0, f.menu.setupScroll);
        std::set<unsigned> seen;
        for (unsigned step = 0; step < count; ++step) {
            drawParticipants();
            for (unsigned index = 0; index < count; ++index)
                if (f.text(index == 0 ? "Host" : "Guest " + std::to_string(index + 1))) seen.insert(index);
            wheel(-1);
        }
        D6R_REQUIRE_EQ(std::size_t(count), seen.size());
        const int maximum = std::max(0, static_cast<int>(count) - (retained ? 1 : (host ? (dedicated ? 6 : 5) : 4)));
        D6R_REQUIRE_EQ(maximum, f.menu.setupScroll);
        wheel(-100); D6R_REQUIRE_EQ(maximum, f.menu.setupScroll);
        drawParticipants(); D6R_REQUIRE(f.text("Guest " + std::to_string(count)));
        if (!retained) {
            f.draw();
            D6R_REQUIRE(f.text("Person " + std::to_string(count)));
            D6R_REQUIRE(f.text("PARTICIPANTS") && f.text("PLAYERS AND CONTROLS"));
        }
        wheel(100); D6R_REQUIRE_EQ(0, f.menu.setupScroll);
        drawParticipants(); D6R_REQUIRE(f.text("Host"));
        D6R_REQUIRE(f.menu.runtime.pendingHostCommands.empty());
        D6R_REQUIRE(f.menu.runtime.pendingGuestCommands.empty());
    }
}

D6R_TEST_CASE("NET-SOLO setup count and ready one-player lobby retain existing Start controls") {
    ReviewMenuFixture f;
    f.menu.setupScreen = NetworkMenu::SetupScreen::Host;
    f.draw();
    requireHostRosterCount(f, 1);
    f.lobby();
    auto &state = *f.menu.runtime.current.canonical;
    state.participants.pop_back(); state.players.pop_back();
    std::string reason;
    D6R_REQUIRE(f.menu.startEligible(f.menu.runtime.snapshot(), reason));
    D6R_REQUIRE(f.menu.confirmation == NetworkMenu::Confirmation::None);
    state.participants.front().ready = false;
    D6R_REQUIRE(!f.menu.startEligible(f.menu.runtime.snapshot(), reason));
    D6R_REQUIRE(reason.find("to be ready") != std::string::npos);
}

D6R_TEST_CASE("NET-ADM waiting and final-round feedback stay contained and clear on authoritative transitions") {
    ReviewMenuFixture f;
    f.lobby(false);
    auto &state = *f.menu.runtime.current.canonical;
    f.video.screen = ScreenParameters(1280, 720, 24, 24, 0, false);
    f.menu.runtime.current.journey = Client::NetworkJourney::Match;
    state.phase = Network::Replication::Phase::ActiveRound;
    state.currentRoundNumber = 2; state.completedRounds = 1; state.settings.roundLimit = 3;
    state.score.players = {{101}, {102}}; state.score.ranking = {101, 102};
    state.players[1].lifeState = Network::Replication::LifeState::Waiting;
    f.draw();
    D6R_REQUIRE(f.text("Your players join next round."));
    D6R_REQUIRE(f.text("2. Lin  0 • Waiting"));
    D6R_REQUIRE(f.text("Guest • LAN session • Connected"));
    D6R_REQUIRE(f.text("Leave session"));
    state.phase = Network::Replication::Phase::RoundSummary;
    state.score.winner.noWinner = true;
    for (const unsigned countdown: {360u, 300u}) {
        state.roundEndCountdown = countdown;
        f.draw(); D6R_REQUIRE(f.text("Your players join next round."));
    }
    state.phase = Network::Replication::Phase::ActiveRound; state.currentRoundNumber = 3;
    state.score.winner.noWinner = false;
    f.draw();
    D6R_REQUIRE(f.text("Waiting for the next match."));
    D6R_REQUIRE(!f.text("Your players join next round."));
    state.phase = Network::Replication::Phase::RoundSummary;
    f.draw();
    D6R_REQUIRE(!f.text("Waiting for the next match.") && !f.text("Your players join next round."));
    state.phase = Network::Replication::Phase::ActiveRound;
    state.players[1].lifeState = Network::Replication::LifeState::Alive;
    f.draw(); D6R_REQUIRE(!f.text("Waiting for the next match."));
    D6R_REQUIRE(!f.text("2. Lin  0 • Waiting"));
}

D6R_TEST_CASE("NET-ADM ongoing and final browser and join contexts do not promise immediate play") {
    BrowserPresentationFixture f;
    for (const auto &phase: {"started", "final-round"}) {
        f.menu.setupScreen = NetworkMenu::SetupScreen::Browser;
        f.row.phase = phase; f.selected();
        const std::string expected = std::string(phase) == "started"
            ? "Match in progress. Your players join next round if admitted."
            : "Final round in progress. You may not play in this match if admitted.";
        D6R_REQUIRE(f.row.joinable() && f.detailText().find(expected) != std::string::npos);
        f.menu.browserSelection = f.row;
        f.menu.setupScreen = NetworkMenu::SetupScreen::Join;
        f.draw(); D6R_REQUIRE(f.text(expected));
        f.menu.browserSelection.reset();
        f.draw(); D6R_REQUIRE(!f.text("Round 1 in progress. You will play immediately if admitted."));
    }
}

D6R_TEST_CASE("VA-SOLO-01 NET-10 ongoing and final details coexist with upper Refresh and single footer") {
    BrowserPresentationFixture f;
    const std::string confirmation = "The host confirms availability when you connect.";
    const std::string reachability = "A listing does not guarantee reachability.";
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1280, 900}, std::pair{1920, 1080}})
    for (const auto &phase: {"started", "final-round"}) for (const bool pagination: {false, true}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.menu.setupScreen = NetworkMenu::SetupScreen::Browser;
        f.row.phase = phase;
        const std::string context = std::string(phase) == "started"
            ? "Match in progress. Your players join next round if admitted."
            : "Final round in progress. You may not play in this match if admitted.";
        f.deliver({true, {f.row}, pagination ? "cursor-next" : ""});
        f.menu.selectedListing = f.row.id; f.menu.focus = pagination ? 5 : 0; f.draw();
        D6R_REQUIRE(f.detailText().find(context) != std::string::npos);
        D6R_REQUIRE(!f.text(confirmation) && !f.text(reachability));
        std::vector<std::pair<float, float>> details;
        for (const auto &draw: f.recorder.quads) {
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                [&](const auto &entry) { return entry.texture == draw.material.getTexture(); });
            if (entry == f.font.fontCache.entryList.end() || draw.vertices[0].x != 40
                || draw.vertices[0].y < 116 || draw.vertices[0].y >= 236) continue;
            const auto &quad = draw;
            D6R_REQUIRE(quad.vertices[2].x <= 421);
            D6R_REQUIRE(quad.vertices[0].y >= 116 && quad.vertices[2].y <= 228);
            for (const auto &vertex: quad.vertices) {
                const auto point = quad.view * vertex;
                D6R_REQUIRE(point.x >= 0 && point.x <= size.first && point.y >= 0 && point.y <= size.second);
            }
            details.emplace_back(quad.vertices[0].y, quad.vertices[2].y);
        }
        D6R_REQUIRE_EQ(std::size_t(6), details.size()); // Four separate fields and two lines of context.
        std::sort(details.begin(), details.end());
        for (std::size_t index = 1; index < details.size(); ++index)
            D6R_REQUIRE(details[index - 1].second <= details[index].first);
        D6R_REQUIRE(f.frame(32, 108, 786, 128, 1));
        D6R_REQUIRE(f.fill(32, 32, 250, 32, Color(192)));
        D6R_REQUIRE(f.fill(300, 32, 250, 32, Color(192)));
        D6R_REQUIRE(f.fill(568, 32, 250, 32, Color(192)));
        D6R_REQUIRE(f.fill(706, 518, 112, 24, Color(192)));
        D6R_REQUIRE(!f.fill(560, 28, 256, 32, Color(192)));
        D6R_REQUIRE(f.text("Refresh") && f.text("Direct connect") && f.text("Back"));
        D6R_REQUIRE(f.menu.browserFocusEnabled(1));
    }
    f.menu.selectedListing.clear(); f.menu.focus = 0; f.draw();
    D6R_REQUIRE(!f.text(confirmation));
}

D6R_TEST_CASE("Non-final Local counter fits below all twelve Team rows without altering Tab or unlimited") {
    ReviewMenuFixture f;
    auto controls = PlayerControls::keyboardControls("Counter", f.application.input,
        SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    std::vector<Person> people;
    people.reserve(15);
    for (int i = 0; i < 8; ++i) people.emplace_back("Player " + std::to_string(i + 1), nullptr);
    std::vector<Game::PlayerDefinition> definitions;
    for (auto &person: people)
        definitions.emplace_back(person, PlayerSkinColors(Color::WHITE), f.application.menu->defaultPlayerSounds, *controls);
    TeamDeathMatch mode(4, false);
    auto &game = *f.application.game;
    f.application.gameSettings.setMaxRounds(99);
    game.start(definitions, {"levels/duel_01.json"}, {}, mode);
    game.setPlayedRounds(12); // The existing accumulated count, not rounds remaining.
    WorldRenderer local(f.service, game);
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1280, 900}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.recorder.quads.clear(); f.recorder.draws.clear();
        local.roundOverSummary(true);
        const auto &counter = requireScoreCounter(f, "Rounds: 12|99");
        const auto panel = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [](const auto &q) {
            return q.material.getTexture() == Texture{} && q.material.getColor() == Color(255,255,255,80);
        });
        D6R_REQUIRE(panel != f.recorder.quads.end());
        D6R_REQUIRE_EQ(568.0f, panel->vertices[2].y - panel->vertices[0].y); // Twelve 32px rows and three 8px separators.
        D6R_REQUIRE_EQ(float(size.first), panel->vertices[0].x + panel->vertices[2].x);
        D6R_REQUIRE_EQ(float((size.second - 568) / 2), panel->vertices[0].y);
        const auto headingY = reviewTextQuad(f, "---SCORE---").vertices[0].y;
        D6R_REQUIRE_EQ(panel->vertices[2].y - 64, headingY);
        const auto panelWidth = panel->vertices[2].x - panel->vertices[0].x;
        std::size_t rowFills = 0;
        for (const auto &quad: f.recorder.quads) {
            if (quad.material.getTexture() != Texture{} || quad.vertices[0].x != panel->vertices[0].x + 16
                    || quad.vertices[2].x != panel->vertices[2].x - 16
                    || quad.vertices[2].y - quad.vertices[0].y != 32) continue;
            ++rowFills;
            D6R_REQUIRE(quad.vertices[0].y - (counter.vertices[2].y + 2) >= 12);
        }
        D6R_REQUIRE_EQ(std::size_t(12), rowFills);
        const auto counterX = counter.vertices[0].x;
        for (const auto &sample : {std::pair{6.0f, "Next in 6s"}, std::pair{4.01f, "Next in 5s"},
                                   std::pair{4.0f, "Next in 4s"}, std::pair{0.01f, "Next in 1s"}}) {
            game.getRound().gameOverWait = sample.first;
            f.recorder.quads.clear();
            local.roundOverSummary(true);
            D6R_REQUIRE_EQ(counterX, requireScoreCounter(f, "Rounds: 12|99", sample.second).vertices[0].x);
        }
        game.getRound().gameOverWait = 0;
        game.setPlayedRounds(12345); f.application.gameSettings.setMaxRounds(99999);
        f.recorder.quads.clear(); f.recorder.draws.clear(); local.roundOverSummary(true);
        requireScoreCounter(f, "Rounds: 12345|99999");
        const auto samePanel = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [](const auto &q) {
            return q.material.getTexture() == Texture{} && q.material.getColor() == Color(255,255,255,80);
        });
        D6R_REQUIRE(samePanel != f.recorder.quads.end());
        D6R_REQUIRE_EQ(std::max(panelWidth, 630.0f), samePanel->vertices[2].x - samePanel->vertices[0].x);
        D6R_REQUIRE_EQ(headingY, reviewTextQuad(f, "---SCORE---").vertices[0].y);
        for (bool unlimited: {false, true}) {
            f.application.gameSettings.setMaxRounds(unlimited ? 0 : 99);
            f.recorder.quads.clear(); f.recorder.draws.clear(); local.roundOverSummary(false);
            D6R_REQUIRE(!f.text("Rounds: 12345|99999") && !f.text("Rounds: 12345|99") && !f.text("Rounds: 12345|0"));
            D6R_REQUIRE(f.text("---SCORE---"));
            D6R_REQUIRE(!f.text("Next in 1s") && !f.text("End of Game"));
        }
        game.setPlayedRounds(12); f.application.gameSettings.setMaxRounds(99);
    }
    // The full four-team ranking can be taller than a supported client. Its
    // existing unscrolled allocation may overflow above, not clip the footer.
    for (int i = 8; i < 15; ++i) {
        people.emplace_back("Player " + std::to_string(i + 1), nullptr);
        definitions.emplace_back(people.back(), PlayerSkinColors(Color::WHITE),
                                 f.application.menu->defaultPlayerSounds, *controls);
    }
    f.video.screen = ScreenParameters(1280, 720, 24, 24, 0, false);
    game.start(definitions, {"levels/duel_01.json"}, {}, mode);
    game.setPlayedRounds(12);
    f.recorder.quads.clear(); f.recorder.draws.clear(); local.roundOverSummary(true);
    D6R_REQUIRE_EQ(14.0f, requireScoreCounter(f, "Rounds: 12|99").vertices[0].y);
}

D6R_TEST_CASE("Local resumed round status fits full console limits without scaling other labels or scores") {
    ReviewMenuFixture f;
    // Keep recorded text handles separate from the real arena textures.
    f.recorder.uploads = 100000;
    f.application.gameSettings.setShowRanking(false);
    auto controls = PlayerControls::keyboardControls("Counter limit", f.application.input,
        SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    Person ada("Ada", nullptr), bea("Bea", nullptr);
    const auto &sounds = f.application.menu->defaultPlayerSounds;
    const std::vector<Game::PlayerDefinition> definitions{
        {ada, PlayerSkinColors(Color::WHITE), sounds, *controls},
        {bea, PlayerSkinColors(Color::WHITE), sounds, *controls}
    };
    auto &game = *f.application.game;
    DeathMatch mode;
    const auto endRound = [&](Int32 played, Int32 limit) {
        f.application.gameSettings.setMaxRounds(limit);
        game.setPlayedRounds(played);
        game.start(definitions, {"levels/duel_01.json"}, {}, mode);
        auto &loser = game.getPlayers().back();
        loser.setBonus(BonusType::NONE, 0);
        D6R_REQUIRE(loser.hit(1000));
        game.getRound().checkWinner();
        D6R_REQUIRE(game.getRound().hasWinner());
        D6R_REQUIRE_EQ(played + 1, game.getPlayedRounds());
    };
    // RecordingRenderer has no offscreen framebuffer. This fixture observes
    // the real winner-to-overlay dispatch without drawing the cached backdrop.
    struct RecordingTarget : RendererTarget {
        void record(RenderCallback callback) override { callback(); }
        void apply(const Color &) override {}
    };
    const auto draw = [&](int width) {
        f.video.screen = ScreenParameters(width, 700, 24, 24, 0, false);
        WorldRenderer local(f.service, game);
        local.target = std::make_unique<RecordingTarget>();
        local.prerender();
        f.recorder.quads.clear();
        f.recorder.draws.clear();
        local.render();
    };
    const auto scoreStrips = [&] {
        std::vector<std::pair<float, float>> bounds;
        for (const auto &q: f.recorder.quads)
            if (q.material.getTexture() == Texture{} && q.material.getColor() == Color::BLUE
                    && q.vertices[2].y - q.vertices[0].y == 36)
                bounds.emplace_back(q.vertices[0].x, q.vertices[2].x);
        return bounds;
    };
    constexpr Int32 maxRounds = 2147483647;
    endRound(0, maxRounds);
    draw(850);
    requireScoreCounter(f, "Rounds: 1|2147483647", "Next in 6s");
    const auto &ordinaryRow = reviewTextQuad(f, "Ada", 32);
    const auto rowX = ordinaryRow.vertices[0].x;
    const auto rowY = ordinaryRow.vertices[0].y;
    D6R_REQUIRE_EQ((std::vector<std::pair<float, float>>(2, {89, 761})), scoreStrips());

    endRound(maxRounds - 2, maxRounds);
    for (const auto &variant : {std::tuple{850, 27, 16, 834}, std::tuple{905, 29, 16, 889},
                               std::tuple{1280, 32, 160, 1120}}) {
        const auto [width, height, left, right] = variant;
        draw(width);
        const auto &rounds = requireScoreCounter(f, "Rounds: 2147483646|2147483647", "Next in 6s", height);
        D6R_REQUIRE_EQ(float(29 * height) / 2, rounds.vertices[2].x - rounds.vertices[0].x);
        D6R_REQUIRE_EQ((std::vector<std::pair<float, float>>(2, {left, right})), scoreStrips());
        const auto &row = reviewTextQuad(f, "Ada", 32);
        D6R_REQUIRE_EQ(rowX + float(width / 2 - 425), row.vertices[0].x);
        D6R_REQUIRE_EQ(rowY, row.vertices[0].y);
        D6R_REQUIRE_EQ(32.0f, row.vertices[2].y - row.vertices[0].y);
    }

    endRound(maxRounds - 1, maxRounds);
    // The full count fits at the supported minimum; force the same fallback with a narrower client.
    for (const auto &[width, height, left, right]: {std::tuple{850, 32, 121, 729}, std::tuple{600, 29, 16, 584}}) {
        draw(width);
        D6R_REQUIRE_EQ((std::vector<std::pair<float, float>>(2, {left, right})), scoreStrips());
        const auto &rounds = reviewTextQuad(f, "Rounds: 2147483647");
        const auto &completion = reviewTextQuad(f, "End of Game");
        const int midpoint = (left + right) / 2;
        D6R_REQUIRE_EQ(float(height), rounds.vertices[2].y - rounds.vertices[0].y);
        D6R_REQUIRE_EQ(float(18 * height) / 2, rounds.vertices[2].x - rounds.vertices[0].x);
        D6R_REQUIRE(std::abs(rounds.vertices[0].x + rounds.vertices[2].x - (left + midpoint)) <= 1);
        D6R_REQUIRE(rounds.vertices[0].x >= left + 8 && rounds.vertices[2].x <= midpoint - 8);
        D6R_REQUIRE_EQ(Color::WHITE, rounds.material.getColor());
        D6R_REQUIRE_EQ(32.0f, completion.vertices[2].y - completion.vertices[0].y);
        D6R_REQUIRE(std::abs(completion.vertices[0].x + completion.vertices[2].x - (midpoint + right)) <= 1);
        D6R_REQUIRE(std::abs(rounds.vertices[0].y + rounds.vertices[2].y -
                             completion.vertices[0].y - completion.vertices[2].y) <= 1);
        D6R_REQUIRE(!f.text("Next in 6s"));
    }

    for (const auto limit: {0, -1}) {
        endRound(0, limit);
        draw(850);
        D6R_REQUIRE_EQ(std::size_t(1), scoreStrips().size());
        D6R_REQUIRE(!f.text("Rounds: 1|" + std::to_string(limit)));
        D6R_REQUIRE(!f.text("Next in 6s") && !f.text("End of Game"));
    }
}

D6R_TEST_CASE("Compact local final uses the actual interim frame strip and score glyph positions") {
    ReviewMenuFixture f;
    auto controls = PlayerControls::keyboardControls("Compact", f.application.input,
        SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    std::vector<Person> people;
    people.reserve(3);
    for (const auto *name: {"Ada", "Bea", "Cora"}) people.emplace_back(name, nullptr);
    std::vector<Game::PlayerDefinition> definitions;
    for (auto &person: people)
        definitions.emplace_back(person, PlayerSkinColors(Color::WHITE), f.application.menu->defaultPlayerSounds, *controls);
    DeathMatch mode;
    f.application.gameSettings.setMaxRounds(1);
    auto &game = *f.application.game;
    game.start(definitions, {"levels/duel_01.json"}, {}, mode);
    WorldRenderer local(f.service, game);
    for (const auto size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1280, 900},
                           std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.recorder.quads.clear(); f.recorder.draws.clear();
        local.roundOverSummary(false);
        const auto panel = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [](const auto &q) {
            return q.material.getTexture() == Texture{} && q.material.getColor() == Color(255,255,255,80);
        });
        D6R_REQUIRE(panel != f.recorder.quads.end());
        const auto plan = local.finalSummaryPlan();
        D6R_REQUIRE_EQ(float(plan.layout.panel.x), panel->vertices[0].x);
        D6R_REQUIRE_EQ(float(size.second - plan.layout.panel.y - plan.layout.panel.height), panel->vertices[0].y);
        D6R_REQUIRE_EQ(float(plan.layout.panel.x + plan.layout.panel.width), panel->vertices[2].x);
        D6R_REQUIRE_EQ(float(size.second - plan.layout.panel.y), panel->vertices[2].y);
        const auto &strip = reviewTextQuad(f, "---SCORE---");
        for (const auto &text: plan.commands)
            if (text.text == "---SCORE---") {
                D6R_REQUIRE_EQ(float(text.bounds.x), strip.vertices[0].x);
                D6R_REQUIRE_EQ(float(size.second - text.bounds.y - 32), strip.vertices[0].y);
            }
        for (const auto *name: {"Ada", "Bea", "Cora"}) {
            const auto &interim = reviewTextQuad(f, name);
            const auto found = std::find_if(plan.commands.begin(), plan.commands.end(), [&](const auto &c) {
                return c.text == name;
            });
            D6R_REQUIRE(found != plan.commands.end());
            D6R_REQUIRE_EQ(float(found->bounds.x), interim.vertices[0].x);
            D6R_REQUIRE_EQ(float(size.second - found->bounds.y - 32), interim.vertices[0].y);
        }
    }
}

D6R_TEST_CASE("Non-final network panel contains the counter while status and action pointer bounds remain separate") {
    ReviewMenuFixture f;
    namespace R = Network::Replication;
    namespace S = NetworkRoundSummary;
    for (bool host: {true, false}) for (bool degraded: {false, true})
        for (const auto &size: {std::pair{850,700}, std::pair{1280,720}, std::pair{1280,900}}) {
        f.lobby(host); f.menu.confirmation = NetworkMenu::Confirmation::None;
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        auto &snap = f.menu.runtime.current;
        snap.journey = Client::NetworkJourney::Match;
        snap.presentation.degraded = snap.presentation.resynchronizing = degraded;
        auto &state = *snap.canonical;
        state.phase = R::Phase::RoundSummary; state.currentRoundNumber = 12; state.settings.roundLimit = 99;
        state.roundEndCountdown = 360; state.score.winner.noWinner = true;
        if (degraded) {
            state.players.clear(); state.score.ranking.clear(); state.score.players.clear();
            state.settings.mode = "Team deathmatch"; state.settings.teamCount = 4;
            state.score.teamRanking = {1,2,3,4};
            for (unsigned i=0;i<15;++i) {
                R::PlayerState player;
                player.playerId=101+i; player.ownerParticipantId=1+i%2;
                player.displayName="Player "+std::to_string(i)+std::string(44,'W');
                player.team=1+i%4;
                state.players.push_back(player); state.score.ranking.push_back(player.playerId);
                state.score.players.push_back({player.playerId});
            }
        }
        state.players[host ? 0 : 1].lifeState = R::LifeState::Waiting;
        if (!degraded) { state.score.ranking = {101,102}; state.score.players = {{101},{102}}; }
        const auto waitingId = state.players[host ? 0 : 1].playerId;
        state.score.players.erase(std::remove_if(state.score.players.begin(),state.score.players.end(),
            [&](const auto &row) { return row.playerId==waitingId; }),state.score.players.end());
        const int statusRows = static_cast<int>(f.menu.matchStatus(snap, size.first).rows.size());
        const auto footer = S::footer(statusRows);
        const auto layout = S::layout(S::rows(state), "Round outcome: No winner", size.first, size.second, 0, statusRows);
        for (auto countdown: {360u,240u}) {
            state.roundEndCountdown = countdown; f.draw();
            const auto &counter = requireScoreCounter(f, "Rounds: 12|99", countdown > 300 ? "Next in 6s" : "Next in 4s");
            const auto fill = [&](int x, int y, int width, int height, Color color) {
                return std::any_of(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &q) {
                    return q.material.getTexture() == Texture{} && q.material.getColor() == color
                        && q.vertices[0].x == x && q.vertices[0].y == y
                        && q.vertices[2].x == x + width && q.vertices[2].y == y + height;
                });
            };
            D6R_REQUIRE_EQ(degraded ? 2 : 1, statusRows);
            D6R_REQUIRE(fill(16,16,size.first-32,footer.statusHeight,Color(0,0,255,179)));
            D6R_REQUIRE(fill(16,footer.actionY,size.first-400,24,Color(0,0,255,179)));
            D6R_REQUIRE(fill(size.first-184,footer.actionY,168,34,Color(192)));
            D6R_REQUIRE_EQ(host, fill(size.first-368,footer.actionY,168,34,Color(192)));
            D6R_REQUIRE_EQ(degraded ? 72 : 56, footer.actionY);
            D6R_REQUIRE_EQ(16, footer.actionY - (16 + footer.statusHeight));
            D6R_REQUIRE(layout.phaseY >= footer.actionY + 34 + 16);
            const auto &phase = reviewTextQuad(f, countdown > 300 ? "World active • 1s" : "Round frozen");
            D6R_REQUIRE_EQ(float(layout.phaseY), phase.vertices[0].y);
            const auto &outcome = reviewTextQuad(f, "Round outcome: No winner");
            D6R_REQUIRE(phase.vertices[2].y < outcome.vertices[0].y);
            D6R_REQUIRE(outcome.vertices[2].y + 16 <= layout.bottom);
            D6R_REQUIRE_EQ(layout.bottom + layout.height - 64, reviewTextQuad(f,"---SCORE---").vertices[0].y);
            D6R_REQUIRE(layout.bottom >= layout.outcomeY + int(layout.outcomeRows.size())*18+16);
            for (const auto &quad: f.recorder.quads) {
                const auto entry=std::find_if(f.font.fontCache.entryList.begin(),f.font.fontCache.entryList.end(),
                    [&](const auto &value) { return value.texture==quad.material.getTexture(); });
                if (entry==f.font.fontCache.entryList.end()) continue;
                if (entry->text.find("Player ")==0 || entry->text.find('|')==0) {
                    D6R_REQUIRE(quad.vertices[0].y >= counter.vertices[2].y + 2 + 12);
                    if (layout.positionY) D6R_REQUIRE(quad.vertices[0].y >= layout.positionY + 16);
                    D6R_REQUIRE(quad.vertices[2].y<=layout.scoreY-32);
                    D6R_REQUIRE(quad.vertices[0].x>=layout.tableLeft);
                    D6R_REQUIRE(quad.vertices[2].x<=layout.tableLeft+layout.tableWidth);
                }
            }
        }
        f.menu.focus = 0;
        const auto clickWithoutAction = [&](int x, int y) {
            f.click(x, y); f.click(x, y, false);
            D6R_REQUIRE(f.menu.confirmation == NetworkMenu::Confirmation::None && f.menu.focus == 0);
        };
        clickWithoutAction(size.first / 2, layout.bottom + 32); // In-panel backing is not interactive.
        clickWithoutAction(size.first / 2, 32); // Old counter slot is no longer reserved.
        clickWithoutAction(size.first - 100, footer.actionY + 56 + 10); // Retired action row.
        clickWithoutAction(size.first - 100, footer.actionY - 1);
        clickWithoutAction(size.first - 100, footer.actionY + 35);
        f.click(size.first-100,footer.actionY+10);
        D6R_REQUIRE(f.menu.confirmation == (host ? NetworkMenu::Confirmation::End : NetworkMenu::Confirmation::Leave));
        f.click(size.first-100,footer.actionY+10,false);
        f.menu.confirmation = NetworkMenu::Confirmation::None;
        if (host) {
            snap.publicSession = true; // Observe the actual Advance action queued by a controller.
            f.menu.focus = 0;
            clickWithoutAction(size.first - 280, footer.actionY + 56 + 10);
            D6R_REQUIRE(f.menu.runtime.pendingGuestCommands.empty());
            f.click(size.first - 280, footer.actionY + 10);
            D6R_REQUIRE_EQ(std::size_t(1), f.menu.runtime.pendingGuestCommands.size());
            D6R_REQUIRE_EQ(Network::HostComposition::serializeAction(Network::HostComposition::Kind::AdvanceRound),
                           f.menu.runtime.pendingGuestCommands.front());
            f.click(size.first - 280, footer.actionY + 10, false);
            f.menu.runtime.pendingGuestCommands.clear();
            snap.publicSession = false;
        } else {
            clickWithoutAction(size.first - 280, footer.actionY + 10);
        }
        // Excluded live/final-delay/unlimited paths retain their old action/status positions.
        for (int excluded = 0; excluded < 3; ++excluded) {
            state.phase = excluded == 0 ? R::Phase::ActiveRound : R::Phase::RoundSummary;
            state.currentRoundNumber = excluded == 1 ? 99 : 12;
            state.settings.roundLimit = excluded == 2 ? 0 : 99;
            f.draw();
            D6R_REQUIRE(!f.text("Rounds: 12|99") && !f.text("Rounds: 12|0"));
            D6R_REQUIRE(std::none_of(f.recorder.quads.begin(),f.recorder.quads.end(),[](const auto &q) {
                return q.material.getTexture()==Texture{} && q.material.getColor()==Color::BLACK
                    && q.vertices[0].y==16 && q.vertices[2].y==56;
            }));
            const auto action = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &q) {
                return q.material.getTexture() == Texture{} && q.material.getColor() == Color(192)
                    && q.vertices[0].x == size.first-184 && q.vertices[0].y == 84;
            });
            D6R_REQUIRE(action != f.recorder.quads.end());
            f.click(size.first-100,94);
            D6R_REQUIRE(f.menu.confirmation == (host ? NetworkMenu::Confirmation::End : NetworkMenu::Confirmation::Leave));
            f.click(size.first-100,94,false); f.menu.confirmation = NetworkMenu::Confirmation::None;
        }
    }
}

D6R_TEST_CASE("Player-hosted match omits unavailable directory status and pointer retry while F5 and lobby retry remain") {
    ReviewMenuFixture f;
    namespace R = Network::Replication;
    auto &runtime = f.menu.runtime;
    f.lobby();
    runtime.current.journey = Client::NetworkJourney::Match;
    auto &state = *runtime.current.canonical;
    state.currentRoundNumber = 1; state.settings.roundLimit = 2; state.roundEndCountdown = 240;
    constexpr auto unavailable = "Directory: Unavailable • Retry publication (F5)";
    constexpr auto listed = "Directory: Listed";
    constexpr auto registering = "Directory: Registering…";
    for (const auto phase: {R::Phase::ActiveRound, R::Phase::RoundSummary}) {
        state.phase = phase;
        const int width = phase == R::Phase::RoundSummary ? 1280 : 850;
        const int height = phase == R::Phase::RoundSummary ? 900 : 700;
        f.video.screen = ScreenParameters(width, height, 24, 24, 0, false);
        const int statusY = 16;
        // An idle publisher records retry as pending without starting a network worker.
        runtime.publisher = std::make_unique<Client::DirectoryPublisher>();
        f.click(100, statusY + 24); f.click(100, statusY + 24, false);
        D6R_REQUIRE(!runtime.publisher->busy());
        f.draw();
        D6R_REQUIRE(!f.text(unavailable));
        D6R_REQUIRE(f.text("Host • LAN session • Connected"));
        requireNoStaticMatchNotices(f);
        const auto bar = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color(0,0,255,179)
                && quad.vertices[0].x == 16 && quad.vertices[0].y == statusY && quad.vertices[2].x == width - 16;
        });
        D6R_REQUIRE(bar != f.recorder.quads.end());
        D6R_REQUIRE_EQ(24.0f, bar->vertices[2].y - bar->vertices[0].y);
        f.key(SDLK_F5); D6R_REQUIRE(runtime.publisher->busy());

        runtime.current.directoryAvailable = true; f.draw(); D6R_REQUIRE(f.text(listed));
        runtime.current.directoryAvailable = false;
        runtime.current.directoryRegistering = true; f.draw(); D6R_REQUIRE(f.text(registering));
        runtime.current.directoryRegistering = false;
    }
    f.video.screen = ScreenParameters(850, 700, 24, 24, 0, false);
    state.phase = R::Phase::ActiveRound;
    runtime.current.directoryAvailable = true;
    runtime.current.presentation.degraded = runtime.current.presentation.resynchronizing = true;
    f.draw();
    const auto &role = reviewTextQuad(f, "Host • LAN session • Connected");
    const auto &directory = reviewTextQuad(f, listed);
    const auto &quality = reviewTextQuad(f,
            "Network connection degraded. • Last confirmed state • Synchronizing current state…");
    D6R_REQUIRE_EQ(20.0f, quality.vertices[0].x);
    D6R_REQUIRE_EQ(role.vertices[2].y, directory.vertices[0].y);
    D6R_REQUIRE_EQ(directory.vertices[2].y, quality.vertices[0].y);
    D6R_REQUIRE(quality.vertices[2].x <= 830 && quality.vertices[2].y < 84);
    requireNoStaticMatchNotices(f);
    runtime.current.directoryAvailable = false;
    runtime.current.presentation.degraded = runtime.current.presentation.resynchronizing = false;
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        const float scale = std::min(float(size.first) / 850, float(size.second) / 700);
        const auto click = [&](int x, int y) {
            const int px = (size.first - int(850 * scale)) / 2 + int(x * scale);
            const int py = (size.second - int(700 * scale)) / 2 + int(y * scale);
            f.click(px, py); f.click(px, py, false);
        };
        for (bool retained: {false, true}) {
            f.lobby(true, retained);
            runtime.publisher = std::make_unique<Client::DirectoryPublisher>();
            f.draw(); D6R_REQUIRE(f.text(unavailable));
            const int retryY = retained ? 512 : 534;
            const auto &retry = reviewTextQuad(f, unavailable);
            D6R_REQUIRE(retry.vertices[0].y >= retryY - 10 && retry.vertices[2].y < 548);
            click(100, retained ? 534 : 512);
            D6R_REQUIRE(!runtime.publisher->busy());
            click(100, retryY);
            D6R_REQUIRE(runtime.publisher->busy());

            runtime.publisher = std::make_unique<Client::DirectoryPublisher>();
            runtime.current.directoryRegistering = true;
            f.draw(); D6R_REQUIRE(f.text(registering) && !f.text(unavailable));
            click(100, retryY);
            D6R_REQUIRE(!runtime.publisher->busy());
            runtime.current.directoryAvailable = true;
            runtime.current.directoryRegistering = false;
            f.draw(); D6R_REQUIRE(f.text(listed) && !f.text(unavailable));
            click(100, retryY);
            runtime.current.directoryAvailable = false;
            click(100, retryY); // Unavailable, but the retry button has not been painted yet.
            D6R_REQUIRE(!runtime.publisher->busy());
            f.key(SDLK_F5);
            D6R_REQUIRE(runtime.publisher->busy());

            runtime.publisher = std::make_unique<Client::DirectoryPublisher>();
            f.draw(); D6R_REQUIRE(f.text(unavailable));
            runtime.current.canonical->result.available = !retained; // Still eligible, but the layout moved.
            const int newRetryY = retained ? 534 : 512;
            click(100, retryY);
            click(100, newRetryY);
            D6R_REQUIRE(!runtime.publisher->busy());
            f.draw(); D6R_REQUIRE(f.text(unavailable));
            click(100, retryY);
            D6R_REQUIRE(!runtime.publisher->busy());
            click(100, newRetryY);
            D6R_REQUIRE(runtime.publisher->busy());
        }
    }
}

D6R_TEST_CASE("Non-final renderer paints full-client countdown curtain before readable score and status overlays only") {
    ReviewMenuFixture f;
    namespace R = Network::Replication;
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 900}}) {
        f.lobby();
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.menu.runtime.current.journey = Client::NetworkJourney::Match;
        auto &state = *f.menu.runtime.current.canonical;
        state.phase = R::Phase::RoundSummary; state.currentRoundNumber = 1; state.settings.roundLimit = 2;
        state.score.ranking = {101, 102}; state.score.players = {{101}, {102}};
        state.round = R::RoundState{}; state.round->level = "levels/duel_01.json";
        f.menu.worldPresenter.setCanonicalLevels({state.round->level});
        for (auto countdown: {360u, 300u, 180u, 0u}) {
            state.roundEndCountdown = countdown; f.draw();
            const auto color = NetworkRoundSummary::curtainColor(state);
            const auto curtain = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
                return quad.material.getTexture() == Texture{} && quad.material.getColor() == color;
            });
            D6R_REQUIRE(curtain != f.recorder.quads.end());
            D6R_REQUIRE_EQ(0.0f, curtain->vertices[0].x); D6R_REQUIRE_EQ(0.0f, curtain->vertices[0].y);
            D6R_REQUIRE_EQ(float(size.first), curtain->vertices[2].x);
            D6R_REQUIRE_EQ(float(size.second), curtain->vertices[2].y);
            D6R_REQUIRE_EQ(BlendFunc::SrcAlpha, curtain->blend);
            const auto panel = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
                return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color(255,255,255,80);
            });
            D6R_REQUIRE(panel != f.recorder.quads.end() && curtain < panel);
            const auto status = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
                return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color(0,0,255,179);
            });
            D6R_REQUIRE(status != f.recorder.quads.end() && panel < status);
            D6R_REQUIRE(f.text("Rounds: 1|2") && f.text("Advance round") && f.text("End session"));
            D6R_REQUIRE_EQ(countdown, state.roundEndCountdown);
        }
        const auto noRoundCurtain = [&] {
            f.draw();
            requireNoStaticMatchNotices(f);
            D6R_REQUIRE(std::none_of(f.recorder.quads.begin(), f.recorder.quads.end(), [](const auto &quad) {
                const auto c = quad.material.getColor();
                return quad.material.getTexture() == Texture{} && c.getRed() == 128 && c.getGreen() == 0 && c.getBlue() == 0;
            }));
        };
        state.currentRoundNumber = 2; noRoundCurtain(); // Excluded final-round delay.
        state.phase = R::Phase::ActiveRound; state.currentRoundNumber = 1; noRoundCurtain();
        f.key(SDLK_TAB); noRoundCurtain(); // Active Tab does not inherit the round curtain.
        D6R_REQUIRE(f.text("AUTHORITATIVE SCORE • SESSION ONLY"));
        f.key(SDLK_TAB);
    }
}

D6R_TEST_CASE("Non-final ordinary Local Play and network draw the same table with plain red dead names") {
    namespace R = Network::Replication;
    for (bool teams: {false, true}) {
        ReviewMenuFixture f;
        auto controls = PlayerControls::keyboardControls("Parity", f.application.input,
            SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
        std::array<Person, 2> people{Person("Mäple", nullptr), Person("Oak", nullptr)};
        std::vector<Game::PlayerDefinition> definitions;
        for (auto &person: people)
            definitions.emplace_back(person, PlayerSkinColors(Color::WHITE), f.application.menu->defaultPlayerSounds, *controls);
        DeathMatch solo;
        TeamDeathMatch teamMode(2, false);
        auto &game = *f.application.game;
        auto &mode = teams ? static_cast<GameMode &>(teamMode) : static_cast<GameMode &>(solo);
        f.application.gameSettings.setMaxRounds(2);
        game.start(definitions, {"levels/duel_01.json"}, {}, mode);
        game.getPlayers()[0].die();
        people[0].addKills(4).addAssistances(3).addDeaths(2);
        people[1].addKills(2).addAssistances(1);
        // An odd viewport catches centering differences; the multibyte name
        // also verifies that the network prefers the local width when it fits.
        f.video.screen = ScreenParameters(1281, 901, 24, 24, 0, false);
        WorldRenderer local(f.service, game);
        f.recorder.quads.clear(); f.recorder.draws.clear();
        local.roundOverSummary(false);
        const auto localTable = f.recorder.quads;
        D6R_REQUIRE_EQ(Color::RED, reviewTextQuad(f, "Mäple").material.getColor());
        D6R_REQUIRE_EQ(Color::YELLOW, reviewTextQuad(f, "Oak").material.getColor());

        f.lobby();
        auto &state = *f.menu.runtime.current.canonical;
        state.phase = R::Phase::RoundSummary; state.currentRoundNumber = 1; state.settings.roundLimit = 2;
        state.roundEndCountdown = 240;
        state.players[0].displayName = "Mäple"; state.players[0].lifeState = R::LifeState::Dead;
        state.players[1].displayName = "Oak";
        state.score.ranking = {101, 102};
        state.score.players = {{101}, {102}};
        for (std::size_t i = 0; i < people.size(); ++i) {
            auto &score = state.score.players[i];
            score.kills = people[i].getKills(); score.assists = people[i].getAssistances();
            score.deaths = people[i].getDeaths(); score.cumulativePoints = people[i].getTotalPoints();
        }
        state.score.winner.winnerPlayerIds = {102};
        if (teams) {
            state.settings.mode = "Team deathmatch"; state.settings.teamCount = 2;
            state.players[0].team = 1; state.players[1].team = 2;
            state.score.teamRanking = {1, 2};
            state.score.winner.winningTeam = 2; // Bravo won this round despite Alpha's cumulative lead.
        }
        f.recorder.quads.clear(); f.recorder.draws.clear();
        f.menu.drawRoundSummary(f.menu.runtime.snapshot(), 1281, 901, 1);
        D6R_REQUIRE(f.recorder.quads.size() > localTable.size());
        for (std::size_t i = 0; i < localTable.size(); ++i) {
            const auto &network = f.recorder.quads[i];
            const auto &local = localTable[i];
            for (std::size_t corner = 0; corner < local.vertices.size(); ++corner) {
                D6R_REQUIRE_EQ(local.vertices[corner].x, network.vertices[corner].x);
                D6R_REQUIRE_EQ(local.vertices[corner].y, network.vertices[corner].y);
            }
            D6R_REQUIRE_EQ(local.material.getColor(), network.material.getColor());
            D6R_REQUIRE_EQ(local.material.getTexture(), network.material.getTexture());
            D6R_REQUIRE_EQ(local.blend, network.blend);
        }
        D6R_REQUIRE(!f.text("Mäple • Dead"));
        D6R_REQUIRE(f.text(teams ? "Round outcome: Team Bravo" : "Round outcome: Oak"));
        D6R_REQUIRE(!f.text("Round outcome: Team 2"));
        if (teams) {
            D6R_REQUIRE(reviewTextQuad(f, "Alpha").vertices[0].y > reviewTextQuad(f, "Bravo").vertices[0].y);
            state.currentRoundNumber = 2; // No changes to the legacy final delay.
            f.recorder.quads.clear(); f.recorder.draws.clear();
            f.menu.drawRoundSummary(f.menu.runtime.snapshot(), 1281, 901, 1);
            D6R_REQUIRE(f.text("Round outcome: Team 2"));
        }
    }
}

D6R_TEST_CASE("Non-final rendered maximum numeric cells and lifecycle labels stay inside their actual text quads") {
    ReviewMenuFixture f;
    namespace R = Network::Replication;
    namespace S = NetworkRoundSummary;
    for (bool team: {false, true}) for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}}) {
        f.lobby();
        auto &state = *f.menu.runtime.current.canonical;
        state.phase = R::Phase::RoundSummary; state.currentRoundNumber = 1; state.settings.roundLimit = 2;
        state.participants.front().connection = R::ConnectionState::Reconnecting;
        state.players[0].displayName = std::string(64, 'W');
        state.players[0].lifeState = R::LifeState::Dead;
        state.players[1].displayName = std::string(64, 'M');
        state.players[1].lifeState = R::LifeState::Departed;
        state.score.players = {{101}, {102}}; state.score.ranking = {101, 102};
        for (auto &score: state.score.players) {
            score.kills = score.assists = score.deaths = std::numeric_limits<std::uint64_t>::max();
            score.cumulativePoints = std::numeric_limits<std::int64_t>::min();
        }
        if (team) { state.players[0].team = state.players[1].team = 1; state.score.teamRanking = {1}; }
        const auto rows = S::rows(state);
        const auto layout = S::layout(rows, "Round outcome: Pending", size.first, size.second);
        f.recorder.quads.clear(); f.recorder.draws.clear();
        f.menu.drawRoundSummary(f.menu.runtime.snapshot(), size.first, size.second, 2);
        bool marker = false, lifecycle = false;
        for (const auto &quad: f.recorder.quads) {
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                [&](const auto &e) { return e.texture == quad.material.getTexture(); });
            if (entry == f.font.fontCache.entryList.end()) continue;
            const bool numeric = !entry->text.empty() && entry->text.front() == '|';
            const bool label = entry->text.find("Reconnecting") != std::string::npos || entry->text.find("Departed") != std::string::npos;
            if (!numeric && !label) continue;
            D6R_REQUIRE_EQ(32.0f, quad.vertices[2].y - quad.vertices[0].y);
            D6R_REQUIRE(quad.vertices[0].x >= layout.tableLeft);
            D6R_REQUIRE(quad.vertices[2].x <= layout.tableLeft + layout.tableWidth);
            if (numeric) {
                D6R_REQUIRE_EQ(float(layout.tableLeft + layout.nameWidth), quad.vertices[0].x);
                D6R_REQUIRE(entry->text.find("-…") != std::string::npos);
                marker = true;
            } else {
                D6R_REQUIRE(quad.vertices[2].x <= layout.tableLeft + layout.nameWidth);
                D6R_REQUIRE(entry->text.find("…") != std::string::npos);
                if (entry->text.find("Reconnecting") != std::string::npos) {
                    D6R_REQUIRE_EQ(Color::RED, quad.material.getColor());
                    lifecycle = true;
                }
            }
        }
        D6R_REQUIRE(marker && lifecycle);
    }
}

D6R_TEST_CASE("Non-final score table supersedes retained Tab and keeps fixed footer and ranking input in both phases") {
    ReviewMenuFixture f;
    namespace S = NetworkRoundSummary;
    namespace R = Network::Replication;
    for (bool host: {true, false}) for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1280, 900}}) {
        f.lobby(host);
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.menu.runtime.current.journey = Client::NetworkJourney::Match;
        auto &state = *f.menu.runtime.current.canonical;
        state.phase = R::Phase::ActiveRound; state.currentRoundNumber = 1; state.settings.roundLimit = 2;
        state.score.winner.noWinner = true;
        state.players.clear(); state.score = {}; state.score.winner.noWinner = true;
        state.settings.mode = "Team deathmatch"; state.settings.teamCount = 4;
        state.score.teamRanking = {3, 1, 4, 2};
        for (unsigned index = 0; index < 15; ++index) {
            R::PlayerState player;
            player.playerId = 101 + index; player.ownerParticipantId = 1 + index % 2;
            player.displayName = "Long player name " + std::to_string(index) + std::string(24, 'W');
            player.team = 1 + index % 4;
            state.players.push_back(player); state.score.ranking.push_back(player.playerId);
            R::ScoreRowState score; score.playerId = player.playerId;
            score.kills = 4; score.assists = 3; score.deaths = 2; score.cumulativePoints = 8;
            state.score.players.push_back(score);
        }
        constexpr auto tabTitle = "AUTHORITATIVE SCORE • SESSION ONLY";
        f.key(SDLK_TAB); f.draw();
        D6R_REQUIRE(f.text(tabTitle));
        D6R_REQUIRE(!f.text("Rounds: 1|2"));
        // The authoritative phase changes without leaving the Match journey.
        state.phase = R::Phase::RoundSummary;
        for (const auto countdown: {360u, 240u}) {
            state.roundEndCountdown = countdown; f.menu.rankingScroll = 0; f.menu.focus = 0;
            const auto rows = S::rows(state);
            const int statusRows = static_cast<int>(f.menu.matchStatus(f.menu.runtime.snapshot(), size.first).rows.size());
            const auto layout = S::layout(rows, "Round outcome: No winner", size.first, size.second, 0, statusRows);
            f.draw();
            D6R_REQUIRE(!f.text(tabTitle));
            f.key(SDLK_TAB);
            D6R_REQUIRE(f.menu.scoreOverlay);
            D6R_REQUIRE(f.text(" K    A   D  K/D  PTS  "));
            D6R_REQUIRE(f.text("|  4|  3|  2| 2.00|   8"));
            D6R_REQUIRE(f.text("Round outcome: No winner"));
            D6R_REQUIRE(f.text(countdown > 300 ? "World active • 1s" : "Round frozen"));
            D6R_REQUIRE(f.text(host ? "End session" : "Leave session"));
            D6R_REQUIRE_EQ(host, f.text("Advance round"));
            D6R_REQUIRE_EQ(host, f.frame(size.first - 370, S::footer(statusRows).actionY - 2, 172, 38, 2));
            const auto *next = countdown > 300 ? "Next in 6s" : "Next in 4s";
            const float counterY = requireScoreCounter(f, "Rounds: 1|2", next).vertices[0].y;
            const auto &firstPosition = reviewTextQuad(f, "Ranking 1–" + std::to_string(layout.count) + "/19");
            const float positionY = firstPosition.vertices[0].y;
            D6R_REQUIRE(positionY >= counterY + 32 + 2 + 12);
            D6R_REQUIRE_EQ(float(layout.positionY), positionY);
            // Texture quads prove the production renderer retains 32px text,
            // numeric containment, and fixed headings rather than merely a model.
            for (const auto &quad: f.recorder.quads) {
                const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                    [&](const auto &e) { return e.texture == quad.material.getTexture(); });
                if (entry == f.font.fontCache.entryList.end()) continue;
                if (entry->text == "---SCORE---" || entry->text.front() == '|') {
                    D6R_REQUIRE_EQ(32.0f, quad.vertices[2].y - quad.vertices[0].y);
                    D6R_REQUIRE(quad.vertices[0].x >= layout.tableLeft - 16);
                    D6R_REQUIRE(quad.vertices[2].x <= layout.left + layout.width - 16);
                    if (entry->text.front() == '|') D6R_REQUIRE(quad.vertices[0].y >= firstPosition.vertices[2].y);
                }
            }
            f.menu.focus = host ? 2 : 1;
            for (std::size_t index = 0; index < layout.maximumFirst; ++index) f.key(SDLK_PAGEDOWN);
            D6R_REQUIRE_EQ(int(layout.maximumFirst), f.menu.rankingScroll);
            f.draw();
            D6R_REQUIRE(!f.text(tabTitle));
            const auto lastPosition = "Ranking " + std::to_string(layout.maximumFirst + 1) + "–19/19";
            D6R_REQUIRE_EQ(positionY, reviewTextQuad(f, lastPosition).vertices[0].y);
            D6R_REQUIRE_EQ(counterY, requireScoreCounter(f, "Rounds: 1|2", next).vertices[0].y);
            const auto keyline = std::find_if(f.recorder.frames.begin(), f.recorder.frames.end(), [&](const auto &frame) {
                return frame.position.x == layout.tableLeft - 4 && frame.size.x == layout.tableWidth + 8
                        && frame.width == 2 && frame.color == Color::BLACK;
            });
            D6R_REQUIRE(keyline != f.recorder.frames.end());
            D6R_REQUIRE(keyline->position.y >= positionY + 16);
            f.menu.mouseWheelEvent(MouseWheelEvent(200, 300, 0, 100));
            D6R_REQUIRE_EQ(0, f.menu.rankingScroll);
            D6R_REQUIRE(f.menu.runtime.pendingHostCommands.empty() && f.menu.runtime.pendingGuestCommands.empty());
        }
        // The final-round delay keeps its legacy dialog, not the retained Tab overlay.
        state.currentRoundNumber = 2; f.draw();
        D6R_REQUIRE(!f.text(tabTitle));
        D6R_REQUIRE(f.menu.scoreOverlay);
        D6R_REQUIRE(!f.text(" K    A   D  K/D  PTS  "));
        state.phase = R::Phase::ActiveRound; f.draw();
        D6R_REQUIRE(f.text(tabTitle));
        D6R_REQUIRE(!f.text("---SCORE---"));
        f.key(SDLK_TAB); f.draw();
        D6R_REQUIRE(!f.text(tabTitle));
    }
}

D6R_TEST_CASE("Network final delay keeps only the session action and legacy ranking controls") {
    ReviewMenuFixture f;
    ReviewController controller(f);
    auto &menu = f.menu;
    namespace R = Network::Replication;
    using Journey = Client::NetworkJourney;
    using Confirmation = NetworkMenu::Confirmation;
    constexpr auto tabTitle = "AUTHORITATIVE SCORE • SESSION ONLY";
    const auto &k6 = f.service.getControlsManager().get(5);
    D6R_REQUIRE_EQ("K6: /879", k6.getDescription());
    const auto &shoot = dynamic_cast<const KeyboardButton &>(k6.getShoot());
    D6R_REQUIRE_EQ(SDLK_PAGEDOWN, shoot.getKeyCode());
    const auto pageDown = [&](bool down) {
        SDL_Event event{};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = SDLK_PAGEDOWN;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event));
        f.application.processEvents(menu);
        D6R_REQUIRE_EQ(down, shoot.isPressed());
        menu.update(0);
    };
    const auto noAction = [&] {
        D6R_REQUIRE(menu.confirmation == Confirmation::None);
        D6R_REQUIRE(menu.runtime.pendingHostCommands.empty() && menu.runtime.pendingGuestCommands.empty());
    };
    for (bool host : {true, false}) {
        f.lobby(host);
        menu.localPlayers.front().controls = &k6;
        menu.runtime.players = menu.localPlayers;
        auto &snap = menu.runtime.current;
        snap.publicSession = true; // Observe attempted host commands without starting a service.
        snap.journey = Journey::Match;
        auto &state = *snap.canonical;
        state.phase = R::Phase::ActiveRound;
        state.currentRoundNumber = state.settings.roundLimit = 2;
        state.completedRounds = 1;
        state.round = R::RoundState{};
        state.round->outcome.noWinner = true;
        state.score.winner.noWinner = true;
        menu.update(0);
        f.key(SDLK_TAB);
        f.draw();
        D6R_REQUIRE(f.text(tabTitle) && menu.scoreOverlay);
        controller.setButton(SDL_CONTROLLER_BUTTON_A, true);
        menu.update(0);
        state.phase = R::Phase::RoundSummary;
        state.roundEndCountdown = 301;
        menu.update(0);
        noAction();
        f.key(SDLK_RETURN); // Live input still owns the active second.
        noAction();

        const auto sessionConfirmation = host ? Confirmation::End : Confirmation::Leave;
        for (const auto &sample : {std::pair{301u, "World active • 1s"},
                                   std::pair{300u, "Round frozen • Final results in 5s"},
                                   std::pair{241u, "Round frozen • Final results in 5s"},
                                   std::pair{240u, "Round frozen • Final results in 4s"},
                                   std::pair{61u, "Round frozen • Final results in 2s"},
                                   std::pair{60u, "Round frozen • Final results in 1s"},
                                   std::pair{1u, "Round frozen • Final results in 1s"},
                                   std::pair{0u, "Round frozen • Final results in 1s"}}) {
            state.roundEndCountdown = sample.first;
            f.draw();
            D6R_REQUIRE(f.text(sample.second) && f.text("Round outcome: No winner") && f.text("Rounds: 2|2"));
            D6R_REQUIRE(!f.text(tabTitle) && menu.scoreOverlay);
            D6R_REQUIRE(f.text(host ? "End session" : "Leave session"));
            D6R_REQUIRE(!f.text("Advance round") && !f.text("End of Game") && !f.text("Return to lobby"));
            D6R_REQUIRE_EQ(16.0f, reviewTextQuad(f, "---SCORE---").vertices[2].y
                                 - reviewTextQuad(f, "---SCORE---").vertices[0].y);
            for (const auto &draw : f.recorder.draws)
                for (const auto &entry : f.font.fontCache.entryList)
                    if (entry.texture == draw.material.getTexture()) {
                        D6R_REQUIRE(entry.text.find("Next round in") == std::string::npos);
                        D6R_REQUIRE(entry.text.find("Next in ") != 0);
                    }
            f.click(570, 94); f.click(570, 94, false); // Former Advance bounds (850px client).
            f.key(SDLK_F9);
            noAction();
            D6R_REQUIRE_EQ(0, menu.focus);
        }
        menu.update(0);
        noAction(); // A held through freezing must not open the session confirmation.
        controller.setButton(SDL_CONTROLLER_BUTTON_A, false);
        menu.update(0);
        f.key(SDLK_DOWN);
        D6R_REQUIRE_EQ(1, menu.focus);
        f.draw();
        D6R_REQUIRE(std::any_of(f.recorder.frames.begin(), f.recorder.frames.end(), [](const auto &frame) {
            return frame.width == 2 && frame.size.x == 742 && frame.color == Color::BLACK;
        }));
        f.key(SDLK_DOWN);
        D6R_REQUIRE_EQ(0, menu.focus); // No third focus stop.
        f.key(SDLK_UP);
        D6R_REQUIRE_EQ(1, menu.focus);
        f.key(SDLK_RETURN); // Ranking activation returns focus, not a session command.
        noAction();
        D6R_REQUIRE_EQ(0, menu.focus);
        // A wide outcome in the legacy dialog constrains its ranking viewport.
        // Exercise the controller's ranking branch rather than only its focus traversal.
        state.settings.mode = "Predator";
        state.players.clear();
        state.score = {};
        for (unsigned index = 0; index < 15; ++index) {
            R::PlayerState player;
            player.playerId = 101 + index;
            player.rosterPosition = index;
            player.displayName = "Marine " + std::to_string(index) + std::string(38, 'W');
            state.players.push_back(player);
            state.score.ranking.push_back(player.playerId);
            state.score.players.push_back({player.playerId});
            if (index != 0) state.score.winner.winnerPlayerIds.push_back(player.playerId);
        }
        state.round->outcome = state.score.winner;
        for (const auto &sample : {std::pair{301u, "World active • 1s"},
                                   std::pair{300u, "Round frozen • Final results in 5s"}}) {
            state.roundEndCountdown = sample.first;
            menu.rankingScroll = 0;
            f.draw();
            D6R_REQUIRE(f.text(sample.second) && !f.text(tabTitle) && menu.scoreOverlay);
            D6R_REQUIRE_EQ(0, menu.focus); // The session action owns focus, not the ranking.
            pageDown(true);
            D6R_REQUIRE_EQ(1, menu.rankingScroll);
            noAction();
            menu.update(0); // Holding K6 Shoot must not acquire a second meaning.
            noAction();
            pageDown(false);
            pageDown(true);
            D6R_REQUIRE_EQ(2, menu.rankingScroll);
            noAction();
            pageDown(false);
            menu.mouseWheelEvent(MouseWheelEvent(300, 180, 0, 1));
            D6R_REQUIRE_EQ(1, menu.rankingScroll);
        }
        menu.rankingScroll = 0;
        controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
        D6R_REQUIRE_EQ(1, menu.focus);
        controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
        D6R_REQUIRE_EQ(1, menu.focus);
        D6R_REQUIRE_EQ(1, menu.rankingScroll);
        controller.pulse(SDL_CONTROLLER_BUTTON_A);
        noAction();
        D6R_REQUIRE_EQ(0, menu.focus);
        controller.setButton(SDL_CONTROLLER_BUTTON_A, true);
        menu.update(0);
        D6R_REQUIRE(menu.confirmation == sessionConfirmation && !menu.confirmationInputArmed);
        menu.update(0);
        D6R_REQUIRE(menu.confirmation == sessionConfirmation && !menu.confirmationInputArmed);
        controller.setButton(SDL_CONTROLLER_BUTTON_A, false);
        menu.update(0);
        D6R_REQUIRE(menu.confirmationInputArmed);
        f.key(SDLK_ESCAPE);
        noAction();

        for (unsigned ticks : {301u, 240u}) {
            state.roundEndCountdown = ticks;
            f.click(750, 94); f.click(750, 94, false);
            D6R_REQUIRE(menu.confirmation == sessionConfirmation);
            f.key(SDLK_ESCAPE);
            noAction();
        }
        if (host) {
            // Same menu and inputs are still allowed to advance an earlier result.
            state.currentRoundNumber = 1; state.completedRounds = 0;
            const auto statusRows = static_cast<int>(menu.matchStatus(menu.runtime.snapshot(), 850).rows.size());
            const int advanceY = NetworkRoundSummary::footer(statusRows).actionY + 10;
            const auto advancedOnce = [&] {
                D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingGuestCommands.size());
                D6R_REQUIRE_EQ(Network::HostComposition::serializeAction(Network::HostComposition::Kind::AdvanceRound),
                               menu.runtime.pendingGuestCommands.front());
                menu.runtime.pendingGuestCommands.clear();
                noAction();
            };
            for (unsigned ticks : {301u, 240u}) {
                state.roundEndCountdown = ticks;
                f.key(SDLK_F9);
                advancedOnce();
                f.click(570, advanceY); f.click(570, advanceY, false);
                advancedOnce();
            }
            f.key(SDLK_RETURN);
            advancedOnce();
            controller.pulse(SDL_CONTROLLER_BUTTON_A);
            advancedOnce();
        }
    }
}

D6R_TEST_CASE("Network final delay cannot dispatch completed actions before NET-06 is rendered") {
    ReviewMenuFixture f;
    ReviewController controller(f);
    auto &menu = f.menu;
    namespace R = Network::Replication;
    using Journey = Client::NetworkJourney;
    const auto noAction = [&] {
        D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::None);
        D6R_REQUIRE(menu.runtime.pendingHostCommands.empty() && menu.runtime.pendingGuestCommands.empty());
    };
    for (bool host : {true, false}) for (bool armedDialog : {false, true}) {
        f.lobby(host);
        menu.runtime.current.publicSession = true;
        auto state = *menu.runtime.current.canonical;
        state.phase = R::Phase::RoundSummary;
        state.currentRoundNumber = state.settings.roundLimit = 1;
        state.roundEndCountdown = 1;
        menu.runtime.applyCanonical(state);
        menu.update(0);
        const auto delay = menu.runtime.snapshot();
        D6R_REQUIRE(delay.journey == Journey::Match);
        f.draw();
        D6R_REQUIRE(f.text("Round frozen • Final results in 1s") && !f.text("End of Game"));
        const auto sessionConfirmation = host ? NetworkMenu::Confirmation::End : NetworkMenu::Confirmation::Leave;
        if (armedDialog) {
            f.click(750, 94); f.click(750, 94, false);
            menu.update(0);
            D6R_REQUIRE(menu.confirmation == sessionConfirmation && menu.confirmationInputArmed);
            f.draw();
            D6R_REQUIRE(f.text(host ? "End session for everyone?" : "Leave session?"));
        }

        state.phase = R::Phase::FinalSummary;
        state.completedRounds = 1;
        state.roundEndCountdown = 0;
        menu.runtime.applyCanonical(state);
        D6R_REQUIRE(menu.runtime.snapshot().journey == Journey::Summary);
        f.key(SDLK_RETURN); // The new snapshot must not accept the old confirmation.
        D6R_REQUIRE(menu.confirmation == (armedDialog ? sessionConfirmation : NetworkMenu::Confirmation::None));
        D6R_REQUIRE(menu.runtime.pendingHostCommands.empty() && menu.runtime.pendingGuestCommands.empty());
        menu.update(0); // As in Application, update follows render and precedes the next input.
        noAction(); // Update dismissed the modal, but did not change the visible frame.
        for (auto key : {SDLK_RETURN, SDLK_SPACE, SDLK_ESCAPE}) {
            f.key(key);
            noAction();
        }
        const auto plan = menu.finalSummaryPlan(menu.runtime.snapshot());
        const auto button = plan.actions.front().bounds;
        const auto clickCompleted = [&] {
            const int x = button.x + 5, y = plan.layout.height - button.y - 5;
            f.click(x, y); f.click(x, y, false);
        };
        clickCompleted();
        noAction();
        controller.pulse(SDL_CONTROLLER_BUTTON_B);
        noAction();
        controller.setButton(SDL_CONTROLLER_BUTTON_A, true);
        menu.update(0);
        noAction();
        f.draw();
        D6R_REQUIRE(f.text("End of Game"));
        menu.update(0);
        noAction(); // Rendering must not replay a held confirm edge.
        controller.setButton(SDL_CONTROLLER_BUTTON_A, false);
        menu.update(0);

        // Interleave completion after hit/focus resolution, before dispatch.
        D6R_REQUIRE_EQ(0, menu.focus);
        menu.activate(SDLK_UNKNOWN, &delay);
        noAction();
        if (armedDialog) clickCompleted(); // A fresh click uses the displayed action bounds.
        else if (host) f.key(SDLK_RETURN);
        else controller.pulse(SDL_CONTROLLER_BUTTON_A);
        if (host) {
            D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingGuestCommands.size());
            D6R_REQUIRE_EQ(Network::HostComposition::serializeAction(Network::HostComposition::Kind::ReturnToLobby),
                           menu.runtime.pendingGuestCommands.front());
            menu.runtime.pendingGuestCommands.clear();
        } else {
            D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::Leave);
            f.key(SDLK_ESCAPE);
        }
        noAction();
    }
}

static void completeFinalDelayBeforeFirstRender(ReviewMenuFixture &f, bool host) {
    auto &menu = f.menu;
    namespace R = Network::Replication;
    using Journey = Client::NetworkJourney;
    f.lobby(host);
    menu.runtime.current.publicSession = true;
    auto state = *menu.runtime.current.canonical;
    state.phase = R::Phase::RoundSummary;
    state.currentRoundNumber = state.settings.roundLimit = 1;
    state.roundEndCountdown = 1;
    menu.runtime.applyCanonical(state);
    menu.update(0);
    f.draw();
    D6R_REQUIRE(f.text("Round frozen • Final results in 1s") && !f.text("End of Game"));

    state.phase = R::Phase::FinalSummary;
    state.completedRounds = 1;
    state.roundEndCountdown = 0;
    menu.runtime.applyCanonical(state);
    menu.update(0); // Completion was observed in the update following the last delay frame.
    D6R_REQUIRE(menu.lastJourney == Journey::Summary);
}

template<typename SetConfirm>
static void requireFinalDelayConfirm(ReviewMenuFixture &f, SetConfirm setConfirm) {
    auto &menu = f.menu;
    using Confirmation = NetworkMenu::Confirmation;
    for (bool host : {true, false}) {
        completeFinalDelayBeforeFirstRender(f, host);
        const auto frame = [&](bool down) {
            setConfirm(down); // Application::processEvents
            f.draw();
            D6R_REQUIRE(f.text("End of Game"));
            menu.update(0);
            D6R_REQUIRE(menu.runtime.pendingHostCommands.empty());
        };
        for (bool down : {true, true, false}) { // Stale edge, held button, then release.
            frame(down);
            D6R_REQUIRE(menu.confirmation == Confirmation::None);
            D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
        }

        frame(true); // A fresh press saw NET-06 during event collection.
        if (host) {
            D6R_REQUIRE(menu.confirmation == Confirmation::None);
            D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingGuestCommands.size());
        } else {
            D6R_REQUIRE(menu.confirmation == Confirmation::Leave && !menu.confirmationInputArmed);
            D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
        }
        frame(true);
        frame(false);
        if (host) {
            D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingGuestCommands.size());
            D6R_REQUIRE_EQ(Network::HostComposition::serializeAction(Network::HostComposition::Kind::ReturnToLobby),
                           menu.runtime.pendingGuestCommands.front());
            menu.runtime.pendingGuestCommands.clear();
        } else {
            D6R_REQUIRE(menu.confirmation == Confirmation::Leave && menu.confirmationInputArmed);
            D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
        }
    }
}

D6R_TEST_CASE("Network final delay does not carry controller Confirm into the first NET-06 frame") {
    ReviewMenuFixture f;
    ReviewController controller(f);
    requireFinalDelayConfirm(f, [&](bool down) { controller.setButton(SDL_CONTROLLER_BUTTON_A, down); });
}

D6R_TEST_CASE("Network final delay does not carry mapped keyboard Confirm into the first NET-06 frame") {
    ReviewMenuFixture f;
    const auto &k2 = f.service.getControlsManager().get(1);
    const auto &shoot = dynamic_cast<const KeyboardButton &>(k2.getShoot());
    D6R_REQUIRE_EQ(SDLK_q, shoot.getKeyCode());
    auto &player = f.menu.localPlayers.front();
    player.controls = &k2;
    player.controlDescription = k2.getDescription();
    f.menu.runtime.players = f.menu.localPlayers;
    const auto setKey = [&](bool down) {
        SDL_Event event{};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = SDLK_q;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event));
        f.application.processEvents(f.menu);
        D6R_REQUIRE_EQ(down, shoot.isPressed());
    };
    requireFinalDelayConfirm(f, setKey);

    // A render without an update can leave the stale keyboard press pending.
    // A new controller press on the displayed summary must keep its own view.
    ReviewController controller(f);
    completeFinalDelayBeforeFirstRender(f, true);
    setKey(true);
    f.draw();
    controller.setButton(SDL_CONTROLLER_BUTTON_A, true);
    f.draw();
    f.menu.update(0);
    const auto &commands = f.menu.runtime.pendingGuestCommands;
    D6R_REQUIRE_EQ(std::size_t(1), commands.size());
    D6R_REQUIRE_EQ(Network::HostComposition::serializeAction(Network::HostComposition::Kind::ReturnToLobby),
                   commands.front());
    controller.setButton(SDL_CONTROLLER_BUTTON_A, false);
    f.menu.update(0); // The still-held Q must not replay after controller release.
    setKey(false);
    f.menu.update(0);
    D6R_REQUIRE_EQ(std::size_t(1), commands.size());
}

D6R_TEST_CASE("NET-05 live finite progress uses the Local Play counter without raw status") {
    namespace R = Network::Replication;
    ReviewMenuFixture f;
    f.lobby();
    auto &snap = f.menu.runtime.current;
    snap.journey = Client::NetworkJourney::Match;
    auto &state = *snap.canonical;
    state.phase = R::Phase::ActiveRound;
    state.round = R::RoundState{};
    state.round->rosterOrder = {101, 102};
    state.currentRoundNumber = 9;
    state.completedRounds = 8;
    state.settings.roundLimit = 12;
    state.messages.status = "active-round";
    state.messages.events = {"An arena event"};
    const std::string counter = "Rounds:   9| 12";
    for (const int height: {720, 900}) {
        f.video.screen = ScreenParameters(1280, height, 24, 24, 0, false);
        f.draw();
        const auto &text = reviewTextQuad(f, counter, 16);
        D6R_REQUIRE_EQ(Color::WHITE, text.material.getColor());
        D6R_REQUIRE_EQ(581.0f, text.vertices[0].x);
        D6R_REQUIRE_EQ(float(height - 20), text.vertices[0].y);
        const auto backing = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color::BLACK
                && quad.vertices[0].x == 572 && quad.vertices[2].x == 708
                && quad.vertices[0].y == height - 21 && quad.vertices[2].y == height - 3;
        });
        D6R_REQUIRE(backing != f.recorder.quads.end());
        D6R_REQUIRE_EQ(BlendFunc::None, backing->blend);
        D6R_REQUIRE(&*backing < &text);
        D6R_REQUIRE(reviewTextQuad(f, "An arena event").vertices[2].x < backing->vertices[0].x);
        D6R_REQUIRE(!f.text("Practice"));
        for (const auto &entry: f.font.fontCache.entryList)
            D6R_REQUIRE(entry.text.find("active-round") == std::string::npos);
    }

    state.settings.roundLimit = 0;
    f.draw();
    D6R_REQUIRE(!f.text(counter) && !f.text("Rounds:   9|  0"));
}

D6R_TEST_CASE("NET-05 practice feedback uses current spawned opposition and local playability") {
    namespace R = Network::Replication;
    ReviewMenuFixture f;
    f.lobby();
    auto &snap = f.menu.runtime.current;
    snap.journey = Client::NetworkJourney::Match;
    auto &state = *snap.canonical;
    state.phase = R::Phase::ActiveRound;
    state.currentRoundNumber = 1;
    state.settings.roundLimit = 3;
    state.round = R::RoundState{};
    state.round->rosterOrder = {101, 102};
    const auto expect = [&](bool practice) {
        f.draw();
        D6R_REQUIRE_EQ(practice, f.text("Practice"));
        if (practice) {
            const auto &label = reviewTextQuad(f, "Practice", 16);
            D6R_REQUIRE_EQ(Color::WHITE, label.material.getColor());
            D6R_REQUIRE_EQ(425.0f, (label.vertices[0].x + label.vertices[2].x) / 2);
            D6R_REQUIRE(label.vertices[2].y < reviewTextQuad(f, "Rounds:   1|  3").vertices[0].y);
        }
    };

    // A reserved, dead opponent is still a member. Waiting or removed is not.
    state.participants[1].connection = R::ConnectionState::Reconnecting;
    state.players[1].lifeState = R::LifeState::Dead;
    expect(false);
    state.players[1].lifeState = R::LifeState::Departed;
    expect(true);
    state.players[1].lifeState = R::LifeState::Waiting;
    state.round->rosterOrder = {101};
    expect(true);
    snap.localParticipantId = 2;
    expect(false);
    D6R_REQUIRE(f.text("Your players join next round."));
    snap.localParticipantId = 1;
    state.players[0].lifeState = R::LifeState::Dead;
    expect(false);
    state.players[0].lifeState = R::LifeState::Alive;

    state.settings.mode = "Team deathmatch";
    state.settings.teamCount = 2;
    state.players[0].team = state.players[1].team = 1;
    state.players[1].lifeState = R::LifeState::Alive;
    state.round->rosterOrder = {101, 102};
    expect(true);
    state.players[1].team = 2;
    state.players[1].lifeState = R::LifeState::Dead;
    expect(false);

    state.settings.mode = "Predator";
    state.settings.teamCount = state.players[0].team = state.players[1].team = 0;
    auto third = state.players[0];
    third.playerId = 103;
    third.rosterPosition = 2;
    state.players.push_back(third);
    state.round->rosterOrder.push_back(103);
    state.players[1].lifeState = R::LifeState::Departed;
    state.players[1].presentationAlpha = state.players[2].presentationAlpha = 51; // Invisibility masks role.
    expect(false); // No accepted history confirms which masked actor is Predator.
    state.players[2].lifeState = R::LifeState::Departed;
    state.players[0].presentationAlpha = 51;
    expect(true); // One spawned actor cannot have opposition, regardless of opacity.

    snap.presentation.resynchronizing = true;
    expect(false);
    D6R_REQUIRE(f.text("Last confirmed state • Synchronizing current state…"));
    D6R_REQUIRE(f.text("Rounds:   1|  3"));
    snap.presentation.resynchronizing = false;
    snap.journey = Client::NetworkJourney::Reconnecting;
    expect(false);
    D6R_REQUIRE(f.text("Host • LAN session • Last confirmed state"));
    snap.journey = Client::NetworkJourney::Match;
    state.phase = R::Phase::RoundSummary;
    state.roundEndCountdown = 360;
    state.score.winner.noWinner = true;
    expect(false);
    D6R_REQUIRE(!f.text("Rounds:   1|  3"));
    D6R_REQUIRE(f.text("World active • 1s") && f.text("Rounds: 1|3"));
}

D6R_TEST_CASE("NET-05 retains confirmed Predator role through Invisibility only in the same round") {
    namespace R = Network::Replication;
    using ConnectionPresentation = Network::Responsiveness::ConnectionPresentationState;
    ReviewMenuFixture f;
    f.lobby();
    auto &runtime = f.menu.runtime;
    auto observed = *runtime.current.canonical;
    observed.phase = R::Phase::ActiveRound;
    observed.matchId = 4;
    observed.currentRoundNumber = 1;
    observed.settings.mode = "Predator";
    observed.settings.roundLimit = 3;
    observed.round = R::RoundState{};
    observed.round->roundId = 6;
    observed.round->roundNumber = 1;
    observed.round->rosterOrder = {101, 102, 103};
    auto marine = observed.players[0];
    marine.playerId = 103;
    marine.rosterPosition = 2;
    marine.displayName = "Ivy";
    observed.players.push_back(marine);
    observed.participants[0].ownedPlayerIds.push_back(marine.playerId);
    observed.players[1].presentationAlpha = 25;

    auto masked = observed;
    masked.players[1].presentationAlpha = masked.players[2].presentationAlpha = 51;
    auto departed = masked;
    departed.players[1].lifeState = R::LifeState::Departed;
    const auto expect = [&](const R::CanonicalState &frame, bool practice,
                            const ConnectionPresentation &presentation = {}) {
        runtime.applyCanonical(frame, presentation);
        f.draw();
        D6R_REQUIRE_EQ(practice, f.text("Practice"));
    };

    // Neither a fresh ambiguous frame nor a retained frame can establish role evidence.
    expect(departed, false);
    f.lobby();
    ConnectionPresentation retained;
    retained.retainingLastConfirmedState = true;
    expect(observed, false, retained);
    expect(departed, false);

    // A positively identified departure also works without earlier role history.
    f.lobby();
    auto visibleDeparture = departed;
    visibleDeparture.players[1].presentationAlpha = 25;
    expect(visibleDeparture, true);

    f.lobby();
    runtime.applyCanonical(observed); // Learn at acceptance even if the frame is never drawn.
    masked.players[1].lifeState = R::LifeState::Dead;
    masked.participants[1].connection = R::ConnectionState::Reconnecting;
    expect(masked, false); // A dead, invisible, reserved Predator still supplies opposition.
    expect(departed, true);
    retained.resynchronizing = true;
    expect(departed, false, retained);
    expect(departed, true);

    auto nextRound = departed;
    ++nextRound.round->roundId;
    nextRound.currentRoundNumber = nextRound.round->roundNumber = 2;
    nextRound.completedRounds = 1;
    nextRound.round->rosterOrder = {101, 103};
    expect(nextRound, false); // The new Predator may be the remaining masked actor.

    for (bool changeSession: {false, true}) {
        f.lobby();
        runtime.applyCanonical(observed);
        auto other = departed;
        if (changeSession) ++other.sessionId;
        else ++other.matchId;
        expect(other, false);
    }
}

D6R_TEST_CASE("NET-05 Predator practice remembers opaque Marine evidence but not a solo count") {
    namespace R = Network::Replication;
    using ConnectionPresentation = Network::Responsiveness::ConnectionPresentationState;
    ReviewMenuFixture f;
    f.lobby();
    auto &runtime = f.menu.runtime;
    auto opaque = *runtime.current.canonical;
    opaque.phase = R::Phase::ActiveRound;
    opaque.matchId = 4;
    opaque.currentRoundNumber = 1;
    opaque.settings.mode = "Predator";
    opaque.settings.roundLimit = 3;
    opaque.round = R::RoundState{};
    opaque.round->roundId = 6;
    opaque.round->roundNumber = 1;
    opaque.round->rosterOrder = {101, 102, 103};
    auto departed = opaque.players[0];
    departed.playerId = 103;
    departed.rosterPosition = 2;
    departed.displayName = "Ivy";
    departed.lifeState = R::LifeState::Departed;
    departed.presentationAlpha = 51;
    opaque.players.push_back(departed);
    opaque.participants[0].ownedPlayerIds.push_back(departed.playerId);
    auto ambiguous = opaque;
    ambiguous.players[1].presentationAlpha = 51;
    const auto expect = [&](const R::CanonicalState &frame, bool practice,
                            const ConnectionPresentation &presentation = {}) {
        runtime.applyCanonical(frame, presentation);
        f.draw();
        D6R_REQUIRE_EQ(practice, f.text("Practice"));
    };

    ConnectionPresentation retained;
    retained.retainingLastConfirmedState = retained.resynchronizing = true;
    expect(opaque, false, retained);
    expect(ambiguous, false); // No current accepted frame has proved a departure.
    expect(opaque, true);     // Both members are visibly Marines; no role ID was learned.
    expect(ambiguous, true);  // One now has Invisibility, but the same-round proof holds.
    expect(ambiguous, false, retained);
    expect(ambiguous, true);

    auto nextRound = ambiguous;
    ++nextRound.round->roundId;
    nextRound.currentRoundNumber = nextRound.round->roundNumber = 2;
    nextRound.completedRounds = 1;
    nextRound.round->rosterOrder = {101, 102};
    expect(nextRound, false);

    f.lobby();
    auto opposed = opaque;
    opposed.players.pop_back();
    opposed.participants[0].ownedPlayerIds.pop_back();
    opposed.round->rosterOrder = {101, 102};
    auto solo = opposed;
    solo.players.pop_back();
    solo.participants.pop_back();
    solo.round->rosterOrder.pop_back();
    solo.players[0].presentationAlpha = 51; // Solo Predator, masked before this client's first frame.
    opposed.players[0].presentationAlpha = 51;
    expect(solo, true);
    expect(opposed, false); // An eligible first-round Marine supplies opposition on spawn.
}

D6R_TEST_CASE("UX-NET round progress uses current authoritative round during active and frozen end delay") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    struct Case { unsigned current, completed, limit, countdown; const char *next; };
    for (const auto &test: {Case{1,0,2,360,"Next in 6s"},Case{1,0,2,300,"Next in 5s"},Case{2,1,3,241,"Next in 5s"},
                           Case{2,1,3,60,"Next in 1s"},Case{2,1,3,0,"Next in 1s"},Case{2,1,2,1,""},
                           Case{9,8,10,240,"Next in 4s"}}) {
        auto state = canonical(91,Network::Replication::Phase::RoundSummary);
        state.currentRoundNumber = test.current; state.completedRounds = test.completed;
        state.settings.roundLimit = test.limit; state.roundEndCountdown = test.countdown;
        state.score.winner.noWinner = true;
        menu.runtime.current.journey = Client::NetworkJourney::Match;
        menu.runtime.current.canonical = state;
        f.draw(); // Real drawMatch dispatch, including its top-HUD suppression.
        const std::string expected = "Rounds: "+std::to_string(test.current)+"|"+std::to_string(test.limit);
        std::size_t progress = 0, topHudProgress = 0;
        for (const auto &draw: f.recorder.draws) {
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(),f.font.fontCache.entryList.end(),
                [&](const auto &entry) { return entry.texture == draw.material.getTexture(); });
            if (entry == f.font.fontCache.entryList.end()) continue;
            if (entry->text.find("Rounds: ") == 0) { ++progress; D6R_REQUIRE_EQ(expected,entry->text); }
            if (entry->text.find("Round "+std::to_string(test.current)+"/") == 0) ++topHudProgress;
        }
        D6R_REQUIRE_EQ(std::size_t(1),progress); D6R_REQUIRE_EQ(std::size_t(0),topHudProgress);
        D6R_REQUIRE_EQ(test.current,unsigned(menu.runtime.current.canonical->currentRoundNumber));
        D6R_REQUIRE_EQ(test.completed,unsigned(menu.runtime.current.canonical->completedRounds));
        D6R_REQUIRE_EQ(test.countdown,unsigned(menu.runtime.current.canonical->roundEndCountdown));
        if (test.current < test.limit) {
            D6R_REQUIRE(f.text(test.countdown > 300 ? "World active • 1s" : "Round frozen"));
            requireScoreCounter(f, expected, test.next);
        } else {
            D6R_REQUIRE(f.text("Round frozen • Final results in 1s"));
            D6R_REQUIRE(!f.text("Next in 1s"));
        }
    }
    // Other result consumers retain completed-round semantics, not the new numerator.
    auto state = canonical(91,Network::Replication::Phase::FinalSummary);
    state.currentRoundNumber = 2; state.completedRounds = 1; state.settings.roundLimit = 3;
    state.round = Network::Replication::RoundState{}; state.result.available = true;
    Server::Authoritative::SessionResult retained;
    retained.config.hostParticipantId = 1; retained.config.seed = 1; retained.config.roundLimit = 1;
    retained.config.fixedLevel = "levels/duel_01.json";
    retained.config.playableLevels = {retained.config.fixedLevel}; retained.config.enabledWeapons = {"pistol"};
    retained.completedRounds = 1; retained.finalNoWinner = true;
    Server::Authoritative::PlayerResultRow participant;
    participant.playerId = 101; participant.participantId = 1; participant.displayName = "Retained";
    participant.statistics.roundsPlayed = 1; participant.rounds = {participant.statistics};
    retained.players = {participant};
    Server::Authoritative::RoundResult completedRound;
    completedRound.roundNumber = 1; completedRound.level = retained.config.fixedLevel;
    completedRound.rosterOrder = {101}; completedRound.noWinner = true;
    retained.rounds = {completedRound};
    state.result.serialized = *Server::Authoritative::serializeSessionResult(retained);
    state.result.state = "Completed";
    for (auto phase: {Network::Replication::Phase::FinalSummary, Network::Replication::Phase::Lobby,
                     Network::Replication::Phase::ActiveRound}) {
        if (phase == Network::Replication::Phase::ActiveRound) state.result = {};
        state.phase = phase; menu.runtime.current.canonical = state;
        menu.runtime.current.journey = phase == Network::Replication::Phase::FinalSummary ? Client::NetworkJourney::Summary
            : phase == Network::Replication::Phase::Lobby ? Client::NetworkJourney::Lobby : Client::NetworkJourney::Match;
        menu.scoreOverlay = phase == Network::Replication::Phase::ActiveRound;
        f.draw();
        if (phase == Network::Replication::Phase::FinalSummary) {
            D6R_REQUIRE(f.text("Rounds: 1"));
            D6R_REQUIRE(f.text("End of Game") && f.text("Retained"));
            D6R_REQUIRE(!f.text("No winner") && !f.text("ROUND 1") && !f.text("ROUND 2"));
            menu.mouseWheelEvent(MouseWheelEvent(200, 300, 0, -1));
            D6R_REQUIRE_EQ(0, menu.finalScroll.vertical);
        } else if (phase == Network::Replication::Phase::Lobby) {
            D6R_REQUIRE(f.text("State: Completed") && f.text("Retained"));
            D6R_REQUIRE(!f.text("Last completed round 1: Pending"));
        } else D6R_REQUIRE(f.text("Last completed round 1: Pending"));
        D6R_REQUIRE(!f.text("Rounds: 2|3"));
    }
    state.phase = Network::Replication::Phase::RoundSummary; state.settings.roundLimit = 0;
    menu.runtime.current.canonical = state; menu.scoreOverlay = false; f.draw();
    D6R_REQUIRE(!f.text("Rounds: 2|0"));
}

D6R_TEST_CASE("NET-JOIN-PUB common Direct has ordinary endpoint fields and preserves browser setup") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    menu.setupScreen = NetworkMenu::SetupScreen::Entry; menu.focus = 1;
    menu.activate();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    menu.browser.pending.wait(); menu.browser.update(); // Complete the new entry-route request before fixture listings.
    menu.focus = 3; menu.activate();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join);
    D6R_REQUIRE_EQ(std::string("127.0.0.1"), menu.address);
    D6R_REQUIRE_EQ(std::string("26660"), menu.port);
    D6R_REQUIRE_EQ(0, menu.focus);
    D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
    menu.moveFocus(-1);
    D6R_REQUIRE_EQ(menu.setupFields() + int(menu.availablePersons.size()) + int(menu.localPlayers.size()) * 2 + 1, menu.focus);
    menu.moveFocus(1); D6R_REQUIRE_EQ(0, menu.focus);
    f.draw(); D6R_REQUIRE(f.text("Direct connection") && !f.text("Service type:"));
    menu.address = "operator.example"; menu.port = "34567";
    menu.moveFocus(1); menu.moveFocus(1);
    D6R_REQUIRE_EQ(2, menu.focus);
    menu.enterText("synthetic-pilot-only");
    D6R_REQUIRE(menu.password == "synthetic-pilot-only");
    f.draw(); D6R_REQUIRE(f.text("Password:"));
    D6R_REQUIRE(!f.text("synthetic-pilot-only"));
    menu.enterText(" rejected whitespace");
    std::string reason;
    D6R_REQUIRE(menu.setupValid(reason));
    D6R_REQUIRE(menu.password == "synthetic-pilot-only rejected whitespace");
    menu.clearPassword(); menu.enterText(std::string(128, 'x'));
    menu.enterText("x");
    D6R_REQUIRE(!menu.passwordFeedback.empty() && menu.password.size() == 128);
    menu.focus = 0; menu.address = "operator.example";
    menu.textInputEvent(TextInputEvent("x"));
    D6R_REQUIRE(menu.password.empty());
    menu.focus = 2; menu.enterText("another-synthetic-value");
    Client::DirectoryListing listing;
    listing.id = std::string(32, 'a'); listing.sessionId = std::string(32, 'b');
    listing.endpoint = {"192.168.1.23", 34567}; listing.phase = "first-round";
    listing.players = 2; listing.capacity = 15; listing.passwordRequired = true;
    listing.expiresAt = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count() + 60000;
    menu.setupScreen = NetworkMenu::SetupScreen::Browser;
    menu.browser.page = {true, {listing}, {}}; menu.selectedListing = listing.id;
    menu.browser.received = std::chrono::steady_clock::now();
    menu.joinSelected();
    D6R_REQUIRE(menu.browserSelection && !menu.boundDedicated());
    D6R_REQUIRE_EQ(listing.endpoint.host, menu.address);
    D6R_REQUIRE_EQ(std::string("34567"), menu.port);
    D6R_REQUIRE_EQ(2, menu.focus);
    D6R_REQUIRE_EQ(3, menu.setupFields());
    f.draw(); D6R_REQUIRE(!f.text("Service type:") && !f.text("Dedicated service"));
    menu.focus = 0; menu.moveFocus(-1);
    D6R_REQUIRE_EQ(menu.setupFields() + static_cast<int>(menu.availablePersons.size())
                   + static_cast<int>(menu.localPlayers.size()) * 2 + 1, menu.focus);
    f.click(400, 536); D6R_REQUIRE(menu.browserSelection && !menu.boundDedicated());
    D6R_REQUIRE(f.text("Round 1 in progress. You will play immediately if admitted."));
    D6R_REQUIRE(!f.text("Invite:"));
    menu.browser.page.listings.front().passwordRequired = false;
    menu.joinSelected(); D6R_REQUIRE_EQ(menu.setupFields(), menu.focus);
    menu.runtime.current.publicSession = true;
    menu.runtime.current.host = true;
    menu.runtime.current.journey = Client::NetworkJourney::Reconnecting;
    menu.runtime.current.endpoint = {"localhost", 26660};
    f.recorder.draws.clear();
    menu.drawReconnectPanel(menu.runtime.snapshot(), 850, 700);
    D6R_REQUIRE(f.text("HOST • RECONNECTING"));
    D6R_REQUIRE(f.text("Reconnect to keep control. If time expires, the session ends."));
    D6R_REQUIRE(f.text("End session"));
}

D6R_TEST_CASE("recording renderer retains interleaved UV and position geometry") {
    Test::RecordingRenderer renderer;
    const Vector p0(100, 200), p1(180, 200), p2(180, 216), p3(100, 216);
    const Vector t0(0, 0), t1(1, 0), t2(1, 1), t3(0, 1);
    renderer.quad(p0, t0, p1, t1, p2, t2, p3, t3, Material(Texture{}, Color::WHITE));
    D6R_REQUIRE_EQ(180.0f, renderer.quads.front().vertices[2].x);
    D6R_REQUIRE_EQ(216.0f, renderer.quads.front().vertices[2].y);
    D6R_REQUIRE_EQ(1.0f, renderer.quads.front().uv[2].x);
    D6R_REQUIRE_EQ(1.0f, renderer.quads.front().uv[2].y);
    D6R_REQUIRE_EQ(180.0f, renderer.draws.front().right);
}

D6R_TEST_CASE("NET-DIR mixed selected dedicated setup locks endpoint and common Password focus follows protection") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    Client::DirectoryListing row;
    row.id = std::string(32, 'a'); row.sessionId = Client::directorySessionId(42);
    row.endpoint = {"arena.example.test", 26660}; row.mode = "deathmatch"; row.phase = "idle";
    row.hosting = "dedicated"; row.protection = "password"; row.passwordRequired = true; row.admission = "open"; row.capacity = 15;
    row.expiresAt = 2000000000000;
    menu.setupScreen = NetworkMenu::SetupScreen::Browser;
    menu.browser.page = {true, {row}, {}}; menu.selectedListing = row.id;
    menu.browser.received = menu.browser.requested = std::chrono::steady_clock::now();
    f.draw();
    for (const auto *label: {"Dedicated", "Not set", "Restricted", "Idle", "0 / 15"})
        D6R_REQUIRE(f.text(label));
    D6R_REQUIRE(f.text("Session: " + row.sessionId) && f.text("Mode: Not set") && f.text("Protection: Password"));
    D6R_REQUIRE(!f.text("Ready empty session. Your role is confirmed only after admission."));
    D6R_REQUIRE(!f.text("The host confirms availability when you connect."));
    menu.joinSelected();
    D6R_REQUIRE(menu.boundDedicated() && menu.focus == 2);
    std::string reason; D6R_REQUIRE(!menu.setupValid(reason));
    D6R_REQUIRE_EQ(3, menu.setupFields());
    const auto endpoint = menu.address, port = menu.port;
    menu.focus = 0; menu.enterText("tamper"); f.key(SDLK_BACKSPACE);
    D6R_REQUIRE_EQ(endpoint, menu.address); D6R_REQUIRE_EQ(port, menu.port);
    menu.focus = 2; menu.enterText("disposable-test-only");
    f.draw(); D6R_REQUIRE(!f.text("disposable-test-only") && !f.text("↻"));
    D6R_REQUIRE(f.text("Dedicated service • Selected from browser") && f.text("Address (locked):"));
    for (int i = 0; i < 30; ++i) { menu.moveFocus(1); D6R_REQUIRE(menu.focus >= 2); }
    for (int i = 0; i < 30; ++i) { menu.moveFocus(-1); D6R_REQUIRE(menu.focus >= 2); }
    menu.focus = 2; menu.back();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser && menu.password.empty());
    D6R_REQUIRE_EQ(row.id, menu.selectedListing);
    menu.joinSelected(); menu.enterText("disposable-test-only");
    menu.enterDirectSetup();
    D6R_REQUIRE(!menu.browserSelection && !menu.joinFromBrowser && menu.password.empty());
    menu.setupScreen = NetworkMenu::SetupScreen::Browser;
    row.protection = "none"; row.passwordRequired = false;
    menu.browser.page = {true, {row}, {}}; menu.joinSelected();
    D6R_REQUIRE(menu.boundDedicated() && menu.focus == menu.setupFields());
    D6R_REQUIRE(menu.setupValid(reason));
    menu.focus = 2; menu.enterText(u8" unexpected é ");
    D6R_REQUIRE(menu.password == u8" unexpected é "); // Never substitute the unlocked PAKE input.
    menu.runtime.current.publicSession = true; menu.runtime.current.localParticipantId = 2;
    menu.runtime.current.canonical = canonical(42, Network::Replication::Phase::Lobby);
    menu.runtime.current.journey = Client::NetworkJourney::Lobby;
    menu.runtime.applyCanonical(*menu.runtime.current.canonical);
    menu.update(0); D6R_REQUIRE(menu.password.empty()); // Editable buffer only; worker owns channel state.
}

D6R_TEST_CASE("NET-PASS confirmed admission wipes editable state even when first GUI observation is recovery or terminal") {
    using J = Client::NetworkJourney;
    ReviewMenuFixture f;
    auto &menu = f.menu;
    const auto prepareEditableJoin = [&](const std::string &value) {
        menu.runtime.reset(); menu.clearPassword();
        // Each case starts in editable Join, not the confirmation opened by a prior recovery case.
        menu.confirmation = NetworkMenu::Confirmation::None;
        menu.setupScreen = NetworkMenu::SetupScreen::Join;
        menu.focus = 2; menu.enterText(value);
        D6R_REQUIRE_EQ(value, menu.password);
    };
    for (bool dedicated: {false, true}) for (bool updateFirst: {true, false})
        for (auto firstSeen: {J::Reconnecting, J::HostEnded, J::Failure, J::Inactive}) {
        prepareEditableJoin("editable before admission");
        menu.hostSetup.password = std::make_shared<Network::SessionPassword>(menu.password);
        menu.runtime.current.publicSession = dedicated;
        menu.runtime.current.localParticipantId = 2;
        menu.runtime.applyCanonical(canonical(91, Network::Replication::Phase::Lobby));
        if (firstSeen == J::Inactive) menu.runtime.reset(); // Worker teardown may reset the snapshot before UI polls.
        else { menu.runtime.current.journey = firstSeen; menu.runtime.current.canonical.reset(); }
        if (updateFirst) menu.update(0);
        else if (firstSeen == J::Inactive) menu.enterText("");
        else { menu.focus = 0; menu.activate(); } // Event dispatch can precede update; no stale Retry/Edit secret.
        D6R_REQUIRE(menu.password.empty() && !menu.hostSetup.password);
        D6R_REQUIRE(!menu.runtime.takeConfirmedAdmission()); // Only a secret-free event was retained, now consumed.
    }
    for (auto neverAdmitted: {J::Inactive, J::Starting, J::Cancelling, J::Failure}) {
        prepareEditableJoin("same context correction");
        menu.runtime.current.journey = neverAdmitted;
        menu.runtime.current.failure = "Connection not authorized.";
        menu.update(0);
        D6R_REQUIRE_EQ(std::string("same context correction"), menu.password);
        menu.clearPassword();
    }
}

D6R_TEST_CASE("NET-PASS actual Host and Direct endpoint edits erase password state but no-op or rejected events retain it") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    for (auto screen: {NetworkMenu::SetupScreen::Host, NetworkMenu::SetupScreen::Join}) {
        menu.runtime.reset(); menu.setupScreen = screen; menu.joinFromBrowser = false; menu.browserSelection.reset();
        menu.port = "26660"; menu.address = "127.0.0.1";
        const auto count = menu.localPlayers.size();
        const auto setPassword = [&] {
            menu.focus = 2;
            if (screen == NetworkMenu::SetupScreen::Host && !menu.hostPasswordEditorOpen) f.key(SDLK_RETURN);
            menu.enterText(" retained é ");
            menu.hostSetup.password = std::make_shared<Network::SessionPassword>(menu.password);
        };
        setPassword();
        menu.enterText("\n"); // Rejected whole Password event leaves previous valid correction intact.
        D6R_REQUIRE_EQ(std::string(" retained é "), menu.password); D6R_REQUIRE(menu.hostSetup.password);
        menu.focus = screen == NetworkMenu::SetupScreen::Host ? 0 : 1;
        menu.enterText(""); D6R_REQUIRE(!menu.password.empty());
        f.key(SDLK_BACKSPACE);
        D6R_REQUIRE(menu.password.empty() && !menu.hostSetup.password && menu.localPlayers.size() == count);
        D6R_REQUIRE(!menu.hostPasswordEditorOpen);
        D6R_REQUIRE_EQ(std::string("2666"), menu.port);
        setPassword(); menu.focus = screen == NetworkMenu::SetupScreen::Host ? 0 : 1;
        menu.enterText("0"); D6R_REQUIRE(menu.password.empty() && !menu.hostSetup.password);
        setPassword(); menu.port = "123456"; menu.focus = screen == NetworkMenu::SetupScreen::Host ? 0 : 1;
        menu.enterText("7"); D6R_REQUIRE(!menu.password.empty() && menu.hostSetup.password); // No actual append at limit.
        menu.port.clear(); f.key(SDLK_BACKSPACE); D6R_REQUIRE(!menu.password.empty()); // No actual removal.
        menu.clearPassword();
        if (screen == NetworkMenu::SetupScreen::Join) {
            setPassword(); menu.focus = 0; menu.enterText("x");
            D6R_REQUIRE(menu.password.empty() && !menu.hostSetup.password && menu.localPlayers.size() == count);
        } else {
            setPassword(); menu.hostAddressHighlight = 0; menu.activateListeningChoice();
            D6R_REQUIRE(menu.password.empty() && !menu.hostSetup.password && menu.localPlayers.size() == count);
        }
    }
}

D6R_TEST_CASE("NET-DIR selected targets in both hosting modes stay read-only through correction and explicit Direct clears binding") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    for (bool dedicated: {false, true}) for (bool protectedSelection: {false, true}) {
        menu.runtime.reset(); menu.clearPassword();
        Client::DirectoryListing row;
        row.id = std::string(32, 'a'); row.sessionId = Client::directorySessionId(42);
        row.endpoint = {"arena.example.test", 26660}; row.hosting = dedicated ? "dedicated" : "player-hosted";
        row.protection = protectedSelection ? "password" : "none"; row.passwordRequired = protectedSelection;
        row.phase = "lobby"; row.players = dedicated ? 0 : 1; row.capacity = 15; row.admission = "open";
        row.expiresAt = 2000000000000;
        menu.setupScreen = NetworkMenu::SetupScreen::Browser;
        menu.browser.page = {true, {row}, {}}; menu.selectedListing = row.id;
        menu.browser.received = menu.browser.requested = std::chrono::steady_clock::now();
        menu.joinSelected();
        D6R_REQUIRE(menu.boundSelection() && menu.setupFields() == 3);
        D6R_REQUIRE_EQ(protectedSelection ? 2 : menu.setupFields(), menu.focus);
        std::string reason;
        D6R_REQUIRE_EQ(!protectedSelection, menu.setupValid(reason));
        f.draw();
        if (!dedicated && !protectedSelection) {
            D6R_REQUIRE(f.text("Endpoint-only first contact does not authenticate host identity."));
            D6R_REQUIRE(f.text("The host confirms availability when you connect."));
        }
        const auto localCount = menu.localPlayers.size();
        menu.focus = 2; menu.enterText(" explicit correction ");
        for (int field: {0, 1}) {
            menu.focus = field; menu.enterText("tamper"); f.key(SDLK_BACKSPACE);
            D6R_REQUIRE_EQ(row.endpoint.host, menu.address); D6R_REQUIRE_EQ(std::string("26660"), menu.port);
            D6R_REQUIRE_EQ(std::string(" explicit correction "), menu.password);
            D6R_REQUIRE(menu.browserSelection && menu.browserSelection->sessionId == row.sessionId);
        }
        menu.focus = 2;
        for (int direction: {1, -1}) for (int step = 0; step < 30; ++step) {
            menu.moveFocus(direction); D6R_REQUIRE(menu.focus >= 2);
        }
        for (const auto size: {std::pair{850,700}, std::pair{1280,720}, std::pair{1920,1080}}) {
            f.video.screen = ScreenParameters(size.first,size.second,24,24,0,false);
            menu.focus = 2; f.draw();
            D6R_REQUIRE(f.frame(224,494,586,24,1) && f.frame(224,462,586,24,1));
            D6R_REQUIRE(f.text("Address (locked):") && f.text("Port (locked):"));
            D6R_REQUIRE(f.text(dedicated ? "Dedicated service • Selected from browser" : "Player-hosted session • Selected from browser"));
            D6R_REQUIRE(!f.text("↻") && !f.text("The first admitted participant controls the session."));
            D6R_REQUIRE(f.text("Local players: " + std::to_string(localCount) + " • Lobby 1–15 • Match 1–15"));
            if (!dedicated) {
                D6R_REQUIRE(f.text("Session: " + row.sessionId));
                D6R_REQUIRE(50 + f.font.getTextWidth("Local players: 15 • Lobby 1–15 • Match 1–15", 16) <= 470 - 8);
                D6R_REQUIRE(470 + f.font.getTextWidth("Session: " + row.sessionId, 16) <= 810);
                D6R_REQUIRE(!f.text("The service confirms identity, availability, and your role when you connect."));
                const float scale = std::min(1.35f, std::min(float(size.first)/850, float(size.second)/700));
                const int tx = (size.first-int(850*scale))/2, ty = (size.second-int(700*scale))/2;
                for (int y: {506,474}) {
                    f.click(tx+int(300*scale), ty+int(y*scale)); menu.pointerHeld = false;
                    D6R_REQUIRE_EQ(2, menu.focus);
                }
            }
        }
        menu.runtime.current.journey = Client::NetworkJourney::Starting;
        menu.back(); D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Cancelling);
        menu.runtime.reset(); // Completed never-admitted cancellation; binding is UI-owned and unchanged.
        D6R_REQUIRE(menu.boundSelection() && menu.password == " explicit correction ");
        menu.runtime.current.journey = Client::NetworkJourney::Failure;
        menu.runtime.current.publicSession = dedicated;
        menu.runtime.current.failure = "Connection not authorized.";
        menu.focus = 0; f.draw(); menu.activate();
        D6R_REQUIRE(menu.boundSelection() && menu.focus == 2 && menu.password == " explicit correction ");
        D6R_REQUIRE_EQ(localCount, menu.localPlayers.size());
        menu.back(); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser && menu.password.empty());
        D6R_REQUIRE_EQ(row.id, menu.selectedListing);
        menu.enterDirectSetup();
        D6R_REQUIRE(!menu.browserSelection && !menu.joinFromBrowser && !menu.boundSelection());
        D6R_REQUIRE_EQ(0, menu.focus); menu.enterText("x"); // Only independent Direct regains target editing.
        D6R_REQUIRE(menu.password.empty());
    }
}

D6R_TEST_CASE("NET-DIR bound metadata overflow reduces body rows and changed selection permits only browser recovery") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    Client::DirectoryListing row;
    row.id = std::string(32, 'a'); row.sessionId = Client::directorySessionId(42);
    row.endpoint = {std::string(63, 'a') + "." + std::string(63, 'b') + "." + std::string(63, 'c') + "." + std::string(61, 'd'), 65535};
    row.hosting = "dedicated"; row.protection = "password"; row.passwordRequired = true; row.admission = "open"; row.phase = "idle";
    row.capacity = 15; row.expiresAt = 2000000000000;
    menu.setupScreen = NetworkMenu::SetupScreen::Browser;
    menu.browser.page = {true, {row}, {}}; menu.selectedListing = row.id;
    menu.browser.received = menu.browser.requested = std::chrono::steady_clock::now();
    menu.joinSelected();
    D6R_REQUIRE(menu.setupVisibleRows() < 4 && menu.setupVisibleRows() > 0);
    D6R_REQUIRE_EQ(std::size_t(6), menu.boundContextLines().size());
    for (const auto size: {std::pair{850, 700}, std::pair{1280, 720}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.draw(); D6R_REQUIRE(f.text("Back") && f.text("Password required"));
        D6R_REQUIRE(f.text("The service confirms availability and your role when you connect."));
    }
    auto &state = menu.runtime.current;
    state.journey = Client::NetworkJourney::Failure; state.publicSession = true;
    state.failure = "Connection not authorized.";
    menu.focus = 0; f.draw(); menu.activate();
    D6R_REQUIRE(menu.boundDedicated() && menu.focus == 2);
    D6R_REQUIRE_EQ(row.endpoint.host, menu.address);
    state.journey = Client::NetworkJourney::Failure; state.publicSession = true;
    state.selectedSessionChanged = true; state.failure = "Selected session changed. Return to the browser and refresh.";
    f.draw();
    menu.focus = 0; menu.moveFocus(1); D6R_REQUIRE_EQ(0, menu.focus);
    f.draw(); D6R_REQUIRE(f.text("Return to browser") && !f.text("Retry"));
    menu.activate(); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
}

#if defined(__linux__) && defined(D6R_DEDICATED_SERVICE)
D6R_TEST_CASE("NET-08 actual selected dedicated password rejection retains unknown role and omits startup advice") {
    using namespace std::chrono_literals;
    namespace fs = std::filesystem;
    ReviewMenuFixture fixture;
    auto &menu = fixture.menu;
    const auto port = unusedLoopbackPort();
    const auto root = fs::temp_directory_path() / ("d6r-net08-password-" + std::to_string(::getpid()) + "-" + std::to_string(port));
    D6R_REQUIRE(fs::create_directory(root));
    struct RemoveRoot {
        fs::path path;
        ~RemoveRoot() { std::error_code ignored; fs::remove_all(path, ignored); }
    } removeRoot{root};
    fs::permissions(root, fs::perms::owner_all);
    const auto passwordFile = root / "password";
    { std::ofstream output(passwordFile); output << "correct-disposable-fixture"; D6R_REQUIRE(output.good()); }
    fs::permissions(passwordFile, fs::perms::owner_read | fs::perms::owner_write);
    Server::ServerConfig config;
    config.dedicated = config.transportEnabled = config.passwordFileProvided = true;
    config.localPlayers = 0; config.listenEndpoint = {"127.0.0.1", port};
    config.resourcePath = D6R_TEST_RESOURCE_DIR;
    config.passwordFile = passwordFile.string(); config.readinessSocket = (root / "ready.sock").string();
    std::atomic<bool> stop{false}, listenerReady{false};
    std::atomic<unsigned> commits{0};
    Server::AdmissionRuntimeDependencies dependencies;
    dependencies.cancelled = [&] { return stop.load(); };
    dependencies.lifecycleObserver = [&](const auto &event) {
        if (event.stage == Server::AdmissionLifecycleStage::ListenerReady) listenerReady = true;
        if (event.stage == Server::AdmissionLifecycleStage::TransactionCommitted) ++commits;
        return true;
    };
    std::ostringstream serverOutput;
    auto service = std::async(std::launch::async, [&] { return Server::HeadlessServer(config, dependencies).run(serverOutput); });
    struct StopService {
        std::atomic<bool> &stop; std::future<int> &service;
        ~StopService() { stop = true; if (service.valid()) service.wait(); }
    } stopService{stop, service};
    const auto readyDeadline = std::chrono::steady_clock::now() + 10s;
    bool ready = false;
    while (!ready && std::chrono::steady_clock::now() < readyDeadline) {
        ready = listenerReady && Server::DedicatedReadiness::check(config.readinessSocket);
        if (!ready) std::this_thread::sleep_for(5ms);
    }
    D6R_REQUIRE(ready);
    // Selected-listing UI fixture; the service, PAKE exchange and password
    // rejection are real. No failure, admission, hosting role or crypto result
    // is injected. This is routine behavioral evidence, not a capture route.
    Client::DirectoryListing row;
    row.id = std::string(32, 'a'); row.sessionId = Client::directorySessionId(42);
    row.endpoint = config.listenEndpoint; row.hosting = "dedicated"; row.phase = "idle";
    row.passwordRequired = true; row.protection = "password"; row.admission = "open";
    row.capacity = 15; row.expiresAt = 2000000000000;
    menu.setupScreen = NetworkMenu::SetupScreen::Browser;
    menu.browser.page = {true, {row}, {}}; menu.selectedListing = row.id;
    menu.browser.received = menu.browser.requested = std::chrono::steady_clock::now();
    menu.joinSelected();
    menu.enterText("incorrect-disposable-fixture");
    menu.focus = menu.setupFields() + static_cast<int>(menu.availablePersons.size())
        + static_cast<int>(menu.localPlayers.size()) * 2;
    menu.activate();
    const auto failureDeadline = std::chrono::steady_clock::now() + 10s;
    while (menu.runtime.snapshot().journey != Client::NetworkJourney::Failure
           && std::chrono::steady_clock::now() < failureDeadline) {
        menu.update(.005f); std::this_thread::sleep_for(5ms);
    }
    menu.update(0);
    const auto failure = menu.runtime.snapshot();
    D6R_REQUIRE(failure.journey == Client::NetworkJourney::Failure);
    D6R_REQUIRE_EQ(std::string("Connection not authorized."), failure.failure);
    D6R_REQUIRE(!failure.publicSession && !failure.host && !failure.localParticipantId && !failure.canonical);
    D6R_REQUIRE_EQ(0u, commits.load());
    fixture.draw();
    D6R_REQUIRE(fixture.text("Connection not authorized."));
    D6R_REQUIRE(!fixture.text("Check that the host session is running and the endpoint is correct."));
    D6R_REQUIRE(!fixture.text("Retry") && !fixture.text("Retry unavailable"));
    D6R_REQUIRE(fixture.text("Edit setup") && fixture.text("Return to browser"));
    D6R_REQUIRE_EQ(0, menu.focus);
    D6R_REQUIRE(fixture.frame(313, 268, 224, 38, 2));
    menu.activate();
    D6R_REQUIRE(menu.boundDedicated() && menu.focus == 2);
    D6R_REQUIRE_EQ(row.endpoint.host, menu.address);
    D6R_REQUIRE_EQ(std::to_string(port), menu.port);
    D6R_REQUIRE_EQ(row.sessionId, menu.browserSelection->sessionId);
    D6R_REQUIRE(!menu.runtime.snapshot().publicSession && !menu.runtime.snapshot().host);
    stop = true;
    D6R_REQUIRE(service.wait_for(5s) == std::future_status::ready);
    D6R_REQUIRE_EQ(0, service.get());
}
#endif

D6R_TEST_CASE("DIRUX01 bound four five six context lines contain full row focus and pointer extents") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    const auto &controls = f.service.getControlsManager().get(0);
    const std::vector<std::string> hosts{
        std::string(63, 'a') + "." + std::string(9, 'b'),
        std::string(63, 'a') + "." + std::string(20, 'b'),
        std::string(63, 'a') + "." + std::string(63, 'b') + "." + std::string(63, 'c') + "." + std::string(61, 'd')
    };
    const auto clickCanvas = [&](int x, int y) {
        const auto &screen = f.video.getScreen();
        const float scale = std::min(1.35f, std::min(float(screen.getClientWidth()) / 850, float(screen.getClientHeight()) / 700));
        f.click((screen.getClientWidth() - int(850 * scale)) / 2 + int(x * scale),
                (screen.getClientHeight() - int(700 * scale)) / 2 + int(y * scale));
        menu.pointerHeld = false;
    };
    for (std::size_t context = 0; context < hosts.size(); ++context) {
        Client::DirectoryListing row;
        row.id = std::string(32, 'a'); row.sessionId = Client::directorySessionId(42);
        row.hosting = "dedicated"; row.protection = "password"; row.passwordRequired = true; row.admission = "open"; row.phase = "idle";
        row.endpoint = {hosts[context], 65535}; row.capacity = 15; row.expiresAt = 2000000000000;
        menu.setupScreen = NetworkMenu::SetupScreen::Browser;
        menu.browser.page = {true, {row}, {}}; menu.selectedListing = row.id;
        menu.browser.received = menu.browser.requested = std::chrono::steady_clock::now();
        menu.joinSelected(); D6R_REQUIRE(menu.boundDedicated());
        D6R_REQUIRE_EQ(context + 4, menu.boundContextLines().size());
        for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}}) {
            f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
            menu.localPlayers.clear(); menu.availablePersons.clear();
            for (unsigned slot = 0; slot < 15; ++slot) {
                const auto name = "Player " + std::to_string(slot + 1);
                menu.localPlayers.push_back({name, &controls, controls.getDescription()}); menu.availablePersons.push_back(name);
            }
            const int base = menu.setupFields() + static_cast<int>(menu.availablePersons.size());
            for (int slot = 0; slot < 15; ++slot) for (int action = 0; action < 2; ++action) {
                menu.focus = base + slot * 2 + action; menu.syncSetupScroll(); f.draw();
                const int baseline = menu.setupFirstRow() - (slot - menu.setupPlayersScroll) * 22;
                D6R_REQUIRE(baseline - 4 >= 206); // Entire control, outer focus and pointer bounds, not only text baseline.
                const int bodyTop = menu.setupFirstRow() + 18;
                D6R_REQUIRE(baseline + 18 <= bodyTop);
                D6R_REQUIRE(f.frame(action ? 722 : 428, baseline - 4, action ? 100 : 294, 22, 2));
                D6R_REQUIRE(f.text("Back") && f.text("Password required"));
                for (const auto &frame: f.recorder.frames)
                    if (frame.color == Color::BLACK && (frame.position.x == 428 || frame.position.x == 722)) {
                        D6R_REQUIRE(frame.position.y >= 206);
                        D6R_REQUIRE(frame.position.y + frame.size.y <= bodyTop);
                    }
            }
            menu.focus = base; menu.syncSetupScroll();
            std::set<int> reached;
            menu.focus = 2;
            for (int step = 0; step < base + 32; ++step) {
                f.key(SDLK_TAB);
                if (menu.focus >= base && menu.focus < base + 30) reached.insert((menu.focus - base) / 2);
            }
            D6R_REQUIRE_EQ(std::size_t(15), reached.size());
            reached.clear();
            for (int step = 0; step < base + 32; ++step) {
                menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
                D6R_REQUIRE(menu.focus >= 2); // Locked endpoint never becomes editable in reverse traversal.
                if (menu.focus >= base && menu.focus < base + 30) reached.insert((menu.focus - base) / 2);
            }
            D6R_REQUIRE_EQ(std::size_t(15), reached.size());
            // Exercise actual scaled pointer access at the first and scrolled last slot.
            for (int slot: {0, 14}) {
                menu.focus = base + slot * 2; menu.syncSetupScroll();
                const int baseline = menu.setupFirstRow() - (slot - menu.setupPlayersScroll) * 22;
                const auto count = menu.localPlayers.size();
                clickCanvas(450, baseline + 6);
                D6R_REQUIRE_EQ(base + slot * 2, menu.focus);
                D6R_REQUIRE_EQ(count, menu.localPlayers.size());
                clickCanvas(750, 205);
                D6R_REQUIRE_EQ(count, menu.localPlayers.size());
            }
            menu.focus = base; menu.syncSetupScroll();
            const auto count = menu.localPlayers.size();
            clickCanvas(750, 205); // No below-inset Remove target.
            D6R_REQUIRE_EQ(count, menu.localPlayers.size());
            const int lastBaseline = menu.setupFirstRow() - (menu.setupVisibleRows() - 1) * 22;
            D6R_REQUIRE(lastBaseline - 4 >= 206);
            clickCanvas(750, lastBaseline + 6);
            D6R_REQUIRE_EQ(count - 1, menu.localPlayers.size());
        }
    }
}

D6R_TEST_CASE("NET-PASS common password events preserve exact spaces Unicode and reject whole invalid insertion without sticky state") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    for (bool bound: {false, true}) {
        menu.runtime.current = {};
        menu.setupScreen = NetworkMenu::SetupScreen::Join;
        menu.joinFromBrowser = bound; menu.browserSelection.reset();
        menu.address = "arena.example.test"; menu.port = "26660";
        if (bound) {
            menu.browserSelection = Client::DirectoryListing{};
            menu.browserSelection->endpoint = {menu.address, 26660};
            menu.browserSelection->sessionId = Client::directorySessionId(42);
            menu.browserSelection->hosting = "dedicated";
        }
        menu.focus = 2; menu.clearPassword();
        std::string reason;
        menu.textInputEvent(TextInputEvent("AA"));
        menu.textInputEvent(TextInputEvent(" "));
        menu.textInputEvent(TextInputEvent("BB"));
        D6R_REQUIRE(menu.setupValid(reason));
        D6R_REQUIRE(menu.password == "AA BB");
        f.key(SDLK_BACKSPACE); D6R_REQUIRE(menu.setupValid(reason));
        f.key(SDLK_BACKSPACE); D6R_REQUIRE(menu.setupValid(reason));
        f.key(SDLK_BACKSPACE); D6R_REQUIRE(menu.setupValid(reason));
        D6R_REQUIRE(menu.password == "AA");
        menu.clearPassword();
        menu.enterText("A"); menu.enterText("\xC3\xA9"); menu.enterText("B");
        D6R_REQUIRE(menu.setupValid(reason));
        f.key(SDLK_BACKSPACE); D6R_REQUIRE(menu.setupValid(reason));
        f.key(SDLK_BACKSPACE); D6R_REQUIRE(menu.setupValid(reason));
        D6R_REQUIRE(menu.password == "A");
        for (const std::string &invalid: {std::string("\t"), std::string("\n"), std::string(1, '\x7f'), std::string("\xc2\x85"), std::string("\xc3")}) {
            menu.clearPassword(); menu.enterText("A"); menu.enterText(invalid);
            D6R_REQUIRE(menu.password == "A" && !menu.passwordFeedback.empty());
            D6R_REQUIRE(menu.setupValid(reason));
            menu.enterText("B"); D6R_REQUIRE(menu.password == "AB" && menu.passwordFeedback.empty());
        }
        menu.clearPassword(); menu.enterText(std::string(128, 'x'));
        D6R_REQUIRE(menu.setupValid(reason));
        menu.enterText("y"); menu.enterText("z"); D6R_REQUIRE(menu.setupValid(reason));
        D6R_REQUIRE(menu.password == std::string(128, 'x') && !menu.passwordFeedback.empty());
        f.key(SDLK_BACKSPACE); D6R_REQUIRE(menu.setupValid(reason));
        menu.clearPassword(); menu.enterText(std::string(129, 'x')); menu.enterText("A");
        D6R_REQUIRE(menu.setupValid(reason) && menu.password == "A");
        menu.clearPassword(); menu.enterText("Case-Sensitive!_09");
        D6R_REQUIRE(menu.setupValid(reason) && menu.password == "Case-Sensitive!_09");
        D6R_REQUIRE(menu.localPlayers.size() == 1 && menu.address == "arena.example.test" && menu.port == "26660");
        D6R_REQUIRE_EQ(bound, menu.browserSelection.has_value());
    }
}

D6R_TEST_CASE("NET-PASS common explicit clipboard paste preserves UTF8 spaces and rejects controls or overflow atomically") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    menu.setupScreen = NetworkMenu::SetupScreen::Join;
    menu.address = "arena.example.test"; menu.port = "26660"; menu.focus = 2;
    const auto paste = [&](const std::string &value) {
        D6R_REQUIRE(SDL_SetClipboardText(value.c_str()) == 0);
        menu.keyEvent(KeyPressEvent(SDLK_v, SysEvent::ButtonState::PRESSED, KMOD_CTRL));
        D6R_REQUIRE(SDL_SetClipboardText("") == 0);
    };
    std::string reason;
    for (const std::string &invalid: {std::string("A\tB"), std::string("\xc2\x85"), std::string("\xed\xa0\x80")}) {
        menu.clearPassword(); menu.enterText("prefix"); paste(invalid); menu.enterText("Z");
        D6R_REQUIRE(menu.setupValid(reason));
        D6R_REQUIRE(menu.password == "prefixZ");
    }
    menu.clearPassword(); paste(std::string(129, 'x')); menu.enterText("Z");
    D6R_REQUIRE(menu.setupValid(reason) && menu.password == "Z");
    menu.clearPassword(); paste(u8" Exact-Case é ");
    D6R_REQUIRE(menu.setupValid(reason) && menu.password == u8" Exact-Case é ");
    menu.clearPassword(); D6R_REQUIRE(menu.password.empty() && menu.setupValid(reason));
    menu.password.clear(); menu.enterText("private password with spaces");
    D6R_REQUIRE(menu.password == "private password with spaces");
}

D6R_TEST_CASE("public reviewed headers failure recovery and full setup slots stay bounded at minimum viewports") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    const auto textQuads = [&](const std::string &prefix) {
        std::vector<Test::RecordingRenderer::Quad> result;
        for (const auto &quad : f.recorder.quads) {
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                    [&](const auto &item) { return item.texture == quad.material.getTexture(); });
            if (entry != f.font.fontCache.entryList.end() && entry->text.find(prefix) == 0) result.push_back(quad);
        }
        return result;
    };
    const auto canvasClick = [&](int x, int y) {
        const auto &screen = f.video.getScreen();
        const float scale = std::min(1.35f, std::min(float(screen.getClientWidth()) / 850, float(screen.getClientHeight()) / 700));
        f.click((screen.getClientWidth() - int(850 * scale)) / 2 + int(x * scale),
                (screen.getClientHeight() - int(700 * scale)) / 2 + int(y * scale));
        menu.pointerHeld = false;
    };
    const std::string longestEndpoint = std::string(63, 'a') + "." + std::string(63, 'b')
            + "." + std::string(63, 'c') + "." + std::string(61, 'd');
    for (const auto &size : {std::pair{850, 700}, std::pair{1280, 720}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        for (bool host : {false, true}) for (bool dedicated : {false, true}) {
            f.lobby(host);
            menu.runtime.current.publicSession = dedicated;
            menu.runtime.current.endpoint = {longestEndpoint, 65535};
            f.draw();
            D6R_REQUIRE(textQuads("Endpoint:").empty());
            const auto endpoints = textQuads(std::string(63, 'a') + ".");
            D6R_REQUIRE_EQ(1u, endpoints.size());
            const std::string title = host ? "Network Lobby (Host)" : "NETWORK LOBBY";
            const auto &titleQuad = reviewTextQuad(f, title);
            D6R_REQUIRE_EQ(titleQuad.vertices[0].y, endpoints.front().vertices[0].y);
            D6R_REQUIRE(endpoints.front().vertices[0].x >= titleQuad.vertices[2].x + 12);
            D6R_REQUIRE_EQ(820.0f, endpoints.front().vertices[2].x);
            D6R_REQUIRE(!f.text(longestEndpoint + ":65535"));
            D6R_REQUIRE(!f.text("You control this session. Leaving ends it for everyone."));
            D6R_REQUIRE_EQ(dedicated && !host, f.text("The host controls this session. It ends when the host leaves."));
            D6R_REQUIRE(!f.text("Directory: Listed"));
            D6R_REQUIRE_EQ(host && !dedicated, f.text("Directory: Unavailable • Retry publication (F5)"));

            // Admitted DNS names are ASCII; feed the renderer multibyte text directly
            // to verify its clipping still preserves each whole character.
            std::string multibyte;
            for (int i = 0; i < 100; ++i) multibyte += u8"é";
            menu.runtime.current.endpoint.host = multibyte;
            f.draw();
            const auto clipped = textQuads(u8"é");
            D6R_REQUIRE_EQ(1u, clipped.size());
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                    [&](const auto &item) { return item.texture == clipped.front().material.getTexture(); });
            D6R_REQUIRE(entry != f.font.fontCache.entryList.end());
            const auto marker = entry->text.find(u8"…:65535");
            D6R_REQUIRE(marker != std::string::npos && marker > 0 && marker % 2 == 0);
            D6R_REQUIRE_EQ(multibyte.substr(0, marker) + u8"…:65535", entry->text);
            D6R_REQUIRE_EQ(820.0f, clipped.front().vertices[2].x);
        }

        menu.runtime.current = {};
        menu.setupScreen = NetworkMenu::SetupScreen::Join;
        menu.address = longestEndpoint; menu.port = "65535";
        menu.password = "synthetic-review-only";
        menu.availablePersons.clear(); menu.localPlayers.clear();
        const auto &controls = f.service.getControlsManager().get(0);
        for (int slot = 0; slot < 15; ++slot) {
            const auto name = std::to_string(slot) + std::string(62, 'x');
            menu.availablePersons.push_back(name);
            menu.localPlayers.push_back({name, &controls, controls.getDescription()});
        }
        const int playerBase = menu.setupFields() + static_cast<int>(menu.availablePersons.size());
        for (int slot = 0; slot < 15; ++slot) {
            menu.focus = playerBase + slot * 2; menu.syncSetupScroll(); f.draw();
            unsigned rows = 0;
            for (const auto &quad : f.recorder.quads) {
                if (quad.material.getTexture() == Texture{} && quad.material.getColor() == Color::WHITE
                    && quad.vertices[0].x == 430 && quad.vertices[2].x == 720) {
                    ++rows;
                    D6R_REQUIRE(quad.vertices[0].y >= 206 && quad.vertices[2].y <= 382);
                }
            }
            D6R_REQUIRE_EQ(8u, rows);
            D6R_REQUIRE(f.frame(428, 362 - (slot - menu.setupPlayersScroll) * 22 - 2, 294, 22, 2));
        }
        D6R_REQUIRE_EQ(7, menu.setupPlayersScroll);
        const auto count = menu.localPlayers.size();
        canvasClick(760, 204); // Former clipped fifth row must have no pointer target.
        D6R_REQUIRE_EQ(count, menu.localPlayers.size());

        for (const std::string &reason : {std::string(Network::PublicSession::SecurityFailure),
                                        std::string("Connection not authorized."),
                                        std::string(Network::PublicSession::Maintenance),
                                        std::string(Network::PublicSession::ControllerExpired)}) {
            const bool terminal = reason == Network::PublicSession::Maintenance || reason == Network::PublicSession::ControllerExpired;
            menu.runtime.current = {};
            auto &snapshot = menu.runtime.current;
            snapshot.publicSession = true; snapshot.journey = Client::NetworkJourney::Failure;
            snapshot.failure = reason; snapshot.endpoint = {"localhost", 26660};
            snapshot.retryBlockReason = terminal ? Client::NetworkRetryBlockReason::EndedSession : Client::NetworkRetryBlockReason::InvalidSetup;
            if (terminal) { snapshot.canonical = canonical(91, Network::Replication::Phase::Lobby); snapshot.localParticipantId = 2; }
            menu.focus = 0; f.draw();
            D6R_REQUIRE(f.text(terminal ? "SESSION ENDED" : "CONNECTION FAILED"));
            menu.joinFromBrowser = true; f.draw();
            D6R_REQUIRE(f.text("Return to browser") && !f.text("Return to main menu"));
            D6R_REQUIRE_EQ(!terminal, !textQuads("Endpoint:").empty());
            D6R_REQUIRE_EQ(terminal, f.text("Retry unavailable"));
            D6R_REQUIRE(!f.text("Retry"));
            D6R_REQUIRE(f.frame(313, 268, 224, 38, 2)); // Edit setup is focused.
            const auto retainedFailure = snapshot;
            canvasClick(100, 285);
            D6R_REQUIRE(snapshot.journey == Client::NetworkJourney::Failure && menu.focus == 0);
            f.key(SDLK_TAB); D6R_REQUIRE_EQ(1, menu.focus);
            f.key(SDLK_TAB); D6R_REQUIRE_EQ(0, menu.focus);
            f.key(SDLK_RETURN);
            D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join);
            D6R_REQUIRE_EQ(reason == "Connection not authorized." ? 2 : 0, menu.focus);
            menu.runtime.current = retainedFailure;
            menu.password = "synthetic-review-only";
            menu.focus = 1; f.draw(); menu.activate();
            D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser && menu.password.empty());
        }

        menu.runtime.current = {};
        auto &snapshot = menu.runtime.current;
        snapshot.publicSession = snapshot.host = true;
        snapshot.journey = Client::NetworkJourney::Reconnecting;
        snapshot.endpoint = {"localhost", 26660};
        snapshot.canonical = canonical(91, Network::Replication::Phase::ActiveRound);
        snapshot.localParticipantId = 1; snapshot.reconnectSeconds = 1;
        menu.showConfirmation(NetworkMenu::Confirmation::End); f.draw();
        std::string consequence;
        for (const auto &quad : f.recorder.quads) {
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                    [&](const auto &item) { return item.texture == quad.material.getTexture(); });
            if (entry != f.font.fontCache.entryList.end()
                && (entry->text.find("Reconnect will stop.") == 0 || entry->text.find("reconnect time expires.") != std::string::npos)) {
                if (!consequence.empty()) consequence += ' ';
                consequence += entry->text;
            }
        }
        D6R_REQUIRE_EQ(std::string("Reconnect will stop. The session ends when the service receives the request or the reconnect time expires."), consequence);
        D6R_REQUIRE(f.text("End session for everyone?"));
        menu.activate(); D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty()); // Opening press remains protected.
        menu.confirmationInputArmed = true; menu.activate();
        D6R_REQUIRE_EQ(1u, menu.runtime.pendingGuestCommands.size());
        const auto action = Network::Lifecycle::deserializeParticipantAction(menu.runtime.pendingGuestCommands.front());
        D6R_REQUIRE(action && action->kind == Network::Lifecycle::ParticipantActionKind::Leave && action->participantId == 1);
        menu.runtime.current = {};
        menu.update(0); D6R_REQUIRE(menu.isClosed());
        menu.beforeClose(nullptr); menu.departure = NetworkMenu::Confirmation::None;
    }
}

D6R_TEST_CASE("UX-NET review disabled focused setup start and missing-controller Ready stay visible and blocked") {
    ReviewMenuFixture f;
    ReviewController controller(f);
    auto &menu = f.menu;
    for (auto screen: {NetworkMenu::SetupScreen::Host, NetworkMenu::SetupScreen::Join}) {
        menu.setupScreen = screen; menu.port.clear();
        const int startX = screen == NetworkMenu::SetupScreen::Host ? 117 : 275;
        const int startY = screen == NetworkMenu::SetupScreen::Host ? 38 : 82;
        const int startFocus = menu.setupFields() + 2;
        menu.focus = startFocus - 1;
        controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
        D6R_REQUIRE_EQ(startFocus, menu.focus); // Traversal still reaches disabled Start/Connect.
        f.draw(); D6R_REQUIRE(f.frame(startX, startY, 300, 32, 1)); D6R_REQUIRE(f.frame(startX - 2, startY - 2, 304, 36, 2));
        const std::string caption = screen == NetworkMenu::SetupScreen::Host ? "Start session" : "Connect";
        D6R_REQUIRE(f.text(caption)); D6R_REQUIRE(!f.text(caption + " (disabled)"));
        f.key(SDLK_RETURN); f.key(SDLK_SPACE); f.click(startX + 150, startY + 16);
        controller.pulse(SDL_CONTROLLER_BUTTON_A);
        D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
        D6R_REQUIRE_EQ(startFocus, menu.focus); D6R_REQUIRE(!menu.runtime.supervisor);
        f.key(SDLK_UP); D6R_REQUIRE_EQ(startFocus - 1, menu.focus);
        f.key(SDLK_TAB); D6R_REQUIRE_EQ(startFocus, menu.focus);
        menu.port = "26660"; f.draw();
        D6R_REQUIRE(f.text(caption)); D6R_REQUIRE(!f.frame(startX, startY, 300, 32, 1));
    }
    f.lobby(); menu.runtime.supervisor = std::make_unique<Client::HostServiceSupervisor>();
    for (bool retained: {false, true}) {
        menu.runtime.current.canonical->result.available = retained;
        menu.focus = 13; f.key(SDLK_TAB); D6R_REQUIRE_EQ(14, menu.focus);
        f.draw(); D6R_REQUIRE(f.frame(408, 54, 210, 24, 1)); D6R_REQUIRE(f.frame(406, 52, 214, 28, 2));
        D6R_REQUIRE(f.text("Start match")); D6R_REQUIRE(!f.text("Start match (disabled)"));
        D6R_REQUIRE(f.text("Waiting for Guest 2 to be ready."));
        f.key(SDLK_RETURN); f.key(SDLK_SPACE); f.click(500, 66); controller.pulse(SDL_CONTROLLER_BUTTON_A);
        D6R_REQUIRE(menu.runtime.pendingHostCommands.empty());
        D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Lobby);
        menu.runtime.current.canonical->participants[1].ready = true; f.draw();
        D6R_REQUIRE(f.text("Start match")); D6R_REQUIRE(!f.frame(408, 54, 210, 24, 1));
        menu.runtime.current.canonical->participants[1].ready = false;
    }

    // Model a removed binding absent from the current control registry, through
    // the existing removal/rescan hook. This is not physical hotplug evidence.
    f.lobby(false); menu.runtime.supervisor.reset(); menu.focus = 2;
    menu.localPlayers[0].controlDescription = "Removed controller binding";
    menu.joyDeviceRemovedEvent(JoyDeviceRemovedEvent(-1));
    D6R_REQUIRE(menu.localPlayers[0].controls == nullptr); D6R_REQUIRE_EQ(2, menu.focus);
    f.draw(); D6R_REQUIRE(f.frame(40, 54, 220, 24, 1)); D6R_REQUIRE(f.frame(38, 52, 224, 28, 2));
    f.key(SDLK_RETURN); f.key(SDLK_SPACE); f.click(150, 66); controller.pulse(SDL_CONTROLLER_BUTTON_A);
    D6R_REQUIRE_EQ(2, menu.focus); D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
    D6R_REQUIRE(!menu.runtime.current.canonical->participants[1].ready);
}

D6R_TEST_CASE("UX-NET browser captions stay unchanged when join refresh and paging are disabled") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    menu.setupScreen = NetworkMenu::SetupScreen::Browser;
    const auto captions = [&] {
        f.draw();
        for (const auto &caption: {"Join selected", "Refresh", "Direct connect", "Back"}) {
            D6R_REQUIRE(f.text(caption)); D6R_REQUIRE(!f.text(std::string(caption) + " (disabled)"));
        }
        const bool pagination = menu.browser.hasPrevious() || !menu.browser.result().nextCursor.empty();
        for (const auto &caption: {"Previous page", "Next page"}) {
            D6R_REQUIRE_EQ(pagination, f.text(caption));
            D6R_REQUIRE(!f.text(std::string(caption) + " (disabled)"));
        }
    };
    captions(); // Empty/unavailable: joining and paging are disabled.
    D6R_REQUIRE(!menu.browserFocusEnabled(1));
    D6R_REQUIRE(f.frame(32, 32, 250, 32, 1));
    D6R_REQUIRE(!f.frame(32, 72, 250, 24, 1));
    D6R_REQUIRE(!f.frame(568, 72, 250, 24, 1));
    menu.focus = 1; f.key(SDLK_RETURN); f.key(SDLK_SPACE); f.click(100, 36);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    D6R_REQUIRE(!menu.browserSelection);
    f.click(100, 36, false); // Release before observing enabled, unpressed bevels.

    Client::DirectoryListing row;
    row.id = row.sessionId = std::string(32, 'a'); row.endpoint = {"127.0.0.1", 26660};
    row.phase = "lobby"; row.mode = "deathmatch"; row.players = 1; row.capacity = 15;
    row.expiresAt = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count() + 60000;
    menu.browser.page = {true, {row}, "next-page"};
    menu.browser.received = std::chrono::steady_clock::now(); menu.selectedListing = row.id;
    captions(); D6R_REQUIRE(menu.browserFocusEnabled(1)); D6R_REQUIRE(menu.browserFocusEnabled(5));
    D6R_REQUIRE(!f.frame(32, 32, 250, 32, 1));
    D6R_REQUIRE(f.raisedBevel(32, 32, 250, 32));
    D6R_REQUIRE(f.frame(32, 72, 250, 24, 1));
    D6R_REQUIRE(!f.frame(568, 72, 250, 24, 1));
    D6R_REQUIRE(f.raisedBevel(568, 72, 250, 24));

    std::promise<Client::DirectoryPage> pending;
    menu.browser.pending = pending.get_future();
    captions(); // Loading also disables Refresh, even with retained rows.
    D6R_REQUIRE(!menu.browserFocusEnabled(1)); D6R_REQUIRE(!menu.browserFocusEnabled(2));
    D6R_REQUIRE(!menu.browserFocusEnabled(5)); D6R_REQUIRE(f.frame(706, 518, 112, 24, 1));
    D6R_REQUIRE(f.frame(32, 32, 250, 32, 1));
    D6R_REQUIRE(f.frame(32, 72, 250, 24, 1) && f.frame(568, 72, 250, 24, 1));
    menu.focus = 2; f.key(SDLK_RETURN); f.click(766, 530);
    D6R_REQUIRE(menu.browser.loading()); D6R_REQUIRE(!menu.browserSelection);
}

D6R_TEST_CASE("UX-NET-04 settings retain bounded cycle values checkbox states and guest read-only presentation") {
    ReviewMenuFixture f;
    for (bool dedicated: {false, true}) for (bool retained: {false, true}) for (bool host: {true, false}) {
        f.lobby(host, retained);
        f.menu.runtime.current.publicSession = dedicated;
        auto &state = *f.menu.runtime.current.canonical;
        state.settings.mode = "Team deathmatch"; state.settings.teamCount = 4;
        state.settings.friendlyFire = state.settings.assistance = state.settings.burnableTrees = true;
        state.settings.quickLiquid = false; state.settings.roundLimit = 99;
        state.settings.levelPlan = "Shuffle all levels";
        state.settings.fixedLevel = "levels/ž" + std::string(40, 'x') + ".json";
        f.menu.focus = host ? 3 : 0; // One row-level Mode stop, or a guest-owned value.
        const auto before = lobbyConfigurationFingerprint(f.menu.runtime.snapshot());
        f.draw();
        for (const auto &text: {"Team deathmatch", "Shuffle all levels", "99", "Friendly fire: On",
                               "Assistance: On", "Quick Liquid: Off", "Burnable Trees: On"})
            D6R_REQUIRE(f.text(text));
        D6R_REQUIRE(f.text("Mode:") && f.text("Rounds 1–99:"));
        D6R_REQUIRE_EQ(host, f.text("↻"));
        constexpr int left = 584, bottom = 427, width = 226;
        D6R_REQUIRE_EQ(host, f.frame(left - 2, bottom - 2, width + 4, 23, 2));
        const auto textAt = [&](const std::string &text, int x, int y) {
            const auto &quad = reviewTextQuad(f, text, 16);
            D6R_REQUIRE(quad.vertices[0].x >= x && quad.vertices[2].x <= x + width - 4);
            D6R_REQUIRE_EQ(float(y), quad.vertices[0].y);
        };
        textAt("Team deathmatch", left, bottom + 1);
        textAt("Teams:", left, 400);
        textAt("Friendly fire: On", left, 372);
        textAt("Assistance: On", left, 344);
        textAt("Quick Liquid: Off", left, 316);
        textAt("Burnable Trees: On", left, 288);
        textAt("99", left, 260);
        textAt("Shuffle all levels", left, 232);
        const auto levelName = "ž" + std::string(host ? 16 : 17, 'x') + "…";
        const int levelY = 204;
        textAt(levelName, left, levelY);
        const auto &level = reviewTextQuad(f, levelName, 16);
        const auto &levelLabel = reviewTextQuad(f, "Level:", 16);
        D6R_REQUIRE_EQ(float(levelY), levelLabel.vertices[0].y);
        D6R_REQUIRE(levelLabel.vertices[2].x < level.vertices[0].x);
        const auto &mode = reviewTextQuad(f, "Team deathmatch", 16);
        int markers = 0, insets = 0;
        for (const auto &quad: f.recorder.quads) {
            if (quad.vertices[0].x < left || quad.vertices[2].x > 810
                || quad.vertices[0].y < 203 || quad.vertices[2].y > bottom + 19) continue;
            if (quad.material.getTexture() == Texture{} && quad.material.getColor() == Color::WHITE) {
                ++insets;
                if (quad.vertices[0].y == levelY - 1) {
                    D6R_REQUIRE(levelLabel.vertices[2].x < quad.vertices[0].x);
                    D6R_REQUIRE(quad.vertices[0].x < level.vertices[0].x);
                }
            }
            if (std::none_of(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(), [&](const auto &entry) {
                return entry.texture == quad.material.getTexture() && entry.text == "↻";
            })) continue;
            ++markers;
            if (quad.vertices[0].y == levelY) D6R_REQUIRE(level.vertices[2].x < quad.vertices[0].x);
            if (quad.vertices[0].y == bottom + 1 && quad.vertices[0].x < left + width)
                D6R_REQUIRE(mode.vertices[2].x < quad.vertices[0].x);
        }
        D6R_REQUIRE_EQ(host ? 5 : 0, markers);
        D6R_REQUIRE_EQ(host ? 5 : 0, insets);
        // Checked and unchecked squares use opposite MENU-01 bevels; guests get neither.
        const int squareX = left + 4;
        const int squareY = 372;
        const auto checked = std::find_if(f.recorder.lines.begin(), f.recorder.lines.end(), [&](const auto &line) {
            return line.start.x == squareX && line.start.y == squareY
                && line.end.x == squareX && line.end.y == squareY + 15 && line.color == Color::BLACK;
        });
        D6R_REQUIRE_EQ(host, checked != f.recorder.lines.end());
        const int offX = left + 4;
        const int offY = 316;
        const auto unchecked = std::find_if(f.recorder.lines.begin(), f.recorder.lines.end(), [&](const auto &line) {
            return line.start.x == offX && line.start.y == offY
                && line.end.x == offX && line.end.y == offY + 15 && line.color == Color(235);
        });
        D6R_REQUIRE_EQ(host, unchecked != f.recorder.lines.end());
        // Full-size text and all setting text stay inside the existing row, including UTF-8 clipping.
        for (const auto &quad: f.recorder.quads) {
            const auto entry = std::find_if(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(),
                [&](const auto &item) { return item.texture == quad.material.getTexture(); });
            if (entry == f.font.fontCache.entryList.end()) continue;
            const float x = quad.vertices[0].x, y = quad.vertices[0].y;
            if (x < left || y < 203 || y > bottom + 1) continue;
            D6R_REQUIRE_EQ(16.0f, quad.vertices[2].y - y);
            D6R_REQUIRE(quad.vertices[2].x <= left + width - 2);
        }
        D6R_REQUIRE_EQ(before, lobbyConfigurationFingerprint(f.menu.runtime.snapshot()));
        D6R_REQUIRE(f.menu.runtime.pendingHostCommands.empty());
        if (host && retained) {
            f.menu.focus = 7; // Team Level is the lowest sidebar row.
            f.draw();
            D6R_REQUIRE(f.frame(582, 201, 230, 23, 2));
        }
        state.settings.mode = "Deathmatch";
        f.draw();
        D6R_REQUIRE(!f.text("Friendly fire: On") && !f.text("Teams:"));
        textAt("Assistance: On", left, 400);
        textAt("Quick Liquid: Off", left, 372);
        textAt("Burnable Trees: On", left, 344);
        textAt("99", left, 316);
        textAt("Shuffle all levels", left, 288);
        textAt(levelName, left, 260);
    }
}

D6R_TEST_CASE("NET-03 removed service selector has no traversal or scaled pointer target") {
    ReviewMenuFixture f;
    ReviewController controller(f);
    auto &menu = f.menu;
    menu.enterDirectSetup();
    menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
    D6R_REQUIRE_EQ(menu.setupFields() + int(menu.availablePersons.size()) + int(menu.localPlayers.size()) * 2 + 1, menu.focus);
    menu.moveFocus(1); D6R_REQUIRE_EQ(0, menu.focus);
    for (const auto &size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1920, 1080}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        const float scale = std::min(1.35f, std::min(float(size.first) / 850, float(size.second) / 700));
        for (const int x: {230, 790}) {
            const auto prior = menu.address;
            menu.focus = 0;
            const int px = (size.first - int(850 * scale)) / 2 + int(x * scale);
            const int py = (size.second - int(700 * scale)) / 2 + int(536 * scale);
            f.click(px, py); D6R_REQUIRE(menu.address == prior && menu.focus == 0);
            f.click(px, py, false); D6R_REQUIRE(menu.address == prior);
            D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
        }
        f.draw(); D6R_REQUIRE(!f.frame(222, 524, 590, 28, 2));
    }
    D6R_REQUIRE(menu.setupFields() == 3);
    menu.focus = 0; menu.moveFocus(1); D6R_REQUIRE_EQ(1, menu.focus);
    f.draw(); D6R_REQUIRE(!f.text("Service type:"));
}

D6R_TEST_CASE("NET-03 invalid endpoint paste stays invalid rather than normalizing into another destination") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    menu.enterDirectSetup();
    {
        menu.password = "synthetic-input-test";
        for (const std::string &invalid: {std::string("https://operator.example"), std::string("operator.example/path"),
                                         std::string("operator.example:26660"), std::string("operator example"),
                                         std::string("::1"), std::string(254, 'a')}) {
            menu.address.clear(); menu.port = "26660"; menu.focus = 0; menu.enterText(invalid);
            D6R_REQUIRE_EQ(invalid, menu.address);
            std::string reason; D6R_REQUIRE(!menu.setupValid(reason));
            D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
        }
        for (const std::string &invalid: {std::string("+1"), std::string("12 34"), std::string("65536"),
                                         std::string("0"), std::string("1234567")}) {
            menu.address = "operator.example"; menu.port.clear(); menu.focus = 1; menu.enterText(invalid);
            Network::Endpoint endpoint; D6R_REQUIRE(!menu.endpoint(endpoint));
        }
    }
}

D6R_TEST_CASE("dedicated controller uses current whole-row settings and guests cannot enqueue host commands") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    f.lobby(true); menu.runtime.current.publicSession = true;
    menu.runtime.current.canonical->settings.mode = "Team deathmatch";
    menu.hostSetup.localPlayerNames = {"Ada"}; menu.hostSetup.roundLimit = 99;
    menu.hostSetup.localPlayerAppearances = {menu.localPlayers[0].appearance};
    f.draw();
    f.click(590, 268); // Same Round-limit row as the player-hosted layout.
    D6R_REQUIRE_EQ(8, menu.focus); D6R_REQUIRE_EQ(1u, menu.hostSetup.roundLimit);
    D6R_REQUIRE_EQ(1u, menu.runtime.pendingGuestCommands.size());
    const auto command = Network::HostComposition::deserialize(menu.runtime.pendingGuestCommands.front());
    D6R_REQUIRE(command && command->kind == Network::HostComposition::Kind::UpdateSetup && command->setup);
    D6R_REQUIRE_EQ(1u, command->setup->roundLimit);
    f.click(590, 268, false);
    menu.keyEvent(KeyPressEvent(SDLK_RETURN, SysEvent::ButtonState::PRESSED, 0, true));
    D6R_REQUIRE_EQ(1u, menu.runtime.pendingGuestCommands.size());
    f.lobby(false); menu.runtime.current.publicSession = true;
    menu.runtime.current.canonical->settings.mode = "Team deathmatch";
    f.click(590, 268); D6R_REQUIRE_EQ(0, menu.focus);
    D6R_REQUIRE_EQ(1u, menu.runtime.pendingGuestCommands.size());
    f.draw(); D6R_REQUIRE(!f.text("↻") && f.text("Mode:"));
    D6R_REQUIRE(!f.text("Directory: Unavailable • Retry publication (F5)"));
}

D6R_TEST_CASE("UX-NET-04 settings preserve whole-row press wrap toggles traversal and rejection") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    f.lobby();
    menu.runtime.current.canonical->settings.mode = "Team deathmatch";
    menu.hostSetup.localPlayerNames = {"Ada"};
    menu.hostSetup.localPlayerAppearances = {menu.localPlayers[0].appearance};
    menu.hostSetup.roundLimit = 99;
    menu.runtime.supervisor = std::make_unique<Client::HostServiceSupervisor>();
    f.draw();
    f.click(590, 312); // The former Rounds label now falls between displayed rows.
    f.click(590, 312, false);
    D6R_REQUIRE_EQ(0, menu.focus); D6R_REQUIRE(menu.runtime.pendingHostCommands.empty());
    f.click(590, 268); // New Rounds label: one press, not a textbox.
    D6R_REQUIRE_EQ(8, menu.focus); D6R_REQUIRE_EQ(1u, menu.hostSetup.roundLimit);
    D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingHostCommands.size());
    f.click(590, 268, false);
    menu.keyEvent(KeyPressEvent(SDLK_RETURN, SysEvent::ButtonState::PRESSED, 0, true));
    D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingHostCommands.size());
    f.key(SDLK_9); D6R_REQUIRE_EQ(1u, menu.hostSetup.roundLimit); // Not a textbox.
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(9, menu.focus);
    const bool assistance = menu.hostSetup.assistance;
    f.click(795, 352); D6R_REQUIRE_EQ(!assistance, menu.hostSetup.assistance);
    D6R_REQUIRE_EQ(std::size_t(2), menu.runtime.pendingHostCommands.size());
    menu.availableLevels = {"levels/duel_01.json", "levels/duel_02.json"};
    menu.hostSetup.levelPlan = "Random level";
    f.click(795, 240); D6R_REQUIRE_EQ(std::string("Fixed level"), menu.hostSetup.levelPlan);
    menu.runtime.supervisor.reset();
    const auto rejectedRounds = menu.hostSetup.roundLimit;
    f.click(795, 268); D6R_REQUIRE_EQ(rejectedRounds, menu.hostSetup.roundLimit);
    const auto queued = menu.runtime.pendingHostCommands.size();
    f.lobby(false);
    f.click(590, 268); f.key(SDLK_9);
    D6R_REQUIRE_EQ(0, menu.focus); D6R_REQUIRE_EQ(queued, menu.runtime.pendingHostCommands.size());
}

D6R_TEST_CASE("UX-NET-04 settings hit targets follow one stack and collapse hidden Team rows") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    f.lobby(true, true);
    auto &state = *menu.runtime.current.canonical;
    state.settings.mode = menu.hostSetup.mode = "Team deathmatch";
    menu.hostSetup.teamCount = 4;
    menu.hostSetup.localPlayerNames = {"Ada"};
    menu.hostSetup.localPlayerAppearances = {menu.localPlayers[0].appearance};
    menu.runtime.supervisor = std::make_unique<Client::HostServiceSupervisor>();
    menu.availableLevels = {"levels/duel_01.json", "levels/duel_02.json"};
    menu.hostSetup.fixedLevel = menu.availableLevels.front();
    menu.hostSetup.levelPlan = "Shuffle all levels";
    f.draw();
    const auto click = [&](int x, int y) {
        const auto width = f.video.screen.getClientWidth(), height = f.video.screen.getClientHeight();
        const auto scale = std::min(1.35f, std::min(width / 850.0f, height / 700.0f));
        const int px = (width - int(850 * scale)) / 2 + int(x * scale);
        const int py = (height - int(700 * scale)) / 2 + int(y * scale);
        f.click(px, py); f.click(px, py, false);
    };
    click(797, 268); // Trailing cycle marker, not a separate focus stop.
    D6R_REQUIRE_EQ(8, menu.focus);
    D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingHostCommands.size());
    click(590, 212); // The Level label works even under a non-fixed plan.
    D6R_REQUIRE_EQ(7, menu.focus);
    D6R_REQUIRE_EQ(menu.availableLevels.back(), menu.hostSetup.fixedLevel);
    D6R_REQUIRE_EQ(std::string("Fixed level"), menu.hostSetup.levelPlan);
    D6R_REQUIRE_EQ(std::size_t(2), menu.runtime.pendingHostCommands.size());
    click(500, 449); // Former left column.
    click(790, 449); // Former right column, now above the first row.
    click(590, 421); // Gap between rows.
    D6R_REQUIRE_EQ(std::size_t(2), menu.runtime.pendingHostCommands.size());
    D6R_REQUIRE_EQ(7, menu.focus);
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(8, menu.focus); // Rounds still follows Level in traversal.
    menu.runtime.pendingHostCommands.clear();
    ReviewController controller(f);
    controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN); D6R_REQUIRE_EQ(9, menu.focus);

    for (const auto &size: {std::pair{850,700}, std::pair{1280,720}, std::pair{1280,900}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        for (bool retained: {true, false}) {
            f.lobby(true, retained);
            menu.hostSetup.mode = "Deathmatch";
            menu.hostSetup.teamCount = 0;
            f.draw();
            click(590, 212); // Team layout's old Level allocation is now empty.
            D6R_REQUIRE_EQ(0, menu.focus);
            const auto commands = menu.runtime.pendingHostCommands.size();
            const bool assistance = menu.hostSetup.assistance;
            click(590, 408); // Assistance fills the first vacated Team slot.
            D6R_REQUIRE_EQ(9, menu.focus);
            D6R_REQUIRE_EQ(!assistance, menu.hostSetup.assistance);
            D6R_REQUIRE_EQ(commands + 1, menu.runtime.pendingHostCommands.size());
            for (const auto *mode: {"Deathmatch", "Team deathmatch"}) {
                f.lobby(false, retained);
                menu.runtime.current.canonical->settings.mode = mode;
                f.draw();
                click(590, 408); click(797, 435);
                D6R_REQUIRE_EQ(0, menu.focus);
                D6R_REQUIRE_EQ(commands + 1, menu.runtime.pendingHostCommands.size());
                D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
            }
        }
    }
}

D6R_TEST_CASE("UX-NET-04 settings ignore a different row under the pointer until it is painted") {
    for (bool retained: {false, true}) {
        ReviewMenuFixture f;
        auto &menu = f.menu;
        f.lobby(true, retained);
        auto &settings = menu.runtime.current.canonical->settings;
        settings.mode = menu.hostSetup.mode = "Team deathmatch";
        menu.hostSetup.teamCount = 4;
        menu.hostSetup.localPlayerNames = {"Ada"};
        menu.hostSetup.localPlayerAppearances = {menu.localPlayers[0].appearance};
        menu.hostSetup.levelPlan = "Fixed level";
        menu.runtime.supervisor = std::make_unique<Client::HostServiceSupervisor>();
        f.draw();
        D6R_REQUIRE(f.text("Teams:"));

        // Simulate authoritative layout changes after rendering and before the next input dispatch.
        settings.mode = menu.hostSetup.mode = "Deathmatch";
        menu.hostSetup.teamCount = 0;
        const bool assistance = menu.hostSetup.assistance;
        constexpr int x = 590, y = 408;
        f.click(x, y); // Still shows Teams, not Assistance.
        D6R_REQUIRE_EQ(0, menu.focus);
        D6R_REQUIRE(menu.runtime.pendingHostCommands.empty());
        f.draw();
        D6R_REQUIRE(!f.text("Teams:"));
        f.click(x, y, false); // A rejected press cannot activate the newly painted row on release.
        D6R_REQUIRE(menu.runtime.pendingHostCommands.empty());
        f.click(x, y);
        D6R_REQUIRE_EQ(9, menu.focus);
        D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingHostCommands.size());
        D6R_REQUIRE_EQ(!assistance, menu.hostSetup.assistance);
        D6R_REQUIRE_EQ(std::string("Fixed level"), menu.hostSetup.levelPlan);
    }
}

D6R_TEST_CASE("UX-NET review retained host reorder help is inert until baseline keyboard or controller focus") {
    ReviewMenuFixture f;
    ReviewController controller(f);
    auto &menu = f.menu;
    f.lobby(true, true); menu.runtime.supervisor = std::make_unique<Client::HostServiceSupervisor>();
    const std::string help = "Reorder: Tab/↑↓/pad ↑↓; Enter/Space/Confirm";
    const auto unchanged = lobbyConfigurationFingerprint(menu.runtime.snapshot());
    f.draw(); D6R_REQUIRE(f.text(help)); D6R_REQUIRE(!f.frame(40, 370, 360, 22, 2));
    f.click(100, 380); f.click(100, 380, false);
    D6R_REQUIRE_EQ(0, menu.focus); D6R_REQUIRE(menu.runtime.pendingHostCommands.empty());
    for (int i = 0; i < 12 && menu.focus != 12; ++i) f.key(SDLK_TAB);
    D6R_REQUIRE_EQ(12, menu.focus); f.draw();
    D6R_REQUIRE(f.text("> Reorder 1. Ada")); D6R_REQUIRE(f.frame(40, 370, 360, 22, 2));
    f.key(SDLK_SPACE);
    D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingHostCommands.size());
    D6R_REQUIRE(menu.runtime.pendingHostCommands.front() == Network::HostComposition::serializeRosterMove(101, 1));
    menu.runtime.pendingHostCommands.clear();
    f.key(SDLK_UP); D6R_REQUIRE_EQ(11, menu.focus);
    controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN); D6R_REQUIRE_EQ(12, menu.focus);
    controller.pulse(SDL_CONTROLLER_BUTTON_A);
    D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingHostCommands.size());
    D6R_REQUIRE(menu.runtime.pendingHostCommands.front() == Network::HostComposition::serializeRosterMove(101, 1));
    menu.runtime.pendingHostCommands.clear();
    f.click(100, 398); f.click(100, 398, false); // The new title strip is not a target.
    D6R_REQUIRE(menu.runtime.pendingHostCommands.empty());
    f.click(100, 380); D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingHostCommands.size());
    f.click(100, 380, false); D6R_REQUIRE_EQ(std::size_t(1), menu.runtime.pendingHostCommands.size());
    D6R_REQUIRE(menu.runtime.pendingHostCommands.front() == Network::HostComposition::serializeRosterMove(101, 1));
    D6R_REQUIRE_EQ(unchanged, lobbyConfigurationFingerprint(menu.runtime.snapshot()));
    menu.runtime.pendingHostCommands.clear();
    f.lobby(false, true); f.draw(); D6R_REQUIRE(!f.text(help));
    D6R_REQUIRE(f.text("Host settings and authoritative roster order are read-only."));
    f.click(100, 380); D6R_REQUIRE_EQ(0, menu.focus);
    D6R_REQUIRE(menu.runtime.pendingHostCommands.empty());
}

D6R_TEST_CASE("UX-NET review active Tab score remains informational and does not own scroll input") {
    ReviewMenuFixture f;
    auto &menu = f.menu;
    menu.runtime.current.canonical = canonical(91, Network::Replication::Phase::ActiveRound);
    menu.runtime.current.journey = Client::NetworkJourney::Match;
    menu.lastJourney = menu.lastStableJourney = Client::NetworkJourney::Match;
    menu.scoreOverlay = true;
    // Exercise the actual result drawing without depending on world fixture assets.
    menu.drawActiveScore(*menu.runtime.current.canonical);
    D6R_REQUIRE(!f.text("<") && !f.text(">") && !f.text("PgUp/PgDn • ←/→"));
    D6R_REQUIRE(f.text("Columns 0–0/0 • Rows 0–0/0"));
    D6R_REQUIRE(!f.frame(48, 64, 560, 26, 2));
    D6R_REQUIRE(std::none_of(f.recorder.lines.begin(), f.recorder.lines.end(), [](const auto &line) {
        return line.start.y >= 66 && line.start.y <= 88;
    }));
    for (auto key: {SDLK_LEFT, SDLK_RIGHT, SDLK_PAGEUP, SDLK_PAGEDOWN}) f.key(key);
    f.click(62, 76); f.click(586, 76); menu.mouseWheelEvent(MouseWheelEvent(200, 150, 1, -1));
    D6R_REQUIRE_EQ(0, menu.retainedScroll.vertical); D6R_REQUIRE_EQ(0, menu.retainedScroll.horizontal);
    D6R_REQUIRE_EQ(0, menu.focus); D6R_REQUIRE_EQ(0u, menu.consumedKeyboardActions);
    f.application.input.setPressed(SDLK_RIGHT, true); menu.update(0);
    D6R_REQUIRE((menu.runtime.sampledActions[0] & Network::Input::MoveRight) != 0);
    D6R_REQUIRE(!menu.runtime.gameplayInputSuppressed);
    f.application.input.setPressed(SDLK_RIGHT, false); menu.update(0);
    f.key(SDLK_TAB); D6R_REQUIRE(!menu.scoreOverlay);
    menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, 0, true));
    D6R_REQUIRE(!menu.scoreOverlay); f.key(SDLK_TAB); D6R_REQUIRE(menu.scoreOverlay);
}

D6R_TEST_CASE("NET-DIR refresh shrink normalizes visible rows selection and input through update and render") {
    char name[] = "duel6r-browser-shrink-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot; std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recording = std::make_unique<Test::RecordingRenderer>();
    auto &recorder = *recording; video.renderer = std::move(recording);
    Font font(recorder); font.load("data/font.ttf", application.console);
    auto &original = *application.service;
    AppService service(font, original.getConsole(), original.getTextureManager(), video,
        original.getInput(), original.getControlsManager(), original.getSound(), original.getScriptManager());
    NetworkMenu menu(service, application.gameResources, {}, [] {});
    menu.setupScreen = NetworkMenu::SetupScreen::Browser;
    const auto texts = [&] {
        recorder.draws.clear(); recorder.quads.clear(); menu.render(); std::string result;
        for (const auto &draw: recorder.draws) {
            const auto found = std::find_if(font.fontCache.entryList.begin(), font.fontCache.entryList.end(),
                [&](const auto &entry) { return entry.texture == draw.material.getTexture(); });
            if (found != font.fontCache.entryList.end()) result += found->text + "\n";
        }
        return result;
    };
    std::vector<Client::DirectoryListing> rows;
    for (int index = 0; index < 25; ++index) {
        Client::DirectoryListing row;
        row.id = std::string(30, 'a') + std::to_string(10 + index); row.sessionId = row.id;
        row.endpoint = {"127.0.0.1", static_cast<std::uint16_t>(25000 + index)};
        row.mode = "deathmatch"; row.phase = "lobby"; row.players = 1; row.capacity = 15;
        row.expiresAt = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count() + 60000;
        rows.push_back(row);
    }
    const auto deliver = [&](Client::DirectoryPage page) {
        std::promise<Client::DirectoryPage> response;
        menu.browser.pending = response.get_future();
        response.set_value(std::move(page)); menu.update(0);
    };
    const auto scrollToLast = [&] {
        menu.browser.requested = std::chrono::steady_clock::now();
        deliver({true, rows, "next-page"}); menu.focus = 0;
        for (int index = 0; index < 25; ++index)
            menu.keyEvent(KeyPressEvent(SDLK_DOWN, SysEvent::ButtonState::PRESSED, 0));
        D6R_REQUIRE_EQ(rows.back().id, menu.selectedListing);
        D6R_REQUIRE_EQ(15, menu.browserScroll); // Twenty-five listings with ten visible rows.
    };
    const auto requestRefresh = [&](bool automatic) {
        if (automatic) {
            menu.browser.requested -= std::chrono::seconds(21); menu.update(0);
        } else { menu.focus = 2; menu.activate(); }
        D6R_REQUIRE(menu.browser.loading());
    };
    for (bool automatic: {false, true}) {
        for (bool retainSelected: {false, true}) {
            scrollToLast();
            requestRefresh(automatic);
            const auto survivor = retainSelected ? rows.back() : rows.front();
            deliver({true, {survivor}, {}});
            D6R_REQUIRE_EQ(0, menu.browserScroll);
            D6R_REQUIRE_EQ(rows.back().id, menu.selectedListing);
            if (!retainSelected) {
                D6R_REQUIRE(!menu.browserFocusEnabled(1));
                D6R_REQUIRE(texts().find("Session is no longer listed.") != std::string::npos);
            }
            D6R_REQUIRE(texts().find("127.0.0.1:" + std::to_string(survivor.endpoint.port)
                ) != std::string::npos);
            if (retainSelected) D6R_REQUIRE(texts().find("Session: " + survivor.sessionId + "\nMode: Deathmatch") != std::string::npos);
            menu.focus = 0; menu.keyEvent(KeyPressEvent(SDLK_DOWN, SysEvent::ButtonState::PRESSED, 0));
            D6R_REQUIRE_EQ(survivor.id, menu.selectedListing);
            D6R_REQUIRE(menu.browserFocusEnabled(1));
        }
        scrollToLast(); requestRefresh(automatic); deliver({true, {}, {}});
        D6R_REQUIRE_EQ(0, menu.browserScroll); D6R_REQUIRE_EQ(rows.back().id, menu.selectedListing);
        D6R_REQUIRE(texts().find("No active sessions listed") != std::string::npos);
        requestRefresh(automatic); deliver({true, {rows.front()}, {}});
        D6R_REQUIRE(texts().find("127.0.0.1:25000") != std::string::npos);
    }
    scrollToLast();
    auto reordered = rows;
    std::rotate(reordered.begin(), reordered.end() - 1, reordered.end());
    deliver({true, reordered, {}});
    D6R_REQUIRE_EQ(rows.back().id, menu.selectedListing);
    D6R_REQUIRE_EQ(0, menu.browserScroll);
    D6R_REQUIRE(texts().find("127.0.0.1:25024") != std::string::npos);
    D6R_REQUIRE(texts().find("Session: " + rows.back().sessionId + "\nMode: Deathmatch") != std::string::npos);
    scrollToLast(); deliver({}); // Failed refresh retains data but disables joining.
    D6R_REQUIRE_EQ(rows.back().id, menu.selectedListing);
    D6R_REQUIRE(!menu.browserFocusEnabled(1));
    D6R_REQUIRE(texts().find("Directory unavailable") != std::string::npos);
    deliver({true, {rows.front()}, {}});
    const auto &screen = video.getScreen();
    const auto scale = std::min(1.35f, std::min(float(screen.getClientWidth()) / 850, float(screen.getClientHeight()) / 700));
    const auto tx = (screen.getClientWidth() - int(850 * scale)) / 2;
    const auto ty = (screen.getClientHeight() - int(700 * scale)) / 2;
    menu.mouseButtonEvent(MouseButtonEvent(tx + int(100 * scale), ty + int(474 * scale),
        SysEvent::MouseButton::LEFT, SysEvent::ButtonState::PRESSED, false));
    D6R_REQUIRE_EQ(rows.front().id, menu.selectedListing);
    D6R_REQUIRE(menu.browserFocusEnabled(1));
    // Page position is rendered from real cursor navigation, with no invented total.
    // Loopback has scrollable details before paging; skip disabled Previous on page one.
    scrollToLast();
    auto rendered = texts();
    D6R_REQUIRE(rendered.find("Page 1\n") != std::string::npos);
    D6R_REQUIRE(rendered.find("Previous page") < rendered.find("Join selected"));
    D6R_REQUIRE(rendered.find("Next page") < rendered.find("Join selected"));
    for (int expected: {7, 5, 1, 3, 6, 2, 0}) {
        menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, 0));
        menu.update(0); D6R_REQUIRE_EQ(expected, menu.focus);
    }
    for (int expected: {2, 6, 3, 1, 5, 7, 0}) {
        menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
        menu.update(0); D6R_REQUIRE_EQ(expected, menu.focus);
    }
    // The new pointer regions use the same scaled layout as rendering.
    menu.mouseButtonEvent(MouseButtonEvent(tx + int(600 * scale), ty + int(80 * scale),
        SysEvent::MouseButton::LEFT, SysEvent::ButtonState::PRESSED, false));
    menu.update(0);
    D6R_REQUIRE_EQ(0, menu.browserScroll); D6R_REQUIRE(menu.selectedListing.empty());
    deliver({true, {rows.front()}, "third-page"});
    rendered = texts();
    D6R_REQUIRE(rendered.find("Page 2\n") != std::string::npos);
    D6R_REQUIRE(rendered.find("127.0.0.1:25000") != std::string::npos);
    menu.focus = 0; menu.keyEvent(KeyPressEvent(SDLK_DOWN, SysEvent::ButtonState::PRESSED, 0));
    for (int expected: {7, 4, 5, 1, 3, 6, 2, 0}) {
        menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, 0));
        menu.update(0); D6R_REQUIRE_EQ(expected, menu.focus);
    }
    // Directional/controller traversal shares the same row -> details -> paging -> footer order.
    for (int expected: {7, 4, 5, 1, 3, 6, 2, 0}) {
        menu.moveFocus(1); D6R_REQUIRE_EQ(expected, menu.focus);
    }
    menu.browser.received -= std::chrono::seconds(31);
    for (int expected: {7, 4, 3, 6, 2, 0}) {
        menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, 0));
        D6R_REQUIRE_EQ(expected, menu.focus); // stale Next and Join stay excluded
    }
    menu.mouseButtonEvent(MouseButtonEvent(tx + int(100 * scale), ty + int(80 * scale),
        SysEvent::MouseButton::LEFT, SysEvent::ButtonState::PRESSED, false));
    menu.update(0);
    deliver({true, rows, {}});
    D6R_REQUIRE_EQ(0, menu.browserScroll);
    rendered = texts();
    D6R_REQUIRE(rendered.find("Page 1\n") == std::string::npos);
    D6R_REQUIRE(rendered.find("Previous page") == std::string::npos);
    D6R_REQUIRE(rendered.find("Next page") == std::string::npos);
    D6R_REQUIRE(rendered.find("127.0.0.1:25000") != std::string::npos);
    deliver({true, rows, "next-page"}); rendered = texts(); // Paging bounds apply only to a visible group.
    const auto textBounds = [&](const std::string &prefix) {
        for (const auto &quad: recorder.quads) {
            const auto entry = std::find_if(font.fontCache.entryList.begin(), font.fontCache.entryList.end(),
                [&](const auto &item) { return item.texture == quad.material.getTexture(); });
            if (entry == font.fontCache.entryList.end() || entry->text.find(prefix) != 0) continue;
            // Renderer::quad submits position/UV pairs; these are the first two
            // position arguments retained by the existing recording helper.
            return std::make_pair(std::min(quad.vertices[0].y, quad.vertices[2].y),
                                  std::max(quad.vertices[0].y, quad.vertices[2].y));
        }
        Duel6::Test::fail("rendered text bounds", __FILE__, __LINE__, prefix);
        return std::make_pair(0.0f, 0.0f);
    };
    D6R_REQUIRE(textBounds("Join selected").second < textBounds("Previous page").first);
    D6R_REQUIRE(textBounds("Join selected").second < textBounds("Next page").first);
    D6R_REQUIRE(rendered.find("A listing does not guarantee reachability.") == std::string::npos);
    // Refresh left this page unselected, so paging clears the table without selected details.
    D6R_REQUIRE(menu.selectedListing.empty());
    D6R_REQUIRE(textBounds("Page 1").second < textBounds("  127.0.0.1:25009").first);
    // Composed UX-NET-10-008 centers the captions in the inset y=32, h=32 footer row.
    for (const auto *caption: {"Join selected", "Direct connect", "Back"}) {
        const auto bounds = textBounds(caption);
        D6R_REQUIRE_EQ(40.0f, bounds.first);
        D6R_REQUIRE_EQ(56.0f, bounds.second);
    }
}

D6R_TEST_CASE("NET-ADM reviewed presenter uses authoritative per-player arrival age for every observer") {
    char name[] = "duel6r-arrival-render-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot; std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recorder = std::make_unique<Test::RecordingRenderer>();
    auto &recording = *recorder; video.renderer = std::move(recorder);
    auto state = canonical(91, Network::Replication::Phase::ActiveRound);
    Network::Replication::PlayerState existing, arrival;
    existing.playerId = 101; arrival.playerId = 103;
    state.players = {existing, arrival}; state.phaseTime = 500;
    Network::Replication::ContinuingEffectState effect;
    effect.effectId = 1; effect.playerId = 103; effect.type = "player-arrival"; effect.remaining = 120;
    state.effects = {effect};
    FaceList walls, sprites, water;
    const auto draw = [&](CanonicalWorldPresenter &presenter, const auto &player) {
        ArenaScene scene{{walls, sprites, water, Texture(), 0}};
        presenter.appendPlayerHud(state, player, 0, 0, scene);
        ArenaRenderer::render(recording, application.service->getFont(), scene);
    };
    // Host/existing/new observers all receive the same authoritative effect; no local first-snapshot timer.
    for (int observer = 0; observer < 3; ++observer) {
        CanonicalWorldPresenter presenter(*application.service, application.gameResources);
        presenter.update(0, &state, {});
        recording.lines.clear(); draw(presenter, existing);
        D6R_REQUIRE(recording.lines.empty());
        draw(presenter, arrival);
        D6R_REQUIRE_EQ(std::size_t(36), recording.lines.size());
        const auto initial = recording.lines.front().start;
        D6R_REQUIRE_NEAR(0.95f * 0.75f, std::sqrt(initial.x * initial.x + initial.y * initial.y), 0.001f);
    }
    state.effects[0].remaining = 30; state.phaseTime += 90;
    CanonicalWorldPresenter reconnect(*application.service, application.gameResources);
    reconnect.update(0, &state, {});
    recording.lines.clear(); draw(reconnect, arrival);
    D6R_REQUIRE_EQ(std::size_t(36), recording.lines.size());
    const auto point = recording.lines.front().start;
    D6R_REQUIRE_NEAR(0.95f, std::sqrt(point.x * point.x + point.y * point.y), 0.001f);
    state.effects.clear(); state.phaseTime += 30;
    recording.lines.clear(); draw(reconnect, arrival);
    D6R_REQUIRE(recording.lines.empty());
}

D6R_TEST_CASE("NET-02 Host password Configure Remove and Start handoff preserve only exact nonempty input") {
    using Journey = Client::NetworkJourney;
    ReviewMenuFixture f;
    ReviewController controller(f);
    auto &menu = f.menu;
    const auto keyEvent = [&](SDL_Keycode code, bool down, bool repeat = false, Uint16 modifiers = 0) {
        SDL_Event event{};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code; event.key.keysym.mod = modifiers; event.key.repeat = repeat;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event));
        f.application.processEvents(menu);
    };
    const auto textEvent = [&](char value) {
        SDL_Event event{};
        event.type = SDL_TEXTINPUT; event.text.text[0] = value;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event));
        f.application.processEvents(menu);
    };
    const auto paste = [&](const std::string &value) {
        D6R_REQUIRE(SDL_SetClipboardText(value.c_str()) == 0);
        keyEvent(SDLK_v, true, false, KMOD_CTRL); keyEvent(SDLK_v, false);
        D6R_REQUIRE(SDL_SetClipboardText("") == 0);
    };
    f.key(SDLK_RETURN);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host && menu.focus == 0);
    // Reject the composition at the existing runtime boundary to inspect the
    // menu's real Start handoff without starting a listener or a child process.
    menu.hostSetup.mode = "invalid-test-mode";
    menu.availablePersons = {"Ada"};
    const auto start = [&](std::string_view expected) {
        std::string reason;
        D6R_REQUIRE(menu.setupValid(reason) && reason.empty());
        menu.hostSetup.localPlayerNames.clear();
        menu.focus = menu.setupFields() + static_cast<int>(menu.availablePersons.size() + menu.localPlayers.size() * 2);
        f.key(SDLK_RETURN);
        D6R_REQUIRE(menu.runtime.snapshot().journey == Journey::Inactive && menu.focus == 0);
        D6R_REQUIRE_EQ(std::string("Ada"), menu.hostSetup.localPlayerNames.at(0));
        D6R_REQUIRE_EQ(!expected.empty(), bool(menu.hostSetup.password));
        auto setup = menu.hostSetup; setup.mode = "Deathmatch";
        const auto decoded = Network::HostComposition::deserialize(Network::HostComposition::serializeSetup(setup));
        D6R_REQUIRE(decoded && decoded->setup);
        const auto handedOff = decoded->setup->password;
        D6R_REQUIRE_EQ(!expected.empty(), handedOff && handedOff->required());
        D6R_REQUIRE_EQ(std::string(expected), handedOff ? std::string(handedOff->value()) : std::string());
    };
    f.draw(); D6R_REQUIRE(f.text("Configure") && !f.text("_") && !f.text("Password optional"));
    start("");
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(1, menu.focus);
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(2, menu.focus);
    D6R_REQUIRE(!menu.editingEndpoint(menu.runtime.snapshot()));
    menu.textInputEvent(TextInputEvent("ignored")); paste("also ignored"); f.key(SDLK_BACKSPACE);
    D6R_REQUIRE(menu.password.empty() && menu.passwordFeedback.empty());
    f.key(SDLK_TAB); f.draw(); D6R_REQUIRE(f.text("> Ada • Selected")); // No hidden Remove stop.
    menu.keyEvent(KeyPressEvent(SDLK_TAB, SysEvent::ButtonState::PRESSED, KMOD_SHIFT));
    D6R_REQUIRE_EQ(2, menu.focus);
    const auto &k2 = f.service.getControlsManager().get(1);
    menu.localPlayers.front().controls = &k2;
    menu.localPlayers.front().controlDescription = k2.getDescription();
    for (const auto &[activation, character]: {std::pair{SDLK_SPACE, ' '}, std::pair{SDLK_q, 'q'}}) {
        keyEvent(activation, true); textEvent(character);
        menu.update(0); // A mapped keyboard Confirm opens the editor from the input poll.
        D6R_REQUIRE(menu.editingEndpoint(menu.runtime.snapshot()) && menu.password.empty());
        f.draw(); D6R_REQUIRE(f.text("_") && !f.text("Configure"));
        for (int repeat = 0; repeat < 3; ++repeat) {
            keyEvent(SDLK_b, true); textEvent('b'); keyEvent(SDLK_b, false);
            D6R_REQUIRE_EQ(std::string("b"), menu.password); // Other keys still type while activation is held.
            keyEvent(SDLK_BACKSPACE, true); keyEvent(SDLK_BACKSPACE, false);
            keyEvent(activation, true, true); textEvent(character); menu.update(0);
            D6R_REQUIRE(menu.password.empty());
        }
        keyEvent(activation, false); menu.update(0);
        start("");
        menu.focus = 2;
        keyEvent(activation, true); textEvent(character); menu.update(0);
        keyEvent(activation, false); menu.update(0);
        const std::string typed(1, character);
        D6R_REQUIRE_EQ(typed, menu.password);
        paste(u8" Exact é ");
        start(typed + u8" Exact é ");
        menu.focus = 3; f.key(SDLK_RETURN); D6R_REQUIRE_EQ(2, menu.focus);
    }
    f.key(SDLK_RETURN);
    start("");

    menu.focus = 2; menu.textInputEvent(TextInputEvent(u8"së"));
    f.key(SDLK_BACKSPACE); D6R_REQUIRE_EQ(std::string("s"), menu.password);
    menu.enterText(std::string(126, 'x')); menu.textInputEvent(TextInputEvent(u8"ë"));
    D6R_REQUIRE_EQ(std::size_t(127), menu.password.size());
    D6R_REQUIRE(!menu.passwordFeedback.empty());
    const std::string feedback = menu.passwordFeedback;
    f.draw(); D6R_REQUIRE(f.text(feedback) && !f.text(menu.password));
    f.key(SDLK_TAB); D6R_REQUIRE_EQ(3, menu.focus);
    f.draw(); D6R_REQUIRE(f.frame(704,428,108,28,2));
    f.key(SDLK_TAB); f.draw(); D6R_REQUIRE(f.text("> Ada • Selected"));
    f.key(SDLK_UP);
    menu.textInputEvent(TextInputEvent("ignored")); paste("also ignored");
    D6R_REQUIRE_EQ(std::size_t(127), menu.password.size());
    f.key(SDLK_RETURN);
    D6R_REQUIRE_EQ(2, menu.focus);
    D6R_REQUIRE(menu.password.empty() && menu.passwordFeedback.empty() && !menu.hostSetup.password);
    f.draw(); D6R_REQUIRE(f.text("Configure") && !f.text(feedback));
    start("");

    for (int i = 0; i < 2; ++i) controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    D6R_REQUIRE_EQ(2, menu.focus);
    controller.pulse(SDL_CONTROLLER_BUTTON_A);
    D6R_REQUIRE(menu.editingPassword() && menu.password.empty());
    paste("  "); start("  ");
    menu.focus = 2; f.key(SDLK_BACKSPACE); f.key(SDLK_BACKSPACE);
    D6R_REQUIRE(menu.editingPassword() && menu.password.empty() && !menu.hostSetup.password);
    start("");
    menu.focus = 2; paste(u8" Exact-Case é ");
    start(u8" Exact-Case é ");

    // Exercise the real menu transitions with a lifecycle fixture, not a
    // live startup. Cancel completes through the existing observer callback.
    menu.runtime.current.host = true; menu.runtime.current.journey = Journey::Starting;
    f.key(SDLK_ESCAPE);
    D6R_REQUIRE(menu.runtime.snapshot().journey == Journey::Cancelling);
    Client::HostServiceSnapshot stopped{};
    stopped.state = Client::HostServiceState::NoService;
    menu.runtime.observeHostLifecycle(stopped);
    menu.update(0);
    D6R_REQUIRE(menu.runtime.snapshot().journey == Journey::Inactive && menu.hostPasswordEditorOpen);
    menu.runtime.current.host = true; menu.runtime.current.journey = Journey::Failure;
    menu.runtime.current.retryAllowed = false;
    menu.focus = 0; f.draw(); f.key(SDLK_RETURN); // Edit setup.
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Host && menu.focus == 0);
    D6R_REQUIRE(menu.hostPasswordEditorOpen && menu.password == u8" Exact-Case é ");
    for (int i = 0; i < 3; ++i) controller.pulse(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    D6R_REQUIRE_EQ(3, menu.focus);
    controller.pulse(SDL_CONTROLLER_BUTTON_A);
    D6R_REQUIRE_EQ(2, menu.focus);
    D6R_REQUIRE(menu.password.empty() && !menu.hostSetup.password && !menu.hostPasswordEditorOpen);
    D6R_REQUIRE_EQ(std::string("26660"), menu.port);
    D6R_REQUIRE_EQ(std::size_t(1), menu.localPlayers.size());
    D6R_REQUIRE(menu.listening.all);
    start("");
}

D6R_TEST_CASE("NET-DIR browser selection blocks stale full closed and removed sessions") {
    char name[] = "duel6r-browser-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    NetworkMenu menu(*application.service, application.gameResources, {}, [] {});
    Client::DirectoryListing row;
    row.id = std::string(32, 'a'); row.sessionId = std::string(32, 'b');
    row.endpoint = {"127.0.0.1", 25000}; row.mode = "predator"; row.phase = "first-round";
    row.players = 2; row.capacity = 15; row.passwordRequired = true;
    row.expiresAt = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count() + 60000;
    menu.browser.page = {true, {row}, {}};
    menu.browser.received = std::chrono::steady_clock::now();
    menu.setupScreen = NetworkMenu::SetupScreen::Browser; menu.selectedListing = row.id;
    menu.browser.page.available = false; menu.joinSelected();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    menu.browser.page.available = true; menu.browser.page.listings[0].players = 15; menu.joinSelected();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    menu.browser.page.listings[0] = row; menu.browser.page.listings[0].phase = "closed"; menu.joinSelected();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    menu.browser.page.listings[0] = row; menu.joinSelected();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join);
    D6R_REQUIRE_EQ(2, menu.focus);
    D6R_REQUIRE(menu.browserSelection && menu.browserSelection->id == row.id);
    menu.focus = 0; menu.textInputEvent(TextInputEvent("1"));
    D6R_REQUIRE(menu.browserSelection && menu.joinFromBrowser && menu.boundSelection());
    D6R_REQUIRE_EQ(row.endpoint.host, menu.address); // Only explicit browser -> Direct can unbind.
    menu.back(); D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    menu.browser.page.listings.clear(); menu.joinSelected();
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Browser);
    D6R_REQUIRE_EQ(row.id, menu.selectedListing);
}

D6R_TEST_CASE("NET-DIR NET-PASS setup rosters retain scrolling and pointer removal below endpoint rows") {
    char name[] = "duel6r-setup-roster-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    NetworkMenu menu(*application.service, application.gameResources, {}, [] {});
    menu.setupScreen = NetworkMenu::SetupScreen::Host;
    for (int index = 0; index < 15; ++index) {
        const auto name = "Player " + std::to_string(index);
        menu.availablePersons.push_back(name); menu.localPlayers.push_back(player(name));
    }
    menu.focus = 3 + 15 + 14 * 2;
    menu.syncSetupScroll(); D6R_REQUIRE_EQ(5, menu.setupPlayersScroll);
    menu.focus = 3 + 14;
    menu.syncSetupScroll(); D6R_REQUIRE_EQ(5, menu.setupPersonsScroll);
    const auto &screen = application.service->getVideo().getScreen();
    const float scale = std::min(1.35f, std::min(float(screen.getClientWidth()) / 850, float(screen.getClientHeight()) / 700));
    const int tx = (screen.getClientWidth() - int(850 * scale)) / 2;
    const int ty = (screen.getClientHeight() - int(700 * scale)) / 2;
    menu.mouseWheelEvent(MouseWheelEvent(tx + int(200 * scale), ty + int(180 * scale), 0, 3));
    D6R_REQUIRE_EQ(2, menu.setupPersonsScroll);
    D6R_REQUIRE_EQ(std::size_t(15), menu.localPlayers.size());
    menu.mouseButtonEvent(MouseButtonEvent(tx + int(760 * scale), ty + int(170 * scale),
        SysEvent::MouseButton::LEFT, SysEvent::ButtonState::PRESSED, false));
    D6R_REQUIRE_EQ(std::size_t(14), menu.localPlayers.size());
    D6R_REQUIRE_EQ(std::size_t(15), menu.availablePersons.size());
    D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
}

D6R_TEST_CASE("PR83 capture flat bundle menu Host Join Retry and effective level plans start real matches") {
    using namespace std::chrono_literals;
    D6R_REQUIRE(!std::filesystem::exists("resources"));
    D6R_REQUIRE(std::filesystem::is_regular_file("duel6r"));
    char name[] = "duel6r-flat-menu-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto k1 = PlayerControls::keyboardControls("K1", application.input,
            SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    auto k2 = PlayerControls::keyboardControls("K2", application.input,
            SDLK_a, SDLK_d, SDLK_w, SDLK_s, SDLK_q, SDLK_1, SDLK_2);
    NetworkMenu host(*application.service, application.gameResources, {}, [] {});
    NetworkMenu guest(*application.service, application.gameResources, {}, [] {});
    const auto enter = [&](NetworkMenu &menu) {
        SDL_Event event{};
        event.type = SDL_KEYDOWN; event.key.type = event.type; event.key.keysym.sym = SDLK_RETURN;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event)); application.processEvents(menu);
        event.type = SDL_KEYUP; event.key.type = event.type;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event)); application.processEvents(menu);
    };
    const auto pump = [&](auto predicate, std::chrono::milliseconds timeout = 5s) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        do {
            host.update(0); guest.update(0);
            if (predicate()) return true;
            std::this_thread::sleep_for(2ms);
        } while (std::chrono::steady_clock::now() < deadline);
        return predicate();
    };
    const auto prepare = [&](NetworkMenu &menu, bool isHost, std::uint16_t port) {
        menu.runtime.reset();
        menu.setupScreen = isHost ? NetworkMenu::SetupScreen::Host : NetworkMenu::SetupScreen::Join;
        menu.listening = {}; menu.listening.available = std::vector<std::string>{"127.0.0.1"};
        menu.listening.setAll(false); menu.address = "127.0.0.1"; menu.port = std::to_string(port);
        menu.localPlayers = {{isHost ? "Host" : "Guest", isHost ? k1.get() : k2.get(), isHost ? "K1" : "K2"}};
        menu.availablePersons = {menu.localPlayers[0].name};
        menu.availableLevels = {"levels/duel_01.json", "levels/duel_02.json"};
        menu.hostSetup = {};
        // MENU-01's normal network handoff retains a fixed-map preference even
        // when Random is effective. The service must normalize that preference.
        menu.hostSetup.levelPlan = "Random level";
        menu.hostSetup.fixedLevel = menu.availableLevels.front();
        menu.lastJourney = Client::NetworkJourney::Inactive;
        menu.confirmation = NetworkMenu::Confirmation::None;
        menu.update(0);
        menu.focus = menu.setupFields() + 3; // Fields, one person, one control/remove pair, then Start/Connect.
    };
    for (unsigned transitions = 0; transitions < 4; ++transitions) {
        const auto port = unusedLoopbackPort();
        prepare(host, true, port); prepare(guest, false, port);
        if (transitions == 0) {
            enter(guest); // Real failed Connect, then Retry after the host exists.
            D6R_REQUIRE(pump([&] { return guest.runtime.snapshot().journey == Client::NetworkJourney::Failure
                                               && guest.runtime.snapshot().retryAllowed; }));
            D6R_REQUIRE_EQ(std::string("Host unreachable."), guest.runtime.snapshot().failure);
            const int descriptor = ::socket(AF_INET, SOCK_STREAM, 0);
            D6R_REQUIRE(descriptor >= 0);
            struct Close { int descriptor; ~Close() { if (descriptor >= 0) ::close(descriptor); } } close{descriptor};
            sockaddr_in address{}; address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK); address.sin_port = htons(port);
            D6R_REQUIRE_EQ(0, ::bind(descriptor, reinterpret_cast<sockaddr *>(&address), sizeof(address)));
            D6R_REQUIRE_EQ(0, ::listen(descriptor, 1));
            enter(host); // Real port collision and completed cleanup, not a fabricated Failure snapshot.
            D6R_REQUIRE(pump([&] { return host.runtime.snapshot().journey == Client::NetworkJourney::Failure
                                               && host.runtime.snapshot().retryAllowed; }));
            D6R_REQUIRE_EQ(std::string("The selected port is unavailable. Choose another port and try again."),
                           host.runtime.snapshot().failure);
            ::close(descriptor); close.descriptor = -1;
            host.focus = 0; host.render(); enter(host);
        } else enter(host);
        D6R_REQUIRE(pump([&] { return host.runtime.snapshot().journey == Client::NetworkJourney::Lobby; }, 10s));
        if (transitions == 0) {
            guest.focus = 0; guest.render(); // Retry the visible failure, not a new setup.
        }
        enter(guest);
        D6R_REQUIRE(pump([&] { return guest.runtime.snapshot().journey == Client::NetworkJourney::Lobby; }, 10s));
        const auto ready = [&] {
            host.focus = guest.focus = 2; enter(host); enter(guest);
            D6R_REQUIRE(pump([&] { return everyParticipantReady(host.runtime.snapshot(), true)
                                               && everyParticipantReady(guest.runtime.snapshot(), true); }));
        };
        D6R_REQUIRE(host.runtime.snapshot().canonical->settings.fixedLevel.empty());
        D6R_REQUIRE(guest.runtime.snapshot().canonical->settings.fixedLevel.empty());
        D6R_REQUIRE_EQ(std::string("Random level"), guest.runtime.snapshot().canonical->settings.levelPlan);
        std::string expected = "Random level";
        for (unsigned step = 0; step < transitions; ++step) {
            ready();
            host.focus = 6; enter(host); // UI Level plan: Random -> Fixed -> Shuffle -> Random.
            expected = expected == "Random level" ? "Fixed level"
                       : expected == "Fixed level" ? "Shuffle all levels" : "Random level";
            D6R_REQUIRE(pump([&] {
                for (auto *menu : {&host, &guest}) {
                    const auto snap = menu->runtime.snapshot();
                    if (!snap.canonical || snap.canonical->settings.levelPlan != expected
                        || snap.canonical->settings.fixedLevel != (expected == "Fixed level" ? "levels/duel_01.json" : "")
                        || !everyParticipantReady(snap, false)) return false;
                }
                return true;
            }));
        }
        ready();
        const auto oldRounds = host.runtime.snapshot().canonical->settings.roundLimit;
        host.focus = 8; enter(host); // An unrelated edit must still work after normalization.
        D6R_REQUIRE(pump([&] { return guest.runtime.snapshot().canonical->settings.roundLimit == oldRounds + 1
                                           && everyParticipantReady(guest.runtime.snapshot(), false); }));
        ready();
        host.focus = 14; enter(host); // Start with two connected/ready participants.
        D6R_REQUIRE(pump([&] {
            for (auto *menu : {&host, &guest}) {
                const auto snap = menu->runtime.snapshot();
                if (snap.journey != Client::NetworkJourney::Match || !snap.canonical || !snap.canonical->round
                    || snap.canonical->settings.levelPlan != expected
                    || snap.canonical->settings.fixedLevel != (expected == "Fixed level" ? "levels/duel_01.json" : "")
                    || std::find(snap.canonical->settings.levels.begin(), snap.canonical->settings.levels.end(),
                                 snap.canonical->round->level) == snap.canonical->settings.levels.end()) return false;
            }
            return true;
        }, 10s));
        D6R_REQUIRE_EQ(host.runtime.snapshot().canonical->round->level, guest.runtime.snapshot().canonical->round->level);
        if (expected == "Fixed level")
            D6R_REQUIRE_EQ(std::string("levels/duel_01.json"), guest.runtime.snapshot().canonical->round->level);
        host.runtime.endSession();
        D6R_REQUIRE(pump([&] { return host.runtime.snapshot().journey == Client::NetworkJourney::Inactive
                                           && guest.runtime.snapshot().journey == Client::NetworkJourney::HostEnded; }));
    }
}

D6R_TEST_CASE("PR83 capture Application K2 endpoint text holds do not invoke Back and mapped controls recover") {
    char name[] = "duel6r-endpoint-input-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    NetworkMenu menu(*application.service, application.gameResources, {}, [] {});
    auto k2 = PlayerControls::keyboardControls("K2: WSAD", application.input,
            SDLK_a, SDLK_d, SDLK_w, SDLK_s, SDLK_q, SDLK_1, SDLK_2);
    menu.localPlayers = {{"Alice", k2.get(), "K2: WSAD"}};
    menu.availablePersons = {"Alice", "Bob"};
    menu.resolveAppearance = [](const auto &) { return PlayerAppearance{}; };
    const auto key = [&](SDL_Keycode code, bool down, bool repeat = false) {
        SDL_Event event{}; event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.type = event.type; event.key.keysym.sym = code; event.key.repeat = repeat;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event)); application.processEvents(menu);
    };
    const auto text = [&](char value) {
        SDL_Event event{}; event.type = SDL_TEXTINPUT; event.text.text[0] = value; event.text.text[1] = 0;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event)); application.processEvents(menu);
    };
    for (const auto screen : {NetworkMenu::SetupScreen::Host, NetworkMenu::SetupScreen::Join}) {
        menu.setupScreen = screen; menu.runtime.current = {}; menu.lastJourney = Client::NetworkJourney::Inactive;
        menu.focus = screen == NetworkMenu::SetupScreen::Host ? 0 : 1;
        menu.port.clear(); menu.update(0);
        for (const char value : std::string("31113")) {
            key(value, true); text(value);
            for (unsigned frame = 0; frame < 8; ++frame) menu.update(1.0f / 60.0f);
            key(value, true, true); menu.update(0);
            D6R_REQUIRE(menu.setupScreen == screen);
            D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
            D6R_REQUIRE_EQ(screen == NetworkMenu::SetupScreen::Host ? 0 : 1, menu.focus);
            key(value, false); menu.update(0);
        }
        D6R_REQUIRE_EQ(std::string("31113"), menu.port);
        // Holding Back's physical key while Tab moves focus must not acquire
        // navigation meaning on the next poll. Only a fresh press may act.
        key(SDLK_1, true); key(SDLK_TAB, true); key(SDLK_TAB, false); menu.update(0);
        for (unsigned frame = 0; frame < 8; ++frame) menu.update(0);
        D6R_REQUIRE(menu.setupScreen == screen);
        key(SDLK_1, false); menu.update(0);
        if (screen == NetworkMenu::SetupScreen::Host) {
            key(SDLK_TAB, true); key(SDLK_TAB, false); menu.update(0);
        }
        key(SDLK_TAB, true); key(SDLK_TAB, false); menu.update(0); // Leave the Password control.
        key(SDLK_1, true); menu.update(0);
        D6R_REQUIRE(menu.isClosed());
        key(SDLK_1, false); menu.update(0);
    }
    menu.setupScreen = NetworkMenu::SetupScreen::Join; menu.focus = 0; menu.address.clear(); menu.update(0);
    for (char value : std::string("wsq1.example")) {
        key(value, true); text(value); menu.update(0);
        key(value, false); menu.update(0);
    }
    D6R_REQUIRE_EQ(std::string("wsq1.example"), menu.address);
    D6R_REQUIRE_EQ(0, menu.focus);
    D6R_REQUIRE(menu.setupScreen == NetworkMenu::SetupScreen::Join);
    menu.runtime.current.journey = Client::NetworkJourney::Match;
    menu.runtime.current.canonical = canonical(91, Network::Replication::Phase::ActiveRound);
    menu.runtime.players = menu.localPlayers; menu.runtime.sampledActions.resize(1); menu.update(0);
    key(SDLK_q, true); key(SDLK_1, true); menu.update(0);
    D6R_REQUIRE_EQ(Network::Input::Shoot | Network::Input::PickOrSwapWeapon, menu.runtime.sampledActions[0]);
    D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::None);
    key(SDLK_q, false); key(SDLK_1, false); menu.update(0);
    D6R_REQUIRE_EQ(0u, menu.runtime.sampledActions[0]);
}

D6R_TEST_CASE("PR83 latest Application mapped keyboard independent controller and retained last-owned-slot focus") {
    char name[] = "duel6r-pr83-mapped-controls-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot;
        std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recording = std::make_unique<Test::RecordingRenderer>();
    auto &recorder = *recording;
    video.renderer = std::move(recording);
    Font font(recorder);
    font.load("data/font.ttf", application.console);
    auto &original = *application.service;
    AppService service(font, original.getConsole(), original.getTextureManager(), video,
            original.getInput(), original.getControlsManager(), original.getSound(), original.getScriptManager());
    NetworkMenu menu(service, application.gameResources, {}, [] {});
    auto k1 = PlayerControls::keyboardControls("K1: Arrows", application.input,
            SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    auto k2 = PlayerControls::keyboardControls("K2: WSAD", application.input,
            SDLK_a, SDLK_d, SDLK_w, SDLK_s, SDLK_q, SDLK_1, SDLK_2);
    menu.availablePersons = {"Alice", "Bob", "Charlie"};
    menu.resolveAppearance = [](const auto &) { return PlayerAppearance{}; };
    menu.localPlayers = {{"Alice", k2.get(), "K2: WSAD"}};
    menu.runtime.players = menu.localPlayers;
    menu.runtime.sampledActions.resize(1);
    menu.runtime.current.journey = Client::NetworkJourney::Lobby;
    menu.runtime.current.localParticipantId = 2;
    menu.runtime.current.canonical = canonical(91, Network::Replication::Phase::Lobby);
    menu.update(0); // Observe the stable lobby before supplying UI edges.
    const auto event = [&](SDL_Keycode code, bool down, bool repeat = false) {
        SDL_Event value{};
        value.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        value.key.type = value.type; value.key.keysym.sym = code; value.key.repeat = repeat;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&value));
        application.processEvents(menu);
    };
    const auto pulse = [&](SDL_Keycode code) {
        event(code, true); menu.update(0);
        event(code, false); menu.update(0);
    };
    // K2 navigation was previously erased by the broad keyboard-handled latch.
    pulse(SDLK_s); D6R_REQUIRE_EQ(1, menu.focus);
    pulse(SDLK_w); D6R_REQUIRE_EQ(0, menu.focus);
    event(SDLK_q, true); menu.update(0);
    D6R_REQUIRE_EQ(std::string("Bob"), menu.localPlayers[0].name);
    event(SDLK_q, true, true); menu.update(0);
    D6R_REQUIRE_EQ(std::string("Bob"), menu.localPlayers[0].name);
    event(SDLK_q, false); menu.update(0);
    pulse(SDLK_1); D6R_REQUIRE_EQ(3, menu.focus); // Leave action, not a session departure.
    D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::None);
    menu.localPlayers[0].controls = k1.get();
    menu.runtime.rebindLocalPlayers(menu.localPlayers);
    menu.focus = 0;
    pulse(SDLK_RCTRL);
    D6R_REQUIRE_EQ(std::string("Charlie"), menu.localPlayers[0].name);
    pulse(SDLK_RSHIFT); D6R_REQUIRE_EQ(3, menu.focus);
    menu.focus = 0;
    pulse(SDLK_DOWN); D6R_REQUIRE_EQ(1, menu.focus); // Direct and mapped handling must not double step.
    pulse(SDLK_UP); D6R_REQUIRE_EQ(0, menu.focus);

    SDL_VirtualJoystickDesc descriptor{};
    descriptor.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    descriptor.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    descriptor.naxes = SDL_CONTROLLER_AXIS_MAX;
    descriptor.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
    descriptor.name = "PR83 independent controller";
    const int device = SDL_JoystickAttachVirtualEx(&descriptor);
    D6R_REQUIRE(device >= 0);
    SDL_Joystick *joystick = SDL_JoystickOpen(device);
    struct Detach {
        SDL_Joystick *joystick; int device;
        ~Detach() { if (joystick) SDL_JoystickClose(joystick); SDL_JoystickDetachVirtual(device); }
    } detach{joystick, device};
    D6R_REQUIRE(joystick != nullptr);
    application.processEvents(menu);
    menu.update(0);
    D6R_REQUIRE(!application.input.getJoys().empty());
    const auto button = [&](SDL_GameControllerButton value, bool down) {
        D6R_REQUIRE_EQ(0, SDL_JoystickSetVirtualButton(joystick, value, down));
        SDL_JoystickUpdate();
        application.processEvents(menu);
    };
    menu.focus = 0;
    event(SDLK_z, true); // Unrelated keyboard input must not mask a controller edge.
    button(SDL_CONTROLLER_BUTTON_DPAD_DOWN, true); menu.update(0);
    D6R_REQUIRE_EQ(1, menu.focus);
    event(SDLK_z, false); button(SDL_CONTROLLER_BUTTON_DPAD_DOWN, false); menu.update(0);
    menu.focus = 0;
    event(SDLK_RETURN, true); // Keyboard activates Person; independent controller moves focus.
    button(SDL_CONTROLLER_BUTTON_DPAD_DOWN, true); menu.update(0);
    D6R_REQUIRE_EQ(std::string("Alice"), menu.localPlayers[0].name);
    D6R_REQUIRE_EQ(1, menu.focus);
    event(SDLK_RETURN, false); button(SDL_CONTROLLER_BUTTON_DPAD_DOWN, false); menu.update(0);
    menu.focus = 0;
    event(SDLK_z, true); button(SDL_CONTROLLER_BUTTON_A, true); menu.update(0);
    D6R_REQUIRE_EQ(std::string("Bob"), menu.localPlayers[0].name);
    event(SDLK_z, false); button(SDL_CONTROLLER_BUTTON_A, false); menu.update(0);

    // A retained-result UI fixture keeps fourteen admitted local slots. Check
    // rendered labels and focus rectangles, not just the internal focus index.
    menu.localPlayers.clear();
    for (unsigned index = 0; index < 14; ++index)
        menu.localPlayers.push_back({"Owned " + std::to_string(index + 1), k2.get(), "K2: WSAD"});
    menu.runtime.players = menu.localPlayers;
    menu.runtime.sampledActions.resize(14);
    auto &state = *menu.runtime.current.canonical;
    state.result.available = true; state.result.state = "Completed";
    state.participants = {{2, false, Network::Replication::ConnectionState::Connected, false, {}}};
    state.players.clear();
    for (unsigned index = 0; index < 14; ++index) {
        Network::Replication::PlayerState slot;
        slot.playerId = index + 101; slot.ownerParticipantId = 2;
        slot.rosterPosition = index; slot.displayName = menu.localPlayers[index].name;
        state.players.push_back(slot); state.participants[0].ownedPlayerIds.push_back(slot.playerId);
    }
    const auto visibleTexts = [&] {
        std::vector<std::string> result;
        for (const auto &draw : recorder.draws) {
            const auto found = std::find_if(font.fontCache.entryList.begin(), font.fontCache.entryList.end(),
                    [&](const auto &entry) { return entry.texture == draw.material.getTexture(); });
            if (found != font.fontCache.entryList.end()) result.push_back(found->text);
        }
        return result;
    };
    for (const bool host : {false, true}) {
        menu.runtime.current.host = host;
        menu.focus = 0;
        for (unsigned index = 0; index < 27; ++index) pulse(SDLK_s);
        D6R_REQUIRE_EQ(27, menu.focus); // Control of the last owned slot.
        pulse(SDLK_w); D6R_REQUIRE_EQ(26, menu.focus);
        recorder.draws.clear(); recorder.frames.clear();
        menu.drawLobby(menu.runtime.snapshot());
        const auto personTexts = visibleTexts();
        D6R_REQUIRE(std::find(personTexts.begin(), personTexts.end(), "Person: Owned 14") != personTexts.end());
        const auto selectedPerson = std::find_if(recorder.frames.begin(), recorder.frames.end(),
                [](const auto &frame) { return frame.width == 2 && frame.size.y < 40; });
        D6R_REQUIRE(selectedPerson != recorder.frames.end());
        const auto personX = selectedPerson->position.x;
        pulse(SDLK_s); D6R_REQUIRE_EQ(27, menu.focus);
        recorder.draws.clear(); recorder.frames.clear();
        menu.drawLobby(menu.runtime.snapshot());
        const auto controlTexts = visibleTexts();
        D6R_REQUIRE(std::find(controlTexts.begin(), controlTexts.end(), "Person: Owned 14") != controlTexts.end());
        D6R_REQUIRE(std::find(controlTexts.begin(), controlTexts.end(), "Control: K2: WSAD") != controlTexts.end());
        const auto selectedControl = std::find_if(recorder.frames.begin(), recorder.frames.end(),
                [](const auto &frame) { return frame.width == 2 && frame.size.y < 40; });
        D6R_REQUIRE(selectedControl != recorder.frames.end());
        D6R_REQUIRE(selectedControl->position.x > personX);
    }
}

D6R_TEST_CASE("PR83 Application Return repeat Tab and modal input isolation for host and guest") {
    char name[] = "duel6r-pr83-input-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    NetworkMenu menu(*application.service, application.gameResources, {}, [] {});
    auto controls = PlayerControls::keyboardControls("QA K1", application.input,
            SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    menu.localPlayers = {{"QA", controls.get(), "QA K1"}};
    menu.runtime.players = menu.localPlayers;
    menu.runtime.sampledActions.resize(1);
    // Use SDL's queue and Application's production dispatcher, not a fabricated
    // context key-up: Application intentionally dispatches only pressed keys.
    const auto key = [&](SDL_Keycode code, bool pressed, bool repeat = false) {
        SDL_Event event{};
        event.type = pressed ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.type = event.type;
        event.key.keysym.sym = code;
        event.key.repeat = repeat;
        D6R_REQUIRE_EQ(1, SDL_PushEvent(&event));
        application.processEvents(menu);
    };
    for (const bool host : {false, true}) {
        menu.runtime.current = {};
        menu.runtime.current.host = host;
        menu.runtime.current.publicSession = host;
        menu.runtime.current.localParticipantId = host ? 1 : 2;
        menu.runtime.current.journey = Client::NetworkJourney::Match;
        menu.runtime.current.canonical = canonical(91, Network::Replication::Phase::ActiveRound);
        menu.confirmation = NetworkMenu::Confirmation::None;
        menu.scoreOverlay = false;
        menu.update(0); // Observe entry before dispatching active-match events.
        key(SDLK_RETURN, true);
        D6R_REQUIRE(controls->getStatus().isPressed());
        for (int repeat = 0; repeat < 4; ++repeat) key(SDLK_RETURN, true, true);
        D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::None);
        D6R_REQUIRE(!menu.runtime.pendingHostEnd);
        D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
        key(SDLK_RETURN, false);
        D6R_REQUIRE(!controls->getStatus().isPressed());
        for (const bool expected : {true, false, true}) {
            key(SDLK_TAB, true);
            D6R_REQUIRE_EQ(expected, menu.scoreOverlay);
            key(SDLK_TAB, true, true);
            D6R_REQUIRE_EQ(expected, menu.scoreOverlay);
            key(SDLK_TAB, false);
            D6R_REQUIRE_EQ(expected, menu.scoreOverlay);
        }
        // A held fire/status key must not gain destructive meaning when Escape
        // explicitly opens a dialog. Releasing all confirms arms a fresh action.
        key(SDLK_RCTRL, true);
        key(SDLK_RETURN, true);
        key(SDLK_ESCAPE, true);
        key(SDLK_ESCAPE, false);
        menu.update(0);
        D6R_REQUIRE(menu.confirmation != NetworkMenu::Confirmation::None);
        D6R_REQUIRE(!menu.confirmationInputArmed);
        D6R_REQUIRE_EQ(0u, menu.runtime.sampledActions[0]);
        key(SDLK_RETURN, true, true);
        D6R_REQUIRE(menu.confirmation != NetworkMenu::Confirmation::None);
        key(SDLK_RETURN, false);
        key(SDLK_RCTRL, false);
        menu.update(0);
        D6R_REQUIRE(menu.confirmationInputArmed);
        key(SDLK_ESCAPE, true);
        key(SDLK_ESCAPE, false);
        D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::None);
        D6R_REQUIRE(menu.runtime.pendingGuestCommands.empty());
        key(SDLK_ESCAPE, true);
        key(SDLK_ESCAPE, false);
        menu.update(0);
        D6R_REQUIRE(menu.confirmationInputArmed);
        key(SDLK_RETURN, true);
        key(SDLK_RETURN, false);
        D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::None);
        D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Cancelling);
        if (!host) {
            D6R_REQUIRE_EQ(1u, menu.runtime.pendingGuestCommands.size());
            const auto leave = Network::Lifecycle::deserializeParticipantAction(menu.runtime.pendingGuestCommands.front());
            D6R_REQUIRE(leave && leave->kind == Network::Lifecycle::ParticipantActionKind::Leave);
        }
        menu.runtime.pendingGuestCommands.clear();
        menu.departure = NetworkMenu::Confirmation::None; // Next independent role fixture.
    }
}

D6R_TEST_CASE("NET-HOST-IF real wildcard and multibind hosts share admission and rollback occupied subset") {
    using namespace std::chrono_literals;
    const auto available = Network::Trust::localListenerAddresses();
    D6R_REQUIRE(available && !available->empty());
    Network::HostComposition::Setup setup;
    setup.localPlayerNames = {"Host"}; setup.fixedLevel = "levels/duel_01.json";
    Client::NetworkSessionRuntime host, guest, second;
    const auto port = unusedLoopbackPort();
    const Network::Endpoint loopback{"127.0.0.1", port};
    D6R_REQUIRE(host.startHost({"0.0.0.0", port}, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {player("Host")}));
    D6R_REQUIRE(pumpRuntimes(host, guest, second, 10s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
    D6R_REQUIRE(guest.join(loopback, D6R_TEST_RESOURCE_DIR, {player("Guest")}));
    D6R_REQUIRE(pumpRuntimes(host, guest, second, 10s, [&] { return guest.snapshot().journey == Client::NetworkJourney::Lobby; }));
    host.endSession();
    D6R_REQUIRE(pumpRuntimes(host, guest, second, 5s, [&] { return host.snapshot().journey == Client::NetworkJourney::Inactive; }));
    host.reset(); guest.reset();
    D6R_REQUIRE(!host.startHost(loopback, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {player("Host")}, {"192.0.2.1"}));
    D6R_REQUIRE(host.snapshot().journey == Client::NetworkJourney::Inactive && !host.supervisor);
    if (available->size() < 2) {
        std::cout << "[INFO] Actual assigned multi-address process coverage requires a second eligible address; wildcard and stale-start checks completed.\n";
        return;
    }
    const Network::Endpoint other{(*available)[1], port};
    D6R_REQUIRE(host.startHost(loopback, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {player("Host")}, {other.host}));
    D6R_REQUIRE(pumpRuntimes(host, guest, second, 10s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
    D6R_REQUIRE(guest.join(loopback, D6R_TEST_RESOURCE_DIR, {player("Guest")}));
    D6R_REQUIRE(second.join(other, D6R_TEST_RESOURCE_DIR, {player("Other")}));
    D6R_REQUIRE(pumpRuntimes(host, guest, second, 10s, [&] {
        return guest.snapshot().journey == Client::NetworkJourney::Lobby
                && second.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    D6R_REQUIRE_EQ(host.snapshot().canonical->sessionId, guest.snapshot().canonical->sessionId);
    D6R_REQUIRE_EQ(host.snapshot().canonical->sessionId, second.snapshot().canonical->sessionId);
    host.endSession();
    D6R_REQUIRE(pumpRuntimes(host, guest, second, 5s, [&] { return host.snapshot().journey == Client::NetworkJourney::Inactive; }));
    host.reset(); guest.reset(); second.reset();
    Network::TcpListener occupied;
    D6R_REQUIRE(occupied.start(other) && occupied.waitForReady(2s));
    D6R_REQUIRE(host.startHost(loopback, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {player("Host")}, {other.host}));
    D6R_REQUIRE(pumpRuntimes(host, guest, second, 10s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Failure
                && host.supervisor->snapshot().cleanupComplete;
    }));
    D6R_REQUIRE_EQ(std::string("The selected port is unavailable. Choose another port and try again."), host.snapshot().failure);
    Client::HostServiceStartConfig retained;
    D6R_REQUIRE(host.supervisor->retainedSetup(retained));
    D6R_REQUIRE_EQ(std::vector<std::string>{other.host}, retained.additionalListenHosts);
    Network::TcpListener released;
    D6R_REQUIRE(released.start(loopback) && released.waitForReady(2s));
    released.shutdown(); occupied.shutdown(); host.reset();
    D6R_REQUIRE(host.startHost(loopback, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {player("Host")}));
    D6R_REQUIRE(pumpRuntimes(host, guest, second, 10s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
    Network::TcpClient excluded;
    D6R_REQUIRE(excluded.start(other)); D6R_REQUIRE(!excluded.waitForConnected(2s));
    host.endSession();
    D6R_REQUIRE(pumpRuntimes(host, guest, second, 5s, [&] { return host.snapshot().journey == Client::NetworkJourney::Inactive; }));
}

D6R_TEST_CASE("PR83 real runtime End drains update from lobby and active match and releases listener") {
    using namespace std::chrono_literals;
    for (const bool active : {false, true}) {
        Client::NetworkSessionRuntime host, guest, unused;
        const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
        Network::HostComposition::Setup setup;
    setup.localPlayerNames = {"Host"};
    setup.localPlayerAppearances.resize(1);
    setup.fixedLevel = "levels/duel_01.json";
        D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR,
                                  setup, {player("Host")}));
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
            return host.snapshot().journey == Client::NetworkJourney::Lobby;
        }));
        D6R_REQUIRE(guest.join(endpoint, D6R_TEST_RESOURCE_DIR, {player("Guest")}));
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
            return guest.snapshot().journey == Client::NetworkJourney::Lobby;
        }));
        if (active) {
            host.setReady(true); guest.setReady(true);
            D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] {
                return everyParticipantReady(host.snapshot(), true);
            }));
            host.startMatch();
            D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
                return host.snapshot().journey == Client::NetworkJourney::Match
                       && guest.snapshot().journey == Client::NetworkJourney::Match;
            }));
        }
        host.endSession();
        // This update, not the destructor, exercises the former synchronous
        // observer/mutex deadlock. The enclosing test process timeout is its guard.
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] {
            return host.snapshot().journey == Client::NetworkJourney::Inactive
                   && guest.snapshot().journey == Client::NetworkJourney::HostEnded;
        }));
        D6R_REQUIRE(!host.snapshot().canonical);
        D6R_REQUIRE(host.supervisor->snapshot().cleanupComplete);
        // Restart the real service on the same endpoint, proving listener cleanup.
        host.reset(); guest.reset();
        D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR,
                                  setup, {player("Host")}));
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
            return host.snapshot().journey == Client::NetworkJourney::Lobby;
        }));
        host.endSession();
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] {
            return host.snapshot().journey == Client::NetworkJourney::Inactive;
        }));
    }
}

D6R_TEST_CASE("NET-PASS NET-ADM real protected direct and selected-session joins enforce password and enter live round") {
    using namespace std::chrono_literals;
    for (const std::string mode: {"Deathmatch", "Predator", "Team deathmatch"}) {
        Client::NetworkSessionRuntime host, guest, arrival;
        const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
        Network::HostComposition::Setup setup;
        setup.localPlayerNames = {"Host"}; setup.fixedLevel = "levels/duel_01.json";
        setup.mode = mode; setup.teamCount = mode == "Team deathmatch" ? 2 : 0;
        setup.quickLiquid = false; setup.roundLimit = 2;
        setup.password = std::make_shared<Network::SessionPassword>("test-session-password");
        D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {player("Host")}));
        D6R_REQUIRE(pumpRuntimes(host, guest, arrival, 10s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
        for (const std::string password: {"", "incorrect"}) {
            D6R_REQUIRE(guest.join(endpoint, D6R_TEST_RESOURCE_DIR, {player("Guest")}, std::make_shared<Network::SessionPassword>(password)));
            D6R_REQUIRE(pumpRuntimes(host, guest, arrival, 10s, [&] { return guest.snapshot().journey == Client::NetworkJourney::Failure; }));
            D6R_REQUIRE_EQ(std::string("Connection not authorized."), guest.snapshot().failure);
            D6R_REQUIRE_EQ(std::size_t(1), host.snapshot().canonical->players.size());
            guest.reset();
        }
        D6R_REQUIRE(guest.join(endpoint, D6R_TEST_RESOURCE_DIR, {player("Guest")}, setup.password));
        D6R_REQUIRE(pumpRuntimes(host, guest, arrival, 10s, [&] { return guest.snapshot().journey == Client::NetworkJourney::Lobby; }));
        host.setReady(true); guest.setReady(true);
        D6R_REQUIRE(pumpRuntimes(host, guest, arrival, 5s, [&] { return everyParticipantReady(host.snapshot(), true); }));
        host.startMatch();
        // Match also includes RoundSummary, and each client consumes updates
        // independently. Capture only after both observe the same live round.
        D6R_REQUIRE(pumpRuntimes(host, guest, arrival, 10s, [&] {
            const auto hostState = host.snapshot();
            const auto guestState = guest.snapshot();
            return hostState.journey == Client::NetworkJourney::Match
                    && guestState.journey == Client::NetworkJourney::Match
                    && hostState.canonical && guestState.canonical
                    && hostState.canonical->phase == Network::Replication::Phase::ActiveRound
                    && guestState.canonical->phase == Network::Replication::Phase::ActiveRound
                    && hostState.canonical->round && guestState.canonical->round
                    && hostState.canonical->sessionId == guestState.canonical->sessionId
                    && hostState.canonical->matchId == guestState.canonical->matchId
                    && hostState.canonical->round->roundId == guestState.canonical->round->roundId;
        }));
        const auto before = *host.snapshot().canonical;
        D6R_REQUIRE(before.phase == Network::Replication::Phase::ActiveRound && before.round);
        D6R_REQUIRE(arrival.join(endpoint, D6R_TEST_RESOURCE_DIR, {player("Arrival one"), player("Arrival two")},
            setup.password, Client::directorySessionId(before.sessionId)));
        D6R_REQUIRE(pumpRuntimes(host, guest, arrival, 10s, [&] {
            const auto state = arrival.snapshot();
            return state.journey == Client::NetworkJourney::Match && state.canonical && state.canonical->players.size() == 4;
        }));
        const auto after = *arrival.snapshot().canonical;
        D6R_REQUIRE_EQ(before.matchId, after.matchId);
        D6R_REQUIRE(after.round && after.round->roundId == before.round->roundId);
        D6R_REQUIRE(after.phaseTime >= before.phaseTime);
        D6R_REQUIRE_EQ(std::uint8_t(1), after.currentRoundNumber);
        for (const auto &existing: before.players) {
            const auto found = std::find_if(after.players.begin(), after.players.end(), [&](const auto &p) { return p.playerId == existing.playerId; });
            D6R_REQUIRE(found != after.players.end());
            D6R_REQUIRE_EQ(existing.ownerParticipantId, found->ownerParticipantId);
            D6R_REQUIRE_EQ(existing.team, found->team);
            if (mode == "Predator") D6R_REQUIRE_EQ(existing.presentationAlpha, found->presentationAlpha);
        }
        const auto owner = std::find_if(after.participants.begin(), after.participants.end(), [&](const auto &participant) {
            return participant.participantId == arrival.snapshot().localParticipantId;
        });
        D6R_REQUIRE(owner != after.participants.end() && owner->ownedPlayerIds.size() == 2);
        host.endSession();
        D6R_REQUIRE(pumpRuntimes(host, guest, arrival, 5s, [&] { return host.snapshot().journey == Client::NetworkJourney::Inactive; }));
    }
}

D6R_TEST_CASE("NET-PASS real wrong selected session never allocates or admits a player") {
    using namespace std::chrono_literals;
    Client::NetworkSessionRuntime host, guest, unused;
    const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
    Network::HostComposition::Setup setup;
    setup.localPlayerNames = {"Host"}; setup.fixedLevel = "levels/duel_01.json";
    setup.password = std::make_shared<Network::SessionPassword>("scope-test-password");
    D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {player("Host")}));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
    const auto id = host.snapshot().canonical->sessionId;
    D6R_REQUIRE(guest.join(endpoint, D6R_TEST_RESOURCE_DIR, {player("Guest")}, setup.password,
        Client::directorySessionId(id == 1 ? 2 : id ^ 1)));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] { return guest.snapshot().journey == Client::NetworkJourney::Failure; }));
    D6R_REQUIRE_EQ(std::string("Connection not authorized."), guest.snapshot().failure);
    D6R_REQUIRE_EQ(std::size_t(1), host.snapshot().canonical->players.size());
    D6R_REQUIRE_EQ(std::size_t(1), host.snapshot().canonical->participants.size());
    guest.reset();
    D6R_REQUIRE(guest.join(endpoint, D6R_TEST_RESOURCE_DIR, {player("Guest")}, setup.password, Client::directorySessionId(id)));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] { return guest.snapshot().journey == Client::NetworkJourney::Lobby; }));
    host.endSession();
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] { return host.snapshot().journey == Client::NetworkJourney::Inactive; }));
}

D6R_TEST_CASE("NET-DIR selected player-hosted identity rejects ended and restarted targets before authority for either protection") {
    using namespace std::chrono_literals;
    for (bool protectedSession: {false, true}) {
        Client::NetworkSessionRuntime host, guest, unused;
        const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
        Network::HostComposition::Setup setup;
        setup.localPlayerNames = {"Host"}; setup.fixedLevel = "levels/duel_01.json";
        setup.password = std::make_shared<Network::SessionPassword>(protectedSession ? "bound-private" : "");
        D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {player("Host")}));
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
        const auto selected = Client::directorySessionId(host.snapshot().canonical->sessionId);
        host.endSession();
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] { return host.snapshot().journey == Client::NetworkJourney::Inactive; }));
        host.reset();
        D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {player("Host")}));
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
        D6R_REQUIRE(Client::directorySessionId(host.snapshot().canonical->sessionId) != selected);
        D6R_REQUIRE(guest.join(endpoint, D6R_TEST_RESOURCE_DIR, {player("Stale guest")}, setup.password, selected));
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] { return guest.snapshot().journey == Client::NetworkJourney::Failure; }));
        D6R_REQUIRE(guest.snapshot().localParticipantId == 0 && !guest.snapshot().canonical);
        D6R_REQUIRE(host.snapshot().canonical->players.size() == 1 && host.snapshot().canonical->participants.size() == 1);
        host.endSession();
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] { return host.snapshot().journey == Client::NetworkJourney::Inactive; }));
    }
}

D6R_TEST_CASE("NET-PASS key lifetime exhaustion restores reserved protected players without respawn") {
    using namespace std::chrono_literals;
    Client::NetworkSessionRuntime host, guest, unused;
    guest.sessionLimits.lifetime = 4s;
    const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
    Network::HostComposition::Setup setup;
    setup.localPlayerNames = {"Host"}; setup.fixedLevel = "levels/duel_01.json";
    setup.quickLiquid = false; setup.roundLimit = 2;
    setup.password = std::make_shared<Network::SessionPassword>("rotation-fixture");
    D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {player("Host")}));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
    D6R_REQUIRE(guest.join(endpoint, D6R_TEST_RESOURCE_DIR, {player("Guest")}, setup.password));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] { return guest.snapshot().journey == Client::NetworkJourney::Lobby; }));
    host.setReady(true); guest.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] { return everyParticipantReady(host.snapshot(), true); }));
    host.startMatch();
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] { return guest.snapshot().journey == Client::NetworkJourney::Match; }));
    const auto participant = guest.snapshot().localParticipantId;
    const auto before = *guest.snapshot().canonical;
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 8s, [&] { return guest.snapshot().journey == Client::NetworkJourney::Reconnecting; }));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 3s, [&] { return guest.snapshot().journey == Client::NetworkJourney::Match; }));
    const auto after = *guest.snapshot().canonical;
    D6R_REQUIRE_EQ(participant, guest.snapshot().localParticipantId);
    D6R_REQUIRE_EQ(before.sessionId, after.sessionId);
    D6R_REQUIRE_EQ(before.matchId, after.matchId);
    D6R_REQUIRE(before.round && after.round && before.round->roundId == after.round->roundId);
    D6R_REQUIRE(after.phaseTime > before.phaseTime);
    D6R_REQUIRE_EQ(before.players.size(), after.players.size());
    for (std::size_t index = 0; index < before.players.size(); ++index) {
        D6R_REQUIRE_EQ(before.players[index].playerId, after.players[index].playerId);
        D6R_REQUIRE_EQ(before.players[index].ownerParticipantId, after.players[index].ownerParticipantId);
        D6R_REQUIRE(!after.players[index].invulnerable);
    }
    host.endSession();
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] { return host.snapshot().journey == Client::NetworkJourney::Inactive; }));
}

D6R_TEST_CASE("second jump oracle qualifies one-update observation skew without counting first stale or wrong-scope input") {
    auto state = canonical(91, Network::Replication::Phase::ActiveRound);
    state.matchId = 4; state.round = Network::Replication::RoundState{}; state.round->roundId = 7;
    Network::Replication::PlayerState a, b;
    a.playerId = 1; b.playerId = 2; a.positionY = b.positionY = 2 * 65536;
    a.ownerParticipantId = 5; b.ownerParticipantId = 6;
    auto highA = a, highB = b;
    highA.actionMask = highB.actionMask = Network::Input::Jump;
    highA.velocityY = highB.velocityY = 468591; highA.positionY = highB.positionY = 3 * 65536;
    Test::SecondJumpObservation observation(91, 4, 7, a, b);
    state.phaseTime = 18;
    observation.observe(0, state, highA);
    D6R_REQUIRE(observation.complete(0, true, 15));
    D6R_REQUIRE(!observation.complete(1, true, 15));
    // A's next valid canonical update has passed its short high-velocity pulse
    // before B's tick18 arrives. Old latest(A)&&latest(B) is false at both
    // observation turns although both produced valid same-edge witnesses.
    auto lowA = highA; lowA.velocityY = 6 * 65536;
    D6R_REQUIRE(!(highA.velocityY > 7 * 65536 && b.velocityY > 7 * 65536));
    D6R_REQUIRE(!(lowA.velocityY > 7 * 65536 && highB.velocityY > 7 * 65536));
    observation.observe(1, state, highB);
    D6R_REQUIRE(observation.complete(0, true, 15) && observation.complete(1, true, 15));
    D6R_REQUIRE(!observation.complete(0, false, 15)); // Rejected/stale/unconfirmed second sequence.
    D6R_REQUIRE(!observation.complete(0, true, 19)); // Witness preceded the second applied edge.
    D6R_REQUIRE(!observation.complete(0, true, 1)); // Later first jump cannot use an old edge.
    Test::SecondJumpObservation wrong(91, 4, 7, a, b);
    auto wrongOwner = highA; ++wrongOwner.ownerParticipantId;
    wrong.observe(0, state, wrongOwner);
    D6R_REQUIRE(!wrong.complete(0, true, 15));
    ++state.round->roundId; wrong.observe(0, state, highA);
    D6R_REQUIRE(!wrong.complete(0, true, 15));
}

D6R_TEST_CASE("network restoration production host and guest jump double jump and land without pose teleport") {
    using namespace std::chrono_literals;
    char name[] = "duel6r-restoration-jump-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    const auto root = std::filesystem::temp_directory_path()
            / ("duel6r-restoration-" + std::to_string(::getpid()));
    D6R_REQUIRE(std::filesystem::create_directory(root));
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
    } cleanup{root};
    std::filesystem::create_directory(root / "data");
    std::filesystem::create_directory(root / "levels");
    for (const auto *file : {"blocks.json", "config.script"})
        std::filesystem::copy_file(std::filesystem::path(D6R_TEST_RESOURCE_DIR) / "data" / file, root / "data" / file);
    {
        // Hazard-free content fixture, not injected poses or outcomes. A high
        // ceiling permits the real first and second jump to complete normally.
        std::ofstream level(root / "levels/restoration.json");
        level << "{\"width\":20,\"height\":16,\"blocks\":[";
        for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 20; ++x) {
            if (y || x) level << ',';
            level << ((x == 0 || x == 19 || y == 0 || y == 15) ? 1 : 0);
        }
        level << "],\"elevators\":[]}";
        D6R_REQUIRE(level.good());
    }
    Input input(application.console);
    auto hostControls = PlayerControls::keyboardControls("Host QA", input,
            SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    auto guestControls = PlayerControls::keyboardControls("Guest QA", input,
            SDLK_a, SDLK_d, SDLK_w, SDLK_s, SDLK_f, SDLK_g, SDLK_h);
    Client::NetworkSessionRuntime host, guest, unused;
#ifdef D6R_TEST_OBSERVE_PLAYER_INPUT
    Test::ObservedInput::begin();
    struct EndInputObservation { ~EndInputObservation() { Test::ObservedInput::end(); } } endInputObservation;
#endif
    Network::HostComposition::Setup setup;
    setup.localPlayerNames = {"Jump host"}; setup.mode = "Deathmatch";
    setup.fixedLevel = "levels/restoration.json"; setup.quickLiquid = false;
    const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
    D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, root.string(), setup,
                              {{"Jump host", hostControls.get(), "QA"}}));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    D6R_REQUIRE(guest.join(endpoint, root.string(), {{"Jump guest", guestControls.get(), "QA"}}));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
        return guest.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    host.setReady(true); guest.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] { return everyParticipantReady(host.snapshot(), true); }));
    host.startMatch();
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Match
               && guest.snapshot().journey == Client::NetworkJourney::Match;
    }));
    std::size_t movingPoseSamples = 0;
    const auto checkedActor = [&](const Client::NetworkRuntimeSnapshot &snapshot) {
        D6R_REQUIRE(snapshot.canonical && snapshot.journey == Client::NetworkJourney::Match);
        const auto actor = std::find_if(snapshot.canonical->players.begin(), snapshot.canonical->players.end(),
                [&](const auto &value) { return value.ownerParticipantId == snapshot.localParticipantId; });
        D6R_REQUIRE(actor != snapshot.canonical->players.end());
        D6R_REQUIRE(actor->lifeState == Network::Replication::LifeState::Alive);
        const auto pose = std::find_if(snapshot.presentedPlayers.begin(), snapshot.presentedPlayers.end(),
                [&](const auto &value) { return value.playerId == actor->playerId; });
        if (pose != snapshot.presentedPlayers.end()) {
            // A 20 Hz canonical interval can span several physical ticks, but
            // never an entire velocity's worth of map units. This catches both
            // former production call sites, including the guest worker path.
            D6R_REQUIRE(std::llabs(pose->positionY - actor->positionY) < 65536);
            if (actor->velocityY > 4 * 65536) ++movingPoseSamples;
        }
        return *actor;
    };
    const auto waitBoth = [&](auto predicate, std::chrono::milliseconds duration = 3s) {
        return pumpRuntimes(host, guest, unused, duration, [&] {
            const auto h = checkedActor(host.snapshot());
            const auto g = checkedActor(guest.snapshot());
            return predicate(h) && predicate(g);
        });
    };
    D6R_REQUIRE(waitBoth([](const auto &actor) { return actor.velocityY == 0; }));
    input.setPressed(SDLK_UP, true); input.setPressed(SDLK_w, true);
    D6R_REQUIRE(waitBoth([](const auto &actor) {
        return actor.actionMask == Network::Input::Jump && actor.velocityY > 4 * 65536;
    }));
    const auto firstHost = checkedActor(host.snapshot());
    const auto firstGuest = checkedActor(guest.snapshot());
    input.setPressed(SDLK_UP, false); input.setPressed(SDLK_w, false);
#ifdef D6R_TEST_OBSERVE_PLAYER_INPUT
    Test::ObservedInput::releaseFirstEdge();
#endif
    D6R_REQUIRE(waitBoth([](const auto &actor) { return actor.actionMask == 0 && actor.velocityY > 0; }));
    input.setPressed(SDLK_UP, true); input.setPressed(SDLK_w, true);
#ifdef D6R_TEST_OBSERVE_PLAYER_INPUT
    Test::ObservedInput::secondEdge();
    const auto secondContext = host.snapshot();
    D6R_REQUIRE(secondContext.canonical && secondContext.canonical->round);
    Test::SecondJumpObservation secondJump(secondContext.canonical->sessionId, secondContext.canonical->matchId,
                                          secondContext.canonical->round->roundId, firstHost, firstGuest);
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 3s, [&] {
        const auto hs = host.snapshot(), gs = guest.snapshot();
        const auto h = checkedActor(hs), g = checkedActor(gs);
        secondJump.observe(0, *hs.canonical, h); secondJump.observe(1, *gs.canonical, g);
        const auto hApplied = Test::ObservedInput::appliedSecondJump(h.playerId, h.ownerParticipantId);
        const auto gApplied = Test::ObservedInput::appliedSecondJump(g.playerId, g.ownerParticipantId);
        return secondJump.complete(0, hApplied.has_value(), hApplied.value_or(0))
            && secondJump.complete(1, gApplied.has_value(), gApplied.value_or(0));
    }));
#else
    D6R_REQUIRE(waitBoth([](const auto &actor) {
        return actor.actionMask == Network::Input::Jump && actor.velocityY > 7 * 65536;
    }));
#endif
    D6R_REQUIRE(checkedActor(host.snapshot()).positionY > firstHost.positionY);
    D6R_REQUIRE(checkedActor(guest.snapshot()).positionY > firstGuest.positionY);
    input.setPressed(SDLK_UP, false); input.setPressed(SDLK_w, false);
    D6R_REQUIRE(waitBoth([](const auto &actor) { return actor.actionMask == 0 && actor.velocityY < 0; }));
    D6R_REQUIRE(waitBoth([](const auto &actor) { return actor.velocityY == 0 && actor.positionY < 2 * 65536; }, 5s));
    D6R_REQUIRE(movingPoseSamples >= 4);
    host.endSession();
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Inactive
               && guest.snapshot().journey == Client::NetworkJourney::HostEnded;
    }));
}

namespace {
    template<class Adapter>
    void renderAdaptedScene(Application &application, Adapter adapter) {
        FaceList walls, sprites, water;
        ArenaScene scene{{walls, sprites, water, Texture(), 0}};
        adapter(scene);
        ArenaRenderer::render(application.service->getVideo().getRenderer(), application.service->getFont(), scene);
    }
}

D6R_TEST_CASE("NET-VIS selected appearance uploads local-equivalent multicolor artwork and restores Team after brown") {
    char name[] = "duel6r-appearance-render-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    auto &original = *application.service;
    Test::RecordingRenderer recording;
    recording.retainTextureImages = true;
    TextureManager textures(recording);
    AppService service(original.getFont(), original.getConsole(), textures, original.getVideo(),
        original.getInput(), original.getControlsManager(), original.getSound(), original.getScriptManager());
    CanonicalWorldPresenter presenter(service, application.gameResources);
    PlayerAnimations animations(application.gameResources.getPlayerAnimation());
    const auto equalPixels = [&](Texture expected, Texture actual) {
        const auto &a = recording.textureImages.at(expected), &b = recording.textureImages.at(actual);
        D6R_REQUIRE_EQ(a.getWidth(), b.getWidth()); D6R_REQUIRE_EQ(a.getHeight(), b.getHeight());
        D6R_REQUIRE_EQ(a.getDepth(), b.getDepth());
        std::set<std::uint32_t> opaqueColors;
        for (Size index = 0; index < a.getWidth() * a.getHeight() * a.getDepth(); ++index) {
            D6R_REQUIRE(a.at(index) == b.at(index));
            const auto &color = b.at(index);
            if (color.getAlpha() == 255) opaqueColors.insert((std::uint32_t(color.getRed()) << 16)
                | (std::uint32_t(color.getGreen()) << 8) | color.getBlue());
        }
        return opaqueColors.size();
    };
    for (unsigned variant = 0; variant < 6; ++variant) {
        Network::Replication::PlayerState actor;
        actor.playerId = variant + 101; actor.appearance = Test::appearance(variant);
        const auto base = PlayerSkinColors::fromAppearance(actor.appearance);
        D6R_REQUIRE(base.appearance() == actor.appearance);
        D6R_REQUIRE(base.get(PlayerSkinColors::HeadBandOuter) == base.get(PlayerSkinColors::HeadBand).scale(.90f));
        PlayerSkin local(base, textures, animations);
        const auto network = presenter.skinFor(actor).getTexture();
        D6R_REQUIRE(equalPixels(local.getTexture(), network) >= 8);
        D6R_REQUIRE_EQ(network, presenter.skinFor(actor).getTexture()); // No per-frame uploads.
        for (std::uint8_t team = 1; team <= 4; ++team) {
            actor.team = team;
            auto expected = base;
            const auto color = TEAMS[team - 1].color;
            if (expected.getHair() != PlayerSkinColors::Hair::Normal) expected.setHeadBand(true);
            expected.set(PlayerSkinColors::Trousers, color).set(PlayerSkinColors::HairTop, color)
                .set(PlayerSkinColors::HeadBand, color);
            PlayerSkin localTeam(expected, textures, animations);
            D6R_REQUIRE(equalPixels(localTeam.getTexture(), presenter.skinFor(actor).getTexture()) >= 6);
            actor.temporaryMovementRemaining = 10 * 65536;
            PlayerSkin localBrown(PlayerSkinColors(Color(83, 44, 0)), textures, animations);
            equalPixels(localBrown.getTexture(), presenter.skinFor(actor).getTexture());
            actor.temporaryMovementRemaining = 65536;
            const auto retainedBrown = presenter.skinFor(actor).getTexture();
            D6R_REQUIRE_EQ(retainedBrown, presenter.skinFor(actor).getTexture());
            actor.temporaryMovementRemaining = 0;
            equalPixels(localTeam.getTexture(), presenter.skinFor(actor).getTexture());
            D6R_REQUIRE(presenter.skinFor(actor).getColors().get(PlayerSkinColors::Face)
                == base.get(PlayerSkinColors::Face));
            textures.dispose(localTeam.getTexture()); textures.dispose(localBrown.getTexture());
        }
        textures.dispose(local.getTexture());
    }
    D6R_REQUIRE_EQ(std::size_t(6), recording.textureImages.size());
    Network::Replication::CanonicalState removed; removed.sessionId = 1;
    presenter.update(0, &removed, {});
    D6R_REQUIRE(recording.textureImages.empty());
}

D6R_TEST_CASE("NET-VIS initiating menu resolves only actual person changes and retains randomized selections") {
    char name[] = "duel6r-appearance-selection-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    NetworkMenu menu(*application.service, application.gameResources, {}, [] {});
    unsigned resolutions = 0;
    menu.resolveAppearance = [&](const auto &) { return Test::appearance(++resolutions); };
    menu.availablePersons = {"Same"}; menu.localPlayers = {player("Same")};
    menu.localPlayers[0].appearance = Test::appearance(5);
    menu.runtime.players = menu.localPlayers;
    menu.cyclePerson(0, 1);
    D6R_REQUIRE_EQ(0u, resolutions);
    D6R_REQUIRE(menu.localPlayers[0].appearance == Test::appearance(5));
    menu.availablePersons.push_back("Replacement");
    menu.cyclePerson(0, 1);
    D6R_REQUIRE_EQ(1u, resolutions);
    const auto accepted = menu.localPlayers[0].appearance;
    menu.cycleControl(0, 1); menu.cycleControl(0, -1);
    D6R_REQUIRE_EQ(1u, resolutions);
    D6R_REQUIRE(menu.localPlayers[0].appearance == accepted);
    D6R_REQUIRE_EQ(std::string("Replacement"), menu.localPlayers[0].name);
    // Actual local profile resolution and round-trip retain local shading rules.
    const auto profile = PlayerSkinColors::load("profiles/sample/", "skin.json");
    D6R_REQUIRE(PlayerSkinColors::resolveLocalAppearance("sample", "profiles") == profile.appearance());
    const auto randomized = PlayerSkinColors::resolveLocalAppearance("No matching profile", "profiles");
    D6R_REQUIRE(randomized.valid());
    D6R_REQUIRE(PlayerSkinColors::fromAppearance(randomized).appearance() == randomized);
    const auto root = std::filesystem::temp_directory_path()
        / ("duel6r-appearance-cli-" + std::to_string(::getpid()));
    D6R_REQUIRE(std::filesystem::create_directory(root));
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
    } cleanup{root};
    const auto profiles = root / "profiles";
    D6R_REQUIRE(PlayerSkinColors::resolveLocalAppearance("CLI owner", profiles.string()).valid());
    std::filesystem::create_directories(profiles / "Matched");
    D6R_REQUIRE_THROW(PlayerSkinColors::resolveLocalAppearance("Matched", profiles.string()), IoException);
    { std::ofstream invalid(profiles / "Matched" / "skin.json"); invalid << "not JSON"; }
    D6R_REQUIRE_THROW(PlayerSkinColors::resolveLocalAppearance("Matched", profiles.string()), JsonException);
}

D6R_TEST_CASE("Shared arena texture-free default body timing matches every shipped semantic clip") {
    const auto artwork = animation::Animation::loadAseImage("textures/man/man.ase");
    const PlayerAnimations animations(artwork);
    for (unsigned value = 0; value <= static_cast<unsigned>(PlayerPose::Pick); ++value) {
        const auto pose = static_cast<PlayerPose>(value);
        const auto actual = animations.forPose(pose), timing = defaultPlayerAnimation(pose);
        unsigned offset = 0;
        for (; actual[offset] != -1; offset += 2) {
            D6R_REQUIRE(timing[offset] != -1);
            D6R_REQUIRE_EQ(actual[offset + 1], timing[offset + 1]);
            D6R_REQUIRE(validPlayerAnimation({pose, static_cast<std::uint16_t>(offset), 12, false}));
        }
        D6R_REQUIRE_EQ(-1, timing[offset]);
        D6R_REQUIRE(!validPlayerAnimation({pose, static_cast<std::uint16_t>(offset), 12, false}));
        for (const auto looping: {AnimationLooping::RepeatForever, AnimationLooping::OnceAndStop}) {
            for (const float speed: {1.0f, 2.7f, 5.3f}) {
                Sprite local(actual, Texture()), canonical(timing, Texture());
                local.setLooping(looping).setSpeed(speed);
                canonical.setLooping(looping).setSpeed(speed);
                for (unsigned tick = 0; tick < 1800; ++tick) {
                    local.update(1.0f / 90); canonical.update(1.0f / 90);
                    D6R_REQUIRE_EQ(local.getFrame(), canonical.getFrame());
                    D6R_REQUIRE_EQ(local.isFinished(), canonical.isFinished());
                }
            }
        }
    }
}

D6R_TEST_CASE("PR83 canonical held weapon draw alpha distinguishes invisibility from Predator") {
    char name[] = "duel6r-pr83-weapon-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot;
        std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recorder = std::make_unique<Test::RecordingRenderer>();
    auto &draws = recorder->draws;
    video.renderer = std::move(recorder);
    CanonicalWorldPresenter presenter(*application.service, application.gameResources);
    Network::Replication::PlayerState player;
    player.heldWeapon = "pistol";
    player.animation.weaponVisible = true;
    for (const bool predator : {false, true}) {
        for (const bool invisible : {false, true}) {
            player.presentationAlpha = invisible ? 51 : predator ? 25 : 255;
            player.activeBonus = invisible ? "invisibility" : "";
            player.bonusRemaining = invisible ? 60 : 0;
            draws.clear();
            renderAdaptedScene(application, [&](auto &scene) { presenter.appendHeldWeapon(player, 0, 0, scene); });
            D6R_REQUIRE_EQ(1u, draws.size());
            D6R_REQUIRE(draws[0].material.getColor() == Color(255, 255, 255, invisible ? 51 : 255));
            D6R_REQUIRE_EQ(!invisible, draws[0].material.isMasked());
            D6R_REQUIRE(draws[0].blend == (invisible ? BlendFunc::SrcAlpha : BlendFunc::None));
        }
    }
    player.bonusRemaining = 0; // Expired bonus name must not retain weapon opacity.
    draws.clear();
    renderAdaptedScene(application, [&](auto &scene) { presenter.appendHeldWeapon(player, 0, 0, scene); });
    D6R_REQUIRE_EQ(1u, draws.size());
    D6R_REQUIRE(draws[0].material.getColor() == Color::WHITE);
    player.lifeState = Network::Replication::LifeState::Dead;
    draws.clear();
    renderAdaptedScene(application, [&](auto &scene) { presenter.appendHeldWeapon(player, 0, 0, scene); });
    D6R_REQUIRE(draws.empty());
    player.lifeState = Network::Replication::LifeState::Alive;
    player.animation.weaponVisible = false;
    renderAdaptedScene(application, [&](auto &scene) { presenter.appendHeldWeapon(player, 0, 0, scene); });
    D6R_REQUIRE(draws.empty());
    player.animation.weaponVisible = true;
    for (std::uint16_t frame = 0; frame <= 12; frame += 2) {
        player.animation.weaponFrame = frame;
        SpriteList offline;
        const auto reference = presenter.weaponFor("pistol")->makeSprite(offline);
        reference->setFrame(frame);
        draws.clear();
        reference->render(*video.renderer);
        const auto expected = static_cast<Test::RecordingRenderer &>(*video.renderer).quads.back();
        draws.clear();
        renderAdaptedScene(application, [&](auto &scene) { presenter.appendHeldWeapon(player, 0, 0, scene); });
        D6R_REQUIRE_EQ(1u, draws.size());
        D6R_REQUIRE(draws.front().material.getTexture() == expected.material.getTexture());
        const auto &actual = static_cast<Test::RecordingRenderer &>(*video.renderer).quads.back();
        for (unsigned corner = 0; corner < 4; ++corner)
            D6R_REQUIRE_EQ(expected.uv[corner].z, actual.uv[corner].z);
    }
}

D6R_TEST_CASE("Shared arena transparent Predator invisibility and overlaps match local raster and depth passes") {
    char name[] = "duel6r-shared-arena-depth-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto &renderer = application.service->getVideo().getRenderer();
    const auto &font = application.service->getFont();
    CanonicalWorldPresenter presenter(*application.service, application.gameResources);
    FaceList walls, geometrySprites, water;
    for (unsigned scenario = 0; scenario < 3; ++scenario) {
        ArenaScene scene{{walls, geometrySprites, water, Texture(), 0}};
        Network::Replication::PlayerState actor;
        actor.heldWeapon = "pistol";
        actor.animation.weaponVisible = true;
        actor.presentationAlpha = scenario == 1 ? 51 : 25; // standing Predator / invisibility
        if (scenario == 1) { actor.activeBonus = "invisibility"; actor.bonusRemaining = 65536; }
        Sprite body(presenter.animationFor(actor), presenter.skinFor(actor).getTexture());
        body.setPosition(Vector(1, 1), .5f).setAlpha(Float32(actor.presentationAlpha) / 255);
        scene.sprites.push_back(body); // Deliberately body-first input, as in the canonical adapter.
        presenter.appendHeldWeapon(actor, 1, 1, scene);
        if (scenario == 2) {
            auto overlapping = body;
            overlapping.setPosition(Vector(1.25f, 1.0f), .5f).setAlpha(1);
            scene.sprites.push_back(overlapping);
            presenter.appendHeldWeapon(actor, 1.25f, 1, scene);
        }
        Test::RecordingRenderer recording;
        ArenaRenderer::render(recording, font, scene);
        bool transparentSeen = false;
        D6R_REQUIRE_EQ(scene.sprites.size(), recording.quads.size());
        for (const auto &draw: recording.quads) {
            const bool transparent = draw.blend == BlendFunc::SrcAlpha;
            D6R_REQUIRE(draw.depthTest);
            D6R_REQUIRE_EQ(!transparent, draw.depthWrite);
            if (transparent) transparentSeen = true;
            else D6R_REQUIRE(!transparentSeen);
        }
        D6R_REQUIRE(transparentSeen);
        D6R_REQUIRE(recording.depthWrite); // Restore state for later geometry.

        SpriteList local;
        for (const auto &sprite: scene.sprites)
            *local.add(sprite.getAnimation(), Texture()) = sprite;
        const auto draw = [&](unsigned path) {
            renderer.enableDepthWrite(true);
            renderer.clearBuffers();
            renderer.enableDepthTest(true);
            renderer.setBlendFunc(BlendFunc::None);
            renderer.setProjectionMatrix(Matrix::orthographic(0, 4, 0, 3, -1, 1));
            renderer.setViewMatrix(Matrix::IDENTITY);
            renderer.setModelMatrix(Matrix::IDENTITY);
            if (path == 0) local.render(renderer);
            else if (path == 1) ArenaRenderer::render(renderer, font, scene);
            else for (const auto &sprite: scene.sprites) sprite.render(renderer); // Original regression.
            return renderer.makeScreenshot(); // Diagnostic memory readback only; no screenshot artifact.
        };
        const auto reference = draw(0), shared = draw(1), broken = draw(2);
        D6R_REQUIRE_EQ(reference.getWidth(), shared.getWidth());
        D6R_REQUIRE_EQ(reference.getHeight(), shared.getHeight());
        Size visible = 0, regressionPixels = 0;
        for (Size index = 0; index < reference.getWidth() * reference.getHeight(); ++index) {
            D6R_REQUIRE(reference.at(index) == shared.at(index));
            const auto pixel = reference.at(index);
            if (pixel.getRed() || pixel.getGreen() || pixel.getBlue()) ++visible;
            if (!(pixel == broken.at(index))) ++regressionPixels;
        }
        D6R_REQUIRE(visible > 100);
        D6R_REQUIRE(regressionPixels > 10); // Prove each scene exposes the body-first depth-write bug.
    }
}

D6R_TEST_CASE("network restoration all default weapons retain offline sprite attachment and projectile mapping") {
    char name[] = "duel6r-restoration-visual-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot;
        std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recorder = std::make_unique<Test::RecordingRenderer>();
    auto &recording = *recorder;
    video.renderer = std::move(recorder);
    CanonicalWorldPresenter presenter(*application.service, application.gameResources);
    const std::vector<Vector> anchors{{.46f,.83f}, {.33f,.85f}, {.39f,.815f}, {.46f,.83f},
            {.47f,.815f}, {.385f,.815f}, {.505f,.81f}, {.325f,.805f}, {.46f,.83f},
            {.24f,.93f}, {.42f,.815f}, {.315f,.82f}, {.435f,.85f}, {.375f,.865f},
            {.445f,.82f}, {.445f,.81f}, {.47f,.81f}};
    const auto sameDraw = [](const Test::RecordingRenderer::Quad &actual,
                             const Test::RecordingRenderer::Quad &expected) {
        D6R_REQUIRE(actual.material.getTexture() == expected.material.getTexture());
        for (unsigned i = 0; i < 4; ++i) {
            D6R_REQUIRE_NEAR(expected.vertices[i].x, actual.vertices[i].x, .00001f);
            D6R_REQUIRE_NEAR(expected.vertices[i].y, actual.vertices[i].y, .00001f);
            D6R_REQUIRE_NEAR(expected.uv[i].x, actual.uv[i].x, .00001f);
            D6R_REQUIRE_NEAR(expected.uv[i].y, actual.uv[i].y, .00001f);
            D6R_REQUIRE_EQ(expected.uv[i].z, actual.uv[i].z);
        }
    };
    D6R_REQUIRE_EQ(anchors.size(), Weapon::values().size());
    for (std::size_t index = 0; index < Weapon::values().size(); ++index) {
        const auto &weapon = Weapon::values()[index];
        auto key = weapon.getName();
        std::replace(key.begin(), key.end(), ' ', '-');
        Network::Replication::PlayerState actor;
        actor.heldWeapon = key;
        actor.animation.weaponVisible = true;
        const auto visual = weapon.getNetworkProjectileVisual();
        D6R_REQUIRE_NEAR(anchors[index].x, visual.collisionRect.getCentre().x, .00001f);
        D6R_REQUIRE_NEAR(anchors[index].y, visual.collisionRect.getCentre().y, .00001f);
        for (const bool left : {false, true}) {
            for (const bool crouch : {false, true}) {
                actor.facingLeft = left; actor.crouching = crouch;
                recording.quads.clear();
                SpriteList offline;
                auto sprite = weapon.makeSprite(offline);
                sprite->setFrame(12).setPosition(Vector(4.0f, 3.0f - (crouch ? .15f : 0.0f)), .5f)
                        .setOrientation(left ? Orientation::Left : Orientation::Right);
                sprite->render(recording);
                const auto expected = recording.quads.back();
                recording.quads.clear();
                renderAdaptedScene(application, [&](auto &scene) { presenter.appendHeldWeapon(actor, 4, 3, scene); });
                D6R_REQUIRE_EQ(1u, recording.quads.size());
                sameDraw(recording.quads.front(), expected);
            }
            Network::Replication::WorldEntityState shot;
            shot.entityId = 1; shot.kind = Network::Replication::EntityKind::Projectile;
            shot.type = key; shot.active = true;
            shot.positionX = 7 * 65536; shot.positionY = 4 * 65536;
            shot.velocityX = left ? -65536 : 65536;
            recording.quads.clear();
            renderAdaptedScene(application, [&](auto &scene) { presenter.appendEntity(shot, scene); });
            D6R_REQUIRE_EQ(1u, recording.quads.size());
            const auto actual = recording.quads.front();
            recording.quads.clear();
            Sprite expected(visual.animation, weapon.getNetworkProjectileTexture());
            expected.setPosition(Vector(7 + (left ? -anchors[index].x : anchors[index].x - 1),
                                        4 - anchors[index].y), .6f)
                    .setOrientation(left ? Orientation::Left : Orientation::Right);
            expected.render(recording);
            sameDraw(actual, recording.quads.front());
            // Every authoritative frame selects its exact weapon-specific layer.
            for (Size frame = 0; visual.animation[frame] != -1; frame += 2) {
                D6R_REQUIRE(frame <= Network::Replication::MaxProjectileAnimationFrame);
                shot.primaryValue = static_cast<std::int64_t>(frame);
                recording.quads.clear();
                renderAdaptedScene(application, [&](auto &scene) { presenter.appendEntity(shot, scene); });
                D6R_REQUIRE_EQ(1u, recording.quads.size());
                D6R_REQUIRE_EQ(static_cast<Float32>(visual.animation[frame]),
                               recording.quads.front().uv.front().z);
            }
            // A short animation cannot be indexed through a valid generic bound.
            Size end = 0;
            while (visual.animation[end] != -1) end += 2;
            shot.primaryValue = static_cast<std::int64_t>(end);
            recording.quads.clear();
            renderAdaptedScene(application, [&](auto &scene) { presenter.appendEntity(shot, scene); });
            D6R_REQUIRE(recording.quads.empty());
        }
    }
}

D6R_TEST_CASE("network projectile frames render exact authoritative lifecycle through full incremental and fresh snapshots") {
    using namespace std::chrono_literals;
    const auto root = std::filesystem::temp_directory_path()
            / ("duel6r-projectile-frame-presenter-" + std::to_string(::getpid()));
    D6R_REQUIRE(std::filesystem::create_directory(root));
    struct Cleanup {
        std::filesystem::path root;
        pid_t child = -1;
        ~Cleanup() {
            if (child > 0) {
                ::kill(child, SIGKILL);
                while (::waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
            }
            std::error_code ignored; std::filesystem::remove_all(root, ignored);
        }
    } cleanup{root};
    const auto trace = (root / "frames.trace").string();
    std::vector<std::string> command{"env", std::string("D6R_TEST_FILTER=") + Test::ProjectileFrameProducer,
            "D6R_TEST_EXACT=1", "D6R_PROJECTILE_FRAME_TRACE=" + trace, D6R_CANONICAL_MOTION_TEST_PRODUCER};
    std::vector<char *> argv;
    for (auto &argument : command) argv.push_back(argument.data());
    argv.push_back(nullptr);
    D6R_REQUIRE_EQ(0, ::posix_spawnp(&cleanup.child, "env", nullptr, nullptr, argv.data(), environ));
    bool exited = false;
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (std::chrono::steady_clock::now() < deadline) {
        int status = 0;
        const auto result = ::waitpid(cleanup.child, &status, WNOHANG);
        if (result == cleanup.child) {
            cleanup.child = -1;
            D6R_REQUIRE(WIFEXITED(status) && WEXITSTATUS(status) == 0);
            exited = true; break;
        }
        D6R_REQUIRE(result == 0 || (result < 0 && errno == EINTR));
        std::this_thread::sleep_for(10ms);
    }
    D6R_REQUIRE(exited);
    const auto samples = Test::readCanonicalMotionTrace(trace);
    char name[] = "duel6r-projectile-frame-presenter-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot;
        std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recorder = std::make_unique<Test::RecordingRenderer>();
    auto &recording = *recorder;
    video.renderer = std::move(recorder);
    CanonicalWorldPresenter presenter(*application.service, application.gameResources);
    const auto visual = presenter.weaponFor("triton")->getNetworkProjectileVisual();
    const auto projectile = [](const auto &state) {
        const auto found = std::find_if(state.entities.begin(), state.entities.end(), [](const auto &entity) {
            return entity.kind == Network::Replication::EntityKind::Projectile;
        });
        D6R_REQUIRE(found != state.entities.end());
        return *found;
    };
    for (unsigned batch : {0u, 4u}) {
        Network::Replication::AuthoritativeStateReplicator publisher;
        D6R_REQUIRE(publisher.initialize(samples[batch].snapshot.state));
        Network::Replication::ReplicatedState incremental;
        D6R_REQUIRE(incremental.apply(*publisher.fullSnapshot()) == Network::Replication::ApplyResult::Applied);
        for (unsigned offset = 0; offset < 4; ++offset) {
            const auto &state = samples[batch + offset].snapshot.state;
            if (offset) {
                const auto update = publisher.publish(state);
                D6R_REQUIRE(update);
                const auto wire = Network::Replication::deserializeReplicationFrame(
                        Network::Replication::serializeReplicationUpdate(*update));
                D6R_REQUIRE(wire && wire->update);
                D6R_REQUIRE(incremental.apply(*wire->update) == Network::Replication::ApplyResult::Applied);
            }
            Network::Replication::ReplicatedState fresh;
            const auto wire = Network::Replication::deserializeReplicationFrame(
                    Network::Replication::serializeReplicationSnapshot(*publisher.fullSnapshot()));
            D6R_REQUIRE(wire && wire->snapshot);
            D6R_REQUIRE(fresh.apply(*wire->snapshot) == Network::Replication::ApplyResult::Applied);
            const auto canonicalShot = projectile(state);
            for (const auto *view : {incremental.state(), fresh.state()}) {
                const auto shot = projectile(*view);
                D6R_REQUIRE_EQ(canonicalShot.primaryValue, shot.primaryValue);
                recording.quads.clear();
                renderAdaptedScene(application, [&](auto &scene) { presenter.appendEntity(shot, scene); });
                D6R_REQUIRE_EQ(1u, recording.quads.size());
                D6R_REQUIRE_EQ(static_cast<Float32>(visual.animation[shot.primaryValue]),
                               recording.quads.front().uv.front().z);
            }
        }
    }
}

D6R_TEST_CASE("PR83 capture complete presenter draws translucent body and weapon including combined bonus and expiry") {
    char name[] = "duel6r-invisibility-render-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot;
        std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recorder = std::make_unique<Test::RecordingRenderer>();
    auto &draws = recorder->draws;
    video.renderer = std::move(recorder);
    CanonicalWorldPresenter presenter(*application.service, application.gameResources);
    auto state = canonical(91, Network::Replication::Phase::ActiveRound);
    state.matchId = 1; state.settings.levels = {"levels/duel_01.json"};
    state.round = Network::Replication::RoundState{1, 1, "levels/duel_01.json"};
    Network::Replication::PlayerState player;
    player.playerId = 101; player.ownerParticipantId = 1; player.life = 100;
    player.positionX = 2 * 65536; player.positionY = 2 * 65536;
    player.heldWeapon = "pistol"; player.visible = true;
    player.animation.weaponVisible = true;
    state.players = {player};
    presenter.setCanonicalLevels(state.settings.levels);
    presenter.update(0, &state, {});
    const auto bodyTexture = presenter.skinFor(player).getTexture();
    const auto weaponTexture = presenter.weaponFor("pistol")->getNetworkWeaponTexture();
    D6R_REQUIRE(bodyTexture && weaponTexture && bodyTexture != weaponTexture);
    for (const bool predator : {false, true}) {
        for (const bool invisible : {false, true, false}) { // Last entry models expired Invisibility.
            auto &slot = state.players.front();
            slot.presentationAlpha = invisible ? 51 : predator ? 25 : 255;
            slot.activeBonus = invisible ? "invisibility" : "";
            slot.bonusRemaining = invisible ? 30 : 0;
            draws.clear();
            D6R_REQUIRE(presenter.render(state, {}, {}, 1280, 900));
            for (const auto &[texture, alpha] : std::vector<std::pair<Texture, std::uint8_t>>{
                    {bodyTexture, slot.presentationAlpha}, {weaponTexture, invisible ? 51 : 255}}) {
                const auto draw = std::find_if(draws.begin(), draws.end(),
                        [texture](const auto &item) { return item.material.getTexture() == texture; });
                D6R_REQUIRE(draw != draws.end());
                D6R_REQUIRE(draw->material.getColor() == Color(255, 255, 255, alpha));
                if (alpha < 255) D6R_REQUIRE(draw->blend == BlendFunc::SrcAlpha);
            }
        }
    }
}

D6R_TEST_CASE("PRES-ARENA shared scene preserves dry and colored liquid geometry timing depth and anchors") {
    char name[] = "duel6r-shared-scene-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    Test::RecordingRenderer recording;
    const auto &blocks = application.gameResources.getBlockMeta();
    for (const int liquid: {0, 4, 16, 33}) {
        const std::string json = "{\"width\":4,\"height\":4,\"blocks\":[0,0,0,0,0,1,0,0,0,0,0,0,"
                + std::to_string(liquid) + "," + std::to_string(liquid) + ",1," + std::to_string(liquid) + "]}";
        const std::vector<Uint8> bytes(json.begin(), json.end());
        for (const bool mirror: {false, true}) {
            Level local(bytes, mirror, blocks), remote(bytes, mirror, blocks);
            LevelRenderData localGeometry(local, recording);
            LevelRenderData networkGeometry(remote, recording);
            localGeometry.generateFaces(); networkGeometry.generateFaces();
            const auto type = std::find_if(blocks.begin(), blocks.end(), [&](const Block &block) {
                return block.is(Block::Type::Water) && block.getWaterType() == local.getRisingWaterType();
            });
            D6R_REQUIRE(type != blocks.end());
            for (unsigned rise = 0; rise < 3; ++rise) {
                local.raiseWater();
                localGeometry.generateWater();
                networkGeometry.setWaterSurface(*type, local.getWaterLevel(), true);
                localGeometry.setAnimationTime(2.0f);
                networkGeometry.setAnimationTime(2.0f);
                const auto &expected = localGeometry.getWater();
                const auto &actual = networkGeometry.getWater();
                D6R_REQUIRE_EQ(expected.getFaces().size(), actual.getFaces().size());
                D6R_REQUIRE_EQ(expected.getVertexes().size(), actual.getVertexes().size());
                for (std::size_t i = 0; i < expected.getVertexes().size(); ++i) {
                    const auto &a = expected.getVertexes()[i], &b = actual.getVertexes()[i];
                    D6R_REQUIRE_EQ(a.x, b.x); D6R_REQUIRE_EQ(a.y, b.y); D6R_REQUIRE_EQ(a.z, b.z);
                }
                for (std::size_t i = 0; i < expected.getFaces().size(); ++i)
                    D6R_REQUIRE_EQ(expected.getFaces()[i].getCurrentTexture(), actual.getFaces()[i].getCurrentTexture());
                recording.buffers.clear();
                ArenaPresentation::water(recording, {networkGeometry.getWalls(), networkGeometry.getSprites(),
                        actual, Texture{}, 2.0f});
                D6R_REQUIRE_EQ(1u, recording.buffers.size());
                D6R_REQUIRE(recording.buffers.front().depthTest && !recording.buffers.front().depthWrite);
                D6R_REQUIRE(recording.buffers.front().blend == BlendFunc::SrcColor);
                D6R_REQUIRE_NEAR(2.0f, recording.buffers.front().globalTime, 0.00001f);
                D6R_REQUIRE(!remote.isRaisingWater()); // The adapter never simulates/mutates.
            }
        }
    }
    recording.quads.clear();
    ArenaPresentation::elevator(recording, Texture{}, Vector(3, 4));
    D6R_REQUIRE_EQ(5u, recording.quads.size());
    D6R_REQUIRE(std::any_of(recording.quads.front().vertices.begin(), recording.quads.front().vertices.end(),
            [](const auto &v) { return v.x == 3 && v.y == 4 && v.z == 0.7f; }));
    D6R_REQUIRE_NEAR(0.5f, ArenaPresentation::ratio(5, 10), 0.00001f);
    D6R_REQUIRE_EQ(0.0f, ArenaPresentation::ratio(5, 0));
    D6R_REQUIRE_EQ(1.0f, ArenaPresentation::ratio(20, 10));
}

D6R_TEST_CASE("Shared arena water geometry follows baseline accumulator and regeneration without resetting walls") {
    char name[] = "duel6r-water-cadence-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    Test::RecordingRenderer recording;
    const auto &blocks = application.gameResources.getBlockMeta();
    for (const int liquid: {4, 16, 33}) {
        const std::string json = "{\"width\":4,\"height\":4,\"blocks\":[0,0,0,0,0,1,0,0,0,0,0,0,"
                + std::to_string(liquid) + "," + std::to_string(liquid) + ",1," + std::to_string(liquid) + "]}";
        Level level(std::vector<Uint8>(json.begin(), json.end()), false, blocks);
        LevelRenderData geometry(level, recording);
        geometry.generateFaces();
        auto baselineWater = geometry.getWater().getFaces();
        auto baselineWalls = geometry.getWalls().getFaces();
        auto baselineSprites = geometry.getSprites().getFaces();
        D6R_REQUIRE(!baselineWater.empty());
        float baselineWait = 0;
        const auto compare = [](const auto &expected, const FaceList &actual) {
            D6R_REQUIRE_EQ(expected.size(), actual.getFaces().size());
            for (Size index = 0; index < expected.size(); ++index)
                D6R_REQUIRE_EQ(expected[index].getCurrentTexture(), actual.getFaces()[index].getCurrentTexture());
        };
        for (unsigned tick = 1; tick <= 900; ++tick) {
            baselineWait += 1.0f / 90;
            if (baselineWait > .328f) {
                baselineWait = 0;
                for (auto &face: baselineWater) face.nextFrame();
                for (auto &face: baselineWalls) face.nextFrame();
                for (auto &face: baselineSprites) face.nextFrame();
            }
            geometry.update(1.0f / 90);
            if (tick == 89 || tick == 145 || tick == 300 || tick == 899) {
                level.raiseWater();
                geometry.generateWater();
                baselineWater.clear();
                for (const auto &face: geometry.getWater().getFaces())
                    baselineWater.emplace_back(face.getBlock()); // Original rebuilt faces start at zero.
            }
            compare(baselineWater, geometry.getWater());
            compare(baselineWalls, geometry.getWalls());
            compare(baselineSprites, geometry.getSprites());
        }
    }
}

D6R_TEST_CASE("PR87 submitted arena vertices retain Local Play basis through mirrored and retained snapshots") {
    char name[] = "duel6r-orientation-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot;
        std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recorder = std::make_unique<Test::RecordingRenderer>();
    auto &recording = *recorder;
    video.renderer = std::move(recorder);
    CanonicalWorldPresenter presenter(*application.service, application.gameResources);
    auto state = canonical(87, Network::Replication::Phase::ActiveRound);
    state.matchId = 1;
    state.settings.levels = {"levels/duel_16.json"};
    state.round = Network::Replication::RoundState{1, 1, state.settings.levels.front()};
    Network::Replication::PlayerState actor;
    actor.playerId = 101; actor.ownerParticipantId = 1; actor.life = 100;
    actor.positionX = 4 * 65536; actor.positionY = 3 * 65536;
    actor.heldWeapon = "pistol"; actor.visible = true; actor.displayName = "Upright";
    actor.air = static_cast<std::int64_t>(D6_MAX_AIR * 32768);
    actor.reloadRemaining = 65536; actor.reloadDuration = 2 * 65536;
    actor.activeBonus = "fast-reload"; actor.bonusRemaining = 3 * 65536; actor.bonusDuration = 6 * 65536;
    actor.width = 32768; actor.height = 65536;
    for (auto &indicator: actor.hudIndicators) indicator = {65536, 5 * 65536};
    state.players = {actor};
    state.messages.currentPlayerIndicators = {actor.playerId};
    presenter.setCanonicalLevels(state.settings.levels);
    Camera localCamera;
    localCamera.rotate(180.0f, 0, 0); // Player constructors establish this Local Play camera.
    const auto localView = Matrix::lookAt(localCamera.getPosition(), localCamera.getFront(), localCamera.getUp());
    const auto localOrigin = localView * Vector::ZERO;
    D6R_REQUIRE((localView * Vector::UNIT_X).x > localOrigin.x);
    D6R_REQUIRE((localView * Vector::UNIT_Y).y > localOrigin.y);
    std::vector<bool> normalWalls;
    for (const bool mirrored : {false, true}) {
        state.round->mirrored = mirrored;
        ++state.round->roundNumber;
        presenter.update(0, &state, {});
        D6R_REQUIRE(presenter.level);
        const auto &level = *presenter.level;
        unsigned asymmetricCells = 0;
        for (int y = 0; y < level.getHeight(); ++y) {
            for (int x = 0; x < level.getWidth(); ++x) {
                if (!mirrored) normalWalls.push_back(level.isWall(x, y, false));
                else {
                    D6R_REQUIRE_EQ(normalWalls[y * level.getWidth() + level.getWidth() - 1 - x],
                                   level.isWall(x, y, false));
                    asymmetricCells += normalWalls[y * level.getWidth() + x] != level.isWall(x, y, false);
                }
            }
        }
        if (mirrored) D6R_REQUIRE(asymmetricCells > 0); // A real X-mirror, not a flag-only fixture.
        const auto texture = presenter.skinFor(actor).getTexture();
        D6R_REQUIRE(texture);
        for (const auto phase : {Network::Replication::Phase::ActiveRound,
                                 Network::Replication::Phase::FinalSummary}) {
            state.phase = phase;
            if (phase == Network::Replication::Phase::FinalSummary)
                presenter.update(0, nullptr, {}); // Retain loaded arena while no fresh canonical state is supplied.
            for (const auto &size : {std::pair<int, int>{1280, 900}, {900, 1280}}) {
                recording.setProjectionMatrix(Matrix::orthographic(0, size.first, 0, size.second, -1, 1));
                recording.setModelMatrix(Matrix::IDENTITY);
                recording.quads.clear();
                recording.buffers.clear();
                D6R_REQUIRE(presenter.render(state, {}, {}, size.first, size.second));
                const auto body = std::find_if(recording.quads.begin(), recording.quads.end(),
                        [texture](const auto &draw) { return draw.material.getTexture() == texture; });
                D6R_REQUIRE(body != recording.quads.end());
                const auto matrix = body->projection * body->view * body->model;
                const Float32 aspect = static_cast<Float32>(size.first) / size.second;
                localCamera.setPosition(ArenaPresentation::cameraPosition(level.getWidth(), level.getHeight(),
                        aspect, video.getView().getFieldOfView()));
                const auto localProjection = Matrix::perspective(video.getView().getFieldOfView(), aspect,
                        video.getView().getNearClip(), video.getView().getFarClip());
                const auto localMatrix = localProjection * Matrix::lookAt(localCamera.getPosition(),
                        localCamera.getFront(), localCamera.getUp());
                for (const auto position: {Vector(0, 0, 0), Vector(1, 1, 1), Vector(4, 3, 0)}) {
                    const auto expected = localMatrix * position, actual = matrix * position;
                    D6R_REQUIRE_NEAR(expected.x, actual.x, 0.00001f);
                    D6R_REQUIRE_NEAR(expected.y, actual.y, 0.00001f);
                    D6R_REQUIRE_NEAR(expected.z, actual.z, 0.00001f);
                }
                D6R_REQUIRE(body->depthTest && body->depthWrite);
                const auto origin = matrix * Vector::ZERO;
                const auto right = matrix * Vector::UNIT_X;
                const auto up = matrix * Vector::UNIT_Y;
                D6R_REQUIRE(right.x > origin.x);
                D6R_REQUIRE(up.y > origin.y);
                D6R_REQUIRE(std::abs(right.y - origin.y) < 0.00001f);
                D6R_REQUIRE(std::abs(up.x - origin.x) < 0.00001f);
                auto signedArea = [](const auto &points) {
                    return (points[1].x - points[0].x) * (points[2].y - points[0].y)
                         - (points[1].y - points[0].y) * (points[2].x - points[0].x);
                };
                D6R_REQUIRE(signedArea(body->vertices) * signedArea(body->projected) > 0);
                D6R_REQUIRE(body->material.getColor() == Color::WHITE);
                D6R_REQUIRE(std::abs(signedArea(body->uv)) > 0);
                D6R_REQUIRE(!recording.buffers.empty());
                unsigned nonemptyBuffers = 0;
                for (const auto &buffer : recording.buffers) {
                    if (buffer.vertices.empty()) continue;
                    ++nonemptyBuffers;
                    D6R_REQUIRE_EQ(buffer.vertices.size(), buffer.projected.size());
                    for (unsigned i = 0; i < buffer.vertices.size(); ++i) {
                        const auto &vertex = buffer.vertices[i];
                        const auto expected = matrix * Vector(vertex.x, vertex.y, vertex.z);
                        D6R_REQUIRE(std::abs(expected.x - buffer.projected[i].x) < 0.00001f);
                        D6R_REQUIRE(std::abs(expected.y - buffer.projected[i].y) < 0.00001f);
                    }
                }
                D6R_REQUIRE(nonemptyBuffers > 0);
                for (unsigned i = 0; i < 4; ++i) {
                    for (unsigned j = 0; j < 4; ++j) {
                        if (body->vertices[i].y > body->vertices[j].y)
                            D6R_REQUIRE(body->projected[i].y > body->projected[j].y);
                        if (body->vertices[i].x > body->vertices[j].x)
                            D6R_REQUIRE(body->projected[i].x > body->projected[j].x);
                    }
                }
                // Name/ammunition backing is submitted above the actor, not beneath its feet.
                const auto label = std::find_if(recording.quads.begin(), recording.quads.end(), [](const auto &draw) {
                    return draw.material.getColor() == Color::BLUE
                        && std::abs(draw.vertices[1].y - draw.vertices[0].y - 0.3f) < 0.00001f;
                });
                D6R_REQUIRE(label != recording.quads.end());
                for (const auto color: {Color::GREEN, Color::BLUE, Color::MAGENTA}) {
                    const auto bar = std::find_if(recording.quads.begin(), recording.quads.end(), [&](const auto &draw) {
                        return draw.material.getColor() == color
                            && std::abs(draw.vertices[0].y - draw.vertices[1].y) < 0.1f;
                    });
                    D6R_REQUIRE(bar != recording.quads.end());
                    const auto horizontal = std::minmax_element(bar->vertices.begin(), bar->vertices.end(),
                            [](const auto &a, const auto &b) { return a.x < b.x; });
                    D6R_REQUIRE_NEAR(0.49f, horizontal.second->x - horizontal.first->x, 0.00001f);
                }
                const auto feet = matrix * Vector(4, 3, 0);
                for (const auto &vertex : label->projected) D6R_REQUIRE(vertex.y > feet.y);
                D6R_REQUIRE_EQ(actor.positionX, state.players.front().positionX);
                D6R_REQUIRE_EQ(actor.positionY, state.players.front().positionY);
                D6R_REQUIRE_EQ(mirrored, state.round->mirrored);
            }
        }
        // Accepted liquid is rendered as local tile faces, not a screen-space
        // blue rectangle. Surface flow and walls retain their depth/material.
        Network::Replication::WorldEntityState water;
        water.kind = Network::Replication::EntityKind::Water;
        state.entities = {water};
        for (const int height : {0, 1, 2}) {
            state.entities.front().primaryValue = height;
            state.round->waterType = LiquidKind::Blue;
            state.round->waterLevel = height;
            state.round->waterRaising = true;
            state.round->worldTime = 2 * 65536;
            presenter.update(0, &state, {});
            recording.quads.clear();
            recording.buffers.clear();
            D6R_REQUIRE(presenter.render(state, {}, {}, 900, 1280));
            const auto draw = std::find_if(recording.buffers.begin(), recording.buffers.end(), [](const auto &buffer) {
                return buffer.blend == BlendFunc::SrcColor;
            });
            D6R_REQUIRE(draw != recording.buffers.end());
            D6R_REQUIRE(draw->depthTest && !draw->depthWrite);
            D6R_REQUIRE_NEAR(2.0f, draw->globalTime, 0.00001f);
            D6R_REQUIRE(draw->material.getTexture() == application.gameResources.getBlockTextures());
            D6R_REQUIRE(!draw->material.isMasked());
            D6R_REQUIRE(std::any_of(draw->vertices.begin(), draw->vertices.end(), [height](const auto &vertex) {
                return vertex.y == height + 1 && vertex.z == 1;
            }));
            D6R_REQUIRE(std::none_of(recording.quads.begin(), recording.quads.end(), [](const auto &quad) {
                return quad.material.getColor() == Color(32, 96, 224, 128);
            }));
            D6R_REQUIRE_EQ(height, state.entities.front().primaryValue);
        }
        state.entities.clear();
    }
}

D6R_TEST_CASE("PR87 real canonical motion and timed water project through submitted presenter matrices") {
    using namespace std::chrono_literals;
    // The test owns this temporary trace and removes it even on assertion failure.
    const auto root = std::filesystem::temp_directory_path()
            / ("duel6r-pr87-motion-" + std::to_string(::getpid()));
    D6R_REQUIRE(std::filesystem::create_directory(root));
    struct Cleanup {
        std::filesystem::path root;
        pid_t child = -1;
        ~Cleanup() {
            if (child > 0) {
                ::kill(child, SIGKILL);
                while (::waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
            }
            std::error_code ignored;
            std::filesystem::remove_all(root, ignored);
        }
    } cleanup{root};
    const auto path = (root / "motion.trace").string();
    // No shell or environment mutation in the parent; env replaces only these
    // child settings. The headless producer never shares its Player ABI with GL4.
    std::vector<std::string> arguments{"env", std::string("D6R_TEST_FILTER=") + Test::CanonicalMotionProducer,
            "D6R_TEST_EXACT=1", "D6R_CANONICAL_MOTION_TRACE=" + path, D6R_CANONICAL_MOTION_TEST_PRODUCER};
    std::vector<char *> argv;
    for (auto &argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);
    D6R_REQUIRE_EQ(0, ::posix_spawnp(&cleanup.child, "env", nullptr, nullptr, argv.data(), environ));
    int status = 0;
    bool exited = false;
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto result = ::waitpid(cleanup.child, &status, WNOHANG);
        if (result == cleanup.child) { cleanup.child = -1; exited = true; break; }
        D6R_REQUIRE(result == 0 || (result < 0 && errno == EINTR));
        std::this_thread::sleep_for(10ms);
    }
    D6R_REQUIRE(exited && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    const auto samples = Test::readCanonicalMotionTrace(path);

    char name[] = "duel6r-pr87-motion-presenter-tests";
    char *appArguments[] = {name};
    Application application(1, appArguments);
    auto &video = application.service->getVideo();
    struct RestoreRenderer {
        std::unique_ptr<Renderer> &slot;
        std::unique_ptr<Renderer> original;
        ~RestoreRenderer() { slot = std::move(original); }
    } restore{video.renderer, std::move(video.renderer)};
    auto recorder = std::make_unique<Test::RecordingRenderer>();
    auto &recording = *recorder;
    video.renderer = std::move(recorder);
    CanonicalWorldPresenter presenter(*application.service, application.gameResources);
    presenter.setCanonicalLevels(samples.front().snapshot.state.settings.levels);
    recording.setProjectionMatrix(Matrix::orthographic(0, 1280, 0, 900, -1, 1));
    recording.setModelMatrix(Matrix::IDENTITY);
    struct Projection {
        Vector root;
        Float32 waterBottom, waterTop;
        Network::Replication::PlayerState actor;
        std::int64_t waterHeight;
        std::vector<std::pair<Int32, Int32>> wetCells;
    };
    std::map<std::string, Projection> projected;
    for (const auto &sample : samples) {
        const auto &state = sample.snapshot.state;
        const auto serialized = Network::Replication::serializeReplicationSnapshot(sample.snapshot);
        const auto actor = std::find_if(state.players.begin(), state.players.end(),
                [](const auto &value) { return value.playerId == 101; });
        D6R_REQUIRE(actor != state.players.end());
        presenter.update(0, &state, {});
        recording.quads.clear(); recording.buffers.clear();
        D6R_REQUIRE(presenter.render(state, {}, {}, 1280, 900));
        const auto texture = presenter.skinFor(*actor).getTexture();
        const auto x = static_cast<Float32>(actor->positionX) / 65536;
        const auto y = static_cast<Float32>(actor->positionY) / 65536;
        const auto body = std::find_if(recording.quads.begin(), recording.quads.end(), [&](const auto &draw) {
            return draw.material.getTexture() == texture
                && std::any_of(draw.vertices.begin(), draw.vertices.end(), [&](const auto &vertex) {
                    return vertex.x == x && vertex.y == y;
                });
        });
        D6R_REQUIRE(body != recording.quads.end());
        const auto corner = std::find_if(body->vertices.begin(), body->vertices.end(), [&](const auto &vertex) {
            return vertex.x == x && vertex.y == y;
        });
        const auto bodyRoot = body->projected[std::distance(body->vertices.begin(), corner)];
        const auto matrix = body->projection * body->view * body->model;
        const auto expected = matrix * Vector(x, y, corner->z);
        D6R_REQUIRE_NEAR(expected.x, bodyRoot.x, 0.00001f);
        D6R_REQUIRE_NEAR(expected.y, bodyRoot.y, 0.00001f);
        const auto water = std::find_if(state.entities.begin(), state.entities.end(), [](const auto &entity) {
            return entity.kind == Network::Replication::EntityKind::Water;
        });
        D6R_REQUIRE(water != state.entities.end());
        const auto waterDraw = std::find_if(recording.buffers.begin(), recording.buffers.end(), [](const auto &draw) {
            return draw.blend == BlendFunc::SrcColor;
        });
        D6R_REQUIRE(waterDraw != recording.buffers.end());
        D6R_REQUIRE(waterDraw->depthTest && !waterDraw->depthWrite);
        const auto bounds = std::minmax_element(waterDraw->vertices.begin(), waterDraw->vertices.end(),
                [](const auto &a, const auto &b) { return a.y < b.y; });
        // Shipped maps may have a solid bottom row and pre-existing liquid.
        // Compare the accepted overlay against actual local level geometry,
        // not the former rectangle that painted through the floor.
        Level localLevel(state.round->level, state.round->mirrored, application.gameResources.getBlockMeta());
        while (localLevel.getWaterLevel() < state.round->waterLevel) localLevel.raiseWater();
        LevelRenderData localGeometry(localLevel, recording);
        localGeometry.generateFaces();
        const auto &expectedVertices = localGeometry.getWater().getVertexes();
        D6R_REQUIRE_EQ(expectedVertices.size(), waterDraw->vertices.size());
        for (std::size_t index = 0; index < expectedVertices.size(); ++index) {
            const auto &expectedVertex = expectedVertices[index], &actualVertex = waterDraw->vertices[index];
            D6R_REQUIRE_EQ(expectedVertex.x, actualVertex.x);
            D6R_REQUIRE_EQ(expectedVertex.y, actualVertex.y);
            D6R_REQUIRE_EQ(expectedVertex.z, actualVertex.z);
        }
        D6R_REQUIRE_NEAR(static_cast<Float32>(state.round->worldTime) / 65536,
                         waterDraw->globalTime, 0.00001f);
        std::vector<std::pair<Int32, Int32>> wetCells;
        for (Int32 row = 0; row < localLevel.getHeight(); ++row)
            for (Int32 column = 0; column < localLevel.getWidth(); ++column)
                if (localLevel.isWater(column, row)) wetCells.emplace_back(column, row);
        D6R_REQUIRE(projected.emplace(sample.name, Projection{bodyRoot, bounds.first->y, bounds.second->y,
                                                             *actor, water->primaryValue, std::move(wetCells)}).second);
        D6R_REQUIRE(serialized == Network::Replication::serializeReplicationSnapshot(sample.snapshot));
    }
    const auto &rightBefore = projected.at("right-before"), &rightAfter = projected.at("right-after");
    D6R_REQUIRE(rightAfter.actor.positionX > rightBefore.actor.positionX);
    D6R_REQUIRE(rightAfter.root.x > rightBefore.root.x);
    const auto &jumpBefore = projected.at("jump-before"), &jumpAfter = projected.at("jump-after");
    D6R_REQUIRE(jumpAfter.actor.positionY > jumpBefore.actor.positionY);
    D6R_REQUIRE(jumpAfter.root.y > jumpBefore.root.y);
    const auto &fallBefore = projected.at("fall-before"), &fallAfter = projected.at("fall-after");
    D6R_REQUIRE(fallAfter.actor.positionY < fallBefore.actor.positionY);
    D6R_REQUIRE(fallAfter.root.y < fallBefore.root.y);
    const auto &waterBefore = projected.at("water-before"), &waterAfter = projected.at("water-after");
    D6R_REQUIRE_EQ(waterBefore.waterHeight + 1, waterAfter.waterHeight);
    // Higher pre-existing pools can keep the overall maximum unchanged. The
    // actual rise must add at least one wet tile in the newly accepted row.
    D6R_REQUIRE(std::any_of(waterAfter.wetCells.begin(), waterAfter.wetCells.end(), [&](const auto &cell) {
        return cell.second == waterAfter.waterHeight
            && std::find(waterBefore.wetCells.begin(), waterBefore.wetCells.end(), cell) == waterBefore.wetCells.end();
    }));
    D6R_REQUIRE_NEAR(waterBefore.waterBottom, waterAfter.waterBottom, 0.00001f);
}

namespace {
    enum class LobbyReadinessCase { Initial, Following, Mixed };

    void verifyLobbyAdmissionReadiness(bool dedicated, LobbyReadinessCase scenario) {
        using namespace std::chrono_literals;
        using Journey = Client::NetworkJourney;
        namespace fs = std::filesystem;
        const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
        const auto root = fs::temp_directory_path() / ("d6r-227-" + std::to_string(endpoint.port));
        D6R_REQUIRE(fs::create_directory(root));
        struct RemoveRoot {
            fs::path path;
            ~RemoveRoot() { std::error_code ignored; fs::remove_all(path, ignored); }
        } removeRoot{root};
        fs::permissions(root, fs::perms::owner_all);
        fs::create_directory(root / "data");
        fs::create_directory(root / "levels");
        for (const auto *file: {"blocks.json", "config.script"})
            fs::copy_file(fs::path(D6R_TEST_RESOURCE_DIR) / "data" / file, root / "data" / file);
        {
            std::ofstream level(root / "levels/readiness.json");
            level << R"({"width":6,"height":4,"blocks":[1,1,1,1,1,1,1,0,0,0,0,1,1,0,0,0,0,1,1,1,1,1,1,1],"elevators":[]})";
            D6R_REQUIRE(level.good());
        }

        ReviewMenuFixture fixture;
        auto &host = fixture.menu.runtime;
        Client::NetworkSessionRuntime guest, newcomer;
        Network::HostComposition::Setup setup;
        setup.localPlayerNames = {"Host"};
        setup.localPlayerAppearances.resize(1);
        setup.fixedLevel = "levels/readiness.json";
        setup.roundLimit = 1;
        setup.quickLiquid = true;
        const auto pump = [&](auto timeout, auto predicate) {
            return pumpRuntimes(host, guest, newcomer, timeout, predicate);
        };
        const auto lobbyCount = [](const auto &snapshot, std::size_t count) {
            return snapshot.journey == Journey::Lobby && snapshot.canonical
                   && snapshot.canonical->participants.size() == count;
        };
        const auto hasReadiness = [](const auto &snapshot, auto participantId, bool ready) {
            return snapshot.canonical && std::any_of(snapshot.canonical->participants.begin(),
                    snapshot.canonical->participants.end(), [&](const auto &participant) {
                        return participant.participantId == participantId && participant.ready == ready;
                    });
        };

#if defined(__linux__) && defined(D6R_DEDICATED_SERVICE)
        std::atomic<bool> stop{false};
        std::ostringstream serverOutput;
        std::future<int> service;
        struct StopService {
            std::atomic<bool> &stop;
            std::future<int> &service;
            ~StopService() { stop = true; if (service.valid()) service.wait(); }
        } stopService{stop, service};
        if (dedicated) {
            Server::ServerConfig config;
            config.dedicated = config.transportEnabled = true;
            config.localPlayers = 0;
            config.listenEndpoint = endpoint;
            config.resourcePath = root.string();
            config.readinessSocket = (root / "ready.sock").string();
            Server::AdmissionRuntimeDependencies dependencies;
            dependencies.cancelled = [&] { return stop.load(); };
            dependencies.authoritativeRuntimeFactory = [](const auto &settings, const auto &roster, const auto &content) {
                return Server::Authoritative::CanonicalMatchRuntime::createDependencies(settings, roster, content);
            };
            service = std::async(std::launch::async, [&, config, dependencies] {
                return Server::HeadlessServer(config, dependencies).run(serverOutput);
            });
            D6R_REQUIRE(pump(10s, [&] { return Server::DedicatedReadiness::check(config.readinessSocket); }));
            D6R_REQUIRE(host.join(endpoint, root.string(), {player("Host")}));
        } else
#endif
        {
            D6R_REQUIRE(!dedicated);
            D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, root.string(), setup, {player("Host")}));
        }
        D6R_REQUIRE(pump(10s, [&] { return lobbyCount(host.snapshot(), 1) && host.snapshot().host; }));
        if (dedicated) D6R_REQUIRE(host.updateHostSetup(setup));
        D6R_REQUIRE(pump(5s, [&] {
            const auto snapshot = host.snapshot();
            return lobbyCount(snapshot, 1) && snapshot.canonical->settings.quickLiquid
                && snapshot.canonical->settings.roundLimit == 1;
        }));

        const auto hostId = host.snapshot().localParticipantId;
        host.setReady(true);
        D6R_REQUIRE(pump(5s, [&] { return participantReady(host.snapshot(), hostId); }));
        D6R_REQUIRE(guest.join(endpoint, root.string(), {player("Original guest")}));
        D6R_REQUIRE(pump(10s, [&] { return lobbyCount(host.snapshot(), 2) && lobbyCount(guest.snapshot(), 2); }));
        const auto guestId = guest.snapshot().localParticipantId;
        for (const auto *peer: {&host, &guest}) {
            const auto snapshot = peer->snapshot();
            D6R_REQUIRE(hasReadiness(snapshot, hostId, true));
            D6R_REQUIRE(hasReadiness(snapshot, guestId, false));
        }

        const auto admitNewcomer = [&] {
            D6R_REQUIRE(newcomer.join(endpoint, root.string(), {player("Newcomer")}));
            D6R_REQUIRE(pump(10s, [&] {
                return lobbyCount(host.snapshot(), 3) && lobbyCount(guest.snapshot(), 3)
                       && lobbyCount(newcomer.snapshot(), 3);
            }));
            const auto newcomerId = newcomer.snapshot().localParticipantId;
            D6R_REQUIRE(newcomerId && newcomerId != hostId && newcomerId != guestId);
            return newcomerId;
        };
        const auto endSession = [&] {
            host.endSession();
            D6R_REQUIRE(pump(5s, [&] {
                return host.snapshot().journey == Journey::Inactive && guest.snapshot().journey == Journey::HostEnded
                    && newcomer.snapshot().journey == Journey::HostEnded;
            }));
#if defined(__linux__) && defined(D6R_DEDICATED_SERVICE)
            if (dedicated) {
                stop = true;
                D6R_REQUIRE(service.wait_for(5s) == std::future_status::ready);
                D6R_REQUIRE_EQ(0, service.get());
            }
#endif
        };
        if (scenario == LobbyReadinessCase::Mixed) {
            const auto allConnected = [](const auto &snapshot) {
                return snapshot.canonical && std::all_of(snapshot.canonical->participants.begin(),
                        snapshot.canonical->participants.end(), [](const auto &participant) {
                            return participant.connection == Network::Replication::ConnectionState::Connected;
                        });
            };
            D6R_REQUIRE(allConnected(host.snapshot()) && allConnected(guest.snapshot()));
            const auto newcomerId = admitNewcomer(); // The incumbent guest has not voted Ready.
            for (const auto *peer: {&host, &guest, &newcomer}) {
                const auto snapshot = peer->snapshot();
                D6R_REQUIRE(allConnected(snapshot));
                D6R_REQUIRE(hasReadiness(snapshot, hostId, true));
                D6R_REQUIRE(hasReadiness(snapshot, guestId, false));
                D6R_REQUIRE(hasReadiness(snapshot, newcomerId, false));
            }
            endSession();
            return;
        }

        const auto waitForTwoReady = [&] {
            D6R_REQUIRE(pump(5s, [&] {
                for (const auto *peer: {&host, &guest}) {
                    const auto snapshot = peer->snapshot();
                    if (!lobbyCount(snapshot, 2) || !hasReadiness(snapshot, hostId, true)
                        || !hasReadiness(snapshot, guestId, true)) return false;
                }
                return true;
            }));
        };
        // The host's vote is already confirmed; no duplicate may arrive after admission.
        guest.setReady(true);
        waitForTwoReady();
        std::uint64_t priorMatch = 0;
        if (scenario == LobbyReadinessCase::Following) {
            host.startMatch();
            D6R_REQUIRE(pump(45s, [&] {
                return host.snapshot().journey == Journey::Summary && guest.snapshot().journey == Journey::Summary;
            }));
            D6R_REQUIRE_EQ(std::string("Completed"), host.snapshot().canonical->result.state);
            priorMatch = host.snapshot().canonical->matchId;
            host.returnToLobby();
            D6R_REQUIRE(pump(5s, [&] {
                for (const auto *peer: {&host, &guest}) {
                    const auto snapshot = peer->snapshot();
                    if (!lobbyCount(snapshot, 2) || !everyParticipantReady(snapshot, false)) return false;
                }
                return true;
            }));
            host.setReady(true);
            guest.setReady(true);
            waitForTwoReady();
        }

        const auto newcomerId = admitNewcomer();
        for (const auto *peer: {&host, &guest, &newcomer}) {
            const auto snapshot = peer->snapshot();
            D6R_REQUIRE(hasReadiness(snapshot, hostId, true) && hasReadiness(snapshot, guestId, true));
            D6R_REQUIRE(hasReadiness(snapshot, newcomerId, false));
        }
        const auto lobby = host.snapshot();
        const auto &participants = lobby.canonical->participants;
        const auto added = std::find_if(participants.begin(), participants.end(), [&](const auto &p) {
            return p.participantId == newcomerId;
        });
        D6R_REQUIRE(added != participants.end());
        std::string reason;
        D6R_REQUIRE(!fixture.menu.startEligible(lobby, reason));
        D6R_REQUIRE_EQ("Waiting for Guest " + std::to_string(added - participants.begin() + 1)
                       + " to be ready.", reason);
        host.startMatch(); // Exercise the server guard as well as the menu guard.
        D6R_REQUIRE(!pump(250ms, [&] { return host.snapshot().journey != Journey::Lobby; }));

        newcomer.setReady(true);
        D6R_REQUIRE(pump(5s, [&] {
            return everyParticipantReady(host.snapshot(), true) && everyParticipantReady(guest.snapshot(), true)
                && everyParticipantReady(newcomer.snapshot(), true);
        }));
        D6R_REQUIRE(fixture.menu.startEligible(host.snapshot(), reason));
        host.startMatch();
        D6R_REQUIRE(pump(10s, [&] {
            for (const auto *peer: {&host, &guest, &newcomer}) {
                const auto snapshot = peer->snapshot();
                if (snapshot.journey != Journey::Match || !snapshot.canonical
                    || snapshot.canonical->matchId == priorMatch) return false;
            }
            return true;
        }));

        endSession();
    }
}

D6R_TEST_CASE("issue-227 player-hosted initial and following lobby admission preserve readiness") {
    verifyLobbyAdmissionReadiness(false, LobbyReadinessCase::Initial);
    verifyLobbyAdmissionReadiness(false, LobbyReadinessCase::Following);
}

D6R_TEST_CASE("issue-227 player-hosted admission preserves mixed lobby readiness") {
    verifyLobbyAdmissionReadiness(false, LobbyReadinessCase::Mixed);
}

#if defined(__linux__) && defined(D6R_DEDICATED_SERVICE)
D6R_TEST_CASE("issue-227 dedicated initial and following lobby admission preserve readiness") {
    verifyLobbyAdmissionReadiness(true, LobbyReadinessCase::Initial);
    verifyLobbyAdmissionReadiness(true, LobbyReadinessCase::Following);
}

D6R_TEST_CASE("issue-227 dedicated admission preserves mixed lobby readiness") {
    verifyLobbyAdmissionReadiness(true, LobbyReadinessCase::Mixed);
}

D6R_TEST_CASE("issue-239 direct dedicated Guest sees endpoint in live lobby title strip") {
    using namespace std::chrono_literals;
    using Journey = Client::NetworkJourney;
    namespace fs = std::filesystem;
    const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
    const auto root = fs::temp_directory_path() / ("d6r-239-" + std::to_string(endpoint.port));
    D6R_REQUIRE(fs::create_directory(root));
    struct RemoveRoot {
        fs::path path;
        ~RemoveRoot() { std::error_code ignored; fs::remove_all(path, ignored); }
    } removeRoot{root};
    fs::permissions(root, fs::perms::owner_all);

    ReviewMenuFixture f; // 850x700 logical and client dimensions.
    auto &menu = f.menu;
    Client::NetworkSessionRuntime controller;
    Server::ServerConfig config;
    config.dedicated = config.transportEnabled = true;
    config.localPlayers = 0;
    config.listenEndpoint = endpoint;
    config.resourcePath = D6R_TEST_RESOURCE_DIR;
    config.readinessSocket = (root / "ready.sock").string();
    std::atomic<bool> stop{false};
    Server::AdmissionRuntimeDependencies dependencies;
    dependencies.cancelled = [&] { return stop.load(); };
    std::ostringstream serverOutput;
    auto service = std::async(std::launch::async, [&] {
        return Server::HeadlessServer(config, dependencies).run(serverOutput);
    });
    struct StopService {
        std::atomic<bool> &stop;
        std::future<int> &service;
        ~StopService() { stop = true; service.wait(); }
    } stopService{stop, service};
    const auto waitFor = [&](auto predicate) {
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while (!predicate() && std::chrono::steady_clock::now() < deadline) {
            controller.update();
            menu.update(.005f);
            std::this_thread::sleep_for(5ms);
        }
        return predicate();
    };
    D6R_REQUIRE(waitFor([&] { return Server::DedicatedReadiness::check(config.readinessSocket); }));
    D6R_REQUIRE(controller.join(endpoint, config.resourcePath, {player("Controller")}));
    D6R_REQUIRE(waitFor([&] { return controller.snapshot().journey == Journey::Lobby; }));
    const auto incumbent = controller.snapshot();
    D6R_REQUIRE(incumbent.host && incumbent.publicSession && incumbent.canonical);
    D6R_REQUIRE_EQ(std::size_t(1), incumbent.canonical->participants.size());

    menu.enterDirectSetup();
    menu.address = endpoint.host;
    menu.port = std::to_string(endpoint.port);
    f.draw();
    D6R_REQUIRE(f.text("Connect"));
    f.click(425, 98);
    f.click(425, 98, false);
    D6R_REQUIRE(waitFor([&] { return menu.runtime.snapshot().journey == Journey::Lobby; }));
    const auto guest = menu.runtime.snapshot();
    D6R_REQUIRE(!guest.host && guest.publicSession && guest.localParticipantId && guest.canonical);
    D6R_REQUIRE_EQ(incumbent.localParticipantId, guest.canonical->hostParticipantId);
    D6R_REQUIRE(guest.localParticipantId != guest.canonical->hostParticipantId && !guest.canonical->result.available);
    D6R_REQUIRE_EQ(std::size_t(2), guest.canonical->participants.size());
    D6R_REQUIRE_EQ(endpoint.host, guest.endpoint.host);
    D6R_REQUIRE_EQ(endpoint.port, guest.endpoint.port);

    f.draw();
    const auto &title = reviewTextQuad(f, "NETWORK LOBBY");
    const std::string confirmedEndpoint = guest.endpoint.host + ':' + std::to_string(guest.endpoint.port);
    const Test::RecordingRenderer::Quad *endpointQuad = nullptr;
    for (const auto &quad: f.recorder.quads)
        for (const auto &entry: f.font.fontCache.entryList)
            if (entry.texture == quad.material.getTexture() && entry.text.find(confirmedEndpoint) != std::string::npos) {
                D6R_REQUIRE(endpointQuad == nullptr);
                endpointQuad = &quad;
            }
    D6R_REQUIRE(endpointQuad != nullptr);
    D6R_REQUIRE_EQ(title.vertices[0].y, endpointQuad->vertices[0].y);
    D6R_REQUIRE(title.vertices[2].x < endpointQuad->vertices[0].x);
    D6R_REQUIRE(endpointQuad->vertices[2].x >= 810 && endpointQuad->vertices[2].x <= 824);

    const auto lobbyPanel = [&](const std::string &heading, int left, int right) -> const Test::RecordingRenderer::Quad & {
        const auto &text = reviewTextQuad(f, heading);
        const auto panel = std::find_if(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &quad) {
            return quad.material.getTexture() == Texture{} && quad.material.getColor() == Color(192)
                && quad.vertices[0].x == left && quad.vertices[2].x == right
                && quad.vertices[0].y < text.vertices[0].y && quad.vertices[2].y == text.vertices[0].y + 18;
        });
        D6R_REQUIRE(panel != f.recorder.quads.end());
        return *panel;
    };
    const auto &participants = lobbyPanel("PARTICIPANTS", 40, 566);
    const auto &settings = lobbyPanel("HOST MATCH SETTINGS", 578, 816);
    const auto &roster = lobbyPanel("PLAYERS AND CONTROLS", 40, 566);
    D6R_REQUIRE(participants.vertices[2].y - participants.vertices[0].y > 84);
    D6R_REQUIRE(settings.vertices[2].y - settings.vertices[0].y > 286);
    D6R_REQUIRE_EQ(participants.vertices[2].y, settings.vertices[2].y);
    D6R_REQUIRE_EQ(196.0f, roster.vertices[0].y);
    D6R_REQUIRE_EQ(384.0f, roster.vertices[2].y);
    D6R_REQUIRE_EQ(roster.vertices[0].y, settings.vertices[0].y);
    D6R_REQUIRE(roster.vertices[2].y < participants.vertices[0].y);

    const auto &guidance = reviewTextQuad(f, "The host controls this session. It ends when the host leaves.");
    const auto &readOnly = reviewTextQuad(f, "Host settings and authoritative roster order are read-only.");
    const auto &leave = reviewTextQuad(f, "Leave session");
    D6R_REQUIRE(guidance.vertices[0].y >= participants.vertices[2].y && guidance.vertices[0].y >= settings.vertices[2].y
                && guidance.vertices[2].y <= title.vertices[0].y && guidance.vertices[2].x <= 824);
    D6R_REQUIRE(readOnly.vertices[2].y <= roster.vertices[0].y && readOnly.vertices[0].y > leave.vertices[2].y);
    D6R_REQUIRE(leave.vertices[0].x >= 645 && leave.vertices[0].y >= 54
                && leave.vertices[2].x <= 820 && leave.vertices[2].y <= 78);
}
#endif

D6R_TEST_CASE("NET-SOLO actual hosted Start works in all modes and host-only following lobby starts again") {
    using namespace std::chrono_literals;
    const auto started = std::chrono::steady_clock::now();
    const auto trace = [&](const std::string &mode, const char *phase) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started).count();
        // Fixed phase markers only: flush before each potentially blocking
        // action/wait, so the unchanged90s outer budget retains its last phase.
        std::cerr << "NET-SOLO elapsed_ms=" << elapsed << " mode=" << mode
                  << " phase=" << phase << std::endl;
    };
    trace("all", "case-begin");
    const auto root = std::filesystem::temp_directory_path()
        / ("duel6r-solo-start-" + std::to_string(::getpid()));
    D6R_REQUIRE(std::filesystem::create_directory(root));
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
    } cleanup{root};
    std::filesystem::create_directory(root / "data");
    std::filesystem::create_directory(root / "levels");
    for (const auto *file: {"blocks.json", "config.script"})
        std::filesystem::copy_file(std::filesystem::path(D6R_TEST_RESOURCE_DIR) / "data" / file, root / "data" / file);
    {
        std::ofstream level(root / "levels/solo.json");
        level << R"({"width":6,"height":4,"blocks":[1,1,1,1,1,1,1,0,0,0,0,1,1,0,0,0,0,1,1,1,1,1,1,1],"elevators":[]})";
        D6R_REQUIRE(level.good());
    }
    for (const std::string mode: {"Deathmatch", "Predator", "Team deathmatch"}) {
        Client::NetworkSessionRuntime host, unused, other;
        Network::HostComposition::Setup setup;
        setup.localPlayerNames = {"Solo host"}; setup.mode = mode;
        setup.teamCount = mode == "Team deathmatch" ? 2 : 0;
        setup.fixedLevel = "levels/solo.json"; setup.roundLimit = 1; setup.quickLiquid = true;
        trace(mode, "start-host");
        D6R_REQUIRE(host.startHost({"127.0.0.1", unusedLoopbackPort()}, D6R_RUNTIME_TEST_SERVER,
            root.string(), setup, {player("Solo host")}));
        trace(mode, "wait-lobby");
        D6R_REQUIRE(pumpRuntimes(host, unused, other, 10s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
        D6R_REQUIRE(!everyParticipantReady(host.snapshot(), true));
        trace(mode, "set-ready");
        host.setReady(true);
        trace(mode, "wait-ready");
        D6R_REQUIRE(pumpRuntimes(host, unused, other, 5s, [&] { return everyParticipantReady(host.snapshot(), true); }));
        trace(mode, "start-match");
        host.startMatch();
        trace(mode, "wait-active-round");
        D6R_REQUIRE(pumpRuntimes(host, unused, other, 5s, [&] {
            const auto snapshot = host.snapshot();
            return snapshot.journey == Client::NetworkJourney::Match && snapshot.canonical
                && snapshot.canonical->phase == Network::Replication::Phase::ActiveRound
                && snapshot.canonical->participants.size() == 1 && snapshot.canonical->players.size() == 1
                && snapshot.canonical->settings.mode == mode && !snapshot.canonical->result.available;
        }));
        trace(mode, "active-round");
        const auto firstMatch = host.snapshot().canonical->matchId;
        if (mode == "Deathmatch") {
            trace(mode, "wait-natural-summary");
            D6R_REQUIRE(pumpRuntimes(host, unused, other, 90s, [&] { return host.snapshot().journey == Client::NetworkJourney::Summary; }));
            D6R_REQUIRE(host.snapshot().canonical->result.available);
            D6R_REQUIRE(host.snapshot().canonical->score.winner.noWinner);
            trace(mode, "return-to-lobby");
            host.returnToLobby();
            trace(mode, "wait-return-lobby");
            D6R_REQUIRE(pumpRuntimes(host, unused, other, 5s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
            D6R_REQUIRE(everyParticipantReady(host.snapshot(), false));
            trace(mode, "restart-set-ready");
            host.setReady(true);
            trace(mode, "restart-wait-ready");
            D6R_REQUIRE(pumpRuntimes(host, unused, other, 5s, [&] { return everyParticipantReady(host.snapshot(), true); }));
            trace(mode, "restart-start-match");
            host.startMatch();
            trace(mode, "restart-wait-active");
            D6R_REQUIRE(pumpRuntimes(host, unused, other, 5s, [&] {
                const auto snapshot = host.snapshot();
                return snapshot.journey == Client::NetworkJourney::Match && snapshot.canonical
                    && snapshot.canonical->matchId != firstMatch && !snapshot.canonical->result.available
                    && snapshot.canonical->participants.size() == 1 && snapshot.canonical->players.size() == 1;
            }));
        }
        trace(mode, "end-session");
        host.endSession();
        trace(mode, "wait-inactive");
        D6R_REQUIRE(pumpRuntimes(host, unused, other, 5s, [&] { return host.snapshot().journey == Client::NetworkJourney::Inactive; }));
        D6R_REQUIRE(host.supervisor->snapshot().cleanupComplete);
        trace(mode, "cleanup-complete");
    }
    trace("all", "case-complete");
}

D6R_TEST_CASE("PR83 real runtime End from naturally completed final summary drains and discards result") {
    using namespace std::chrono_literals;
    // Independent temporary gameplay content, never changes a supplied bundle.
    // The tester owns cleanup, including assertion-failure unwinding.
    const auto root = std::filesystem::temp_directory_path()
            / ("duel6r-pr83-final-" + std::to_string(::getpid()));
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
    };
    D6R_REQUIRE(std::filesystem::create_directory(root));
    Cleanup cleanup{root};
    std::filesystem::create_directory(root / "data");
    std::filesystem::create_directory(root / "levels");
    for (const auto *file : {"blocks.json", "config.script"})
        std::filesystem::copy_file(std::filesystem::path(D6R_TEST_RESOURCE_DIR) / "data" / file,
                                   root / "data" / file);
    {
        std::ofstream level(root / "levels/end.json");
        level << R"({"width":6,"height":4,"blocks":[1,1,1,1,1,1,1,0,0,0,0,1,1,0,0,0,0,1,1,1,1,1,1,1],"elevators":[]})";
        D6R_REQUIRE(level.good());
    }
    Client::NetworkSessionRuntime host, guest, unused;
    const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
    Network::HostComposition::Setup setup;
    setup.localPlayerNames = {"Host"}; setup.fixedLevel = "levels/end.json";
    setup.roundLimit = 1; setup.quickLiquid = true;
    D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, root.string(), setup, {player("Host")}));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    D6R_REQUIRE(guest.join(endpoint, root.string(), {player("Guest")}));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
        return guest.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    host.setReady(true); guest.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] { return everyParticipantReady(host.snapshot(), true); }));
    host.startMatch();
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 90s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Summary
               && guest.snapshot().journey == Client::NetworkJourney::Summary;
    }));
    D6R_REQUIRE(host.snapshot().canonical->result.available);
    D6R_REQUIRE_EQ(std::string("Completed"), host.snapshot().canonical->result.state);
    host.endSession();
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Inactive
               && guest.snapshot().journey == Client::NetworkJourney::HostEnded;
    }));
    D6R_REQUIRE(!host.snapshot().canonical);
    D6R_REQUIRE(host.supervisor->snapshot().cleanupComplete);
}

D6R_TEST_CASE("Shared final and retained overlays render the arena and restore effect frames before client pixel actions") {
    ReviewMenuFixture fixture;
    auto &menu = fixture.menu;
    namespace R = Network::Replication;
    auto state = canonical(91, R::Phase::FinalSummary);
    state.matchId = 5; state.round = R::RoundState{7, 1, "levels/duel_01.json"};
    state.settings.levels = {state.round->level};
    menu.worldPresenter.setCanonicalLevels(state.settings.levels);
    static const AnimationEntry animation[] = {0, 50, 1, 50, -1, 0};
    const auto texture = fixture.application.gameResources.getBurningTexture();
    Sprite original(animation, texture);
    original.setPosition(Vector(3.25f, 4.5f), 0.78f).setSize(Vector(1.6f, 1.6f))
        .setZRotation(0.25f, Vector(0.5f, 0.5f)).setOrientation(Orientation::Right)
        .setBlendFunc(BlendFunc::SrcColor).setFrame(2);
    R::ContinuingEffectState effect{17, "tree-burning", 0, 0, 30};
    effect.visual = original.visualState();
    state.effects = {effect};
    menu.runtime.current.canonical = state;
    menu.runtime.current.host = false;
    menu.worldPresenter.update(0, &state, {}, true);
    Test::RecordingRenderer expected;
    original.render(expected);
    D6R_REQUIRE_EQ(1u, expected.quads.size());
    for (const auto journey: {Client::NetworkJourney::Summary, Client::NetworkJourney::Reconnecting,
                             Client::NetworkJourney::HostEnded}) {
        menu.runtime.current.journey = journey;
        fixture.recorder.buffers.clear(); fixture.draw();
        D6R_REQUIRE(!fixture.recorder.buffers.empty()); // Real retained arena, never the menu canvas.
        const auto drawn = std::find_if(fixture.recorder.quads.begin(), fixture.recorder.quads.end(),
            [&](const auto &quad) { return quad.material.getTexture() == texture; });
        D6R_REQUIRE(drawn != fixture.recorder.quads.end());
        D6R_REQUIRE(drawn->blend == expected.quads.front().blend);
        for (unsigned i = 0; i < 4; ++i) {
            D6R_REQUIRE_NEAR(expected.quads.front().vertices[i].x, drawn->vertices[i].x, 0.0001f);
            D6R_REQUIRE_NEAR(expected.quads.front().vertices[i].y, drawn->vertices[i].y, 0.0001f);
            D6R_REQUIRE_NEAR(expected.quads.front().uv[i].z, drawn->uv[i].z, 0.0001f);
        }
        D6R_REQUIRE(fixture.text("End of Game"));
        D6R_REQUIRE(!fixture.text("Match is running"));
    }
    for (const auto size: {std::pair{850, 700}, std::pair{1280, 720}, std::pair{1280, 900},
                          std::pair{1920, 1080}}) {
        fixture.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        menu.runtime.current.journey = Client::NetworkJourney::Summary;
        for (const bool host: {true, false}) {
            menu.runtime.current.host = host;
            menu.confirmation = NetworkMenu::Confirmation::None;
            const auto plan = menu.finalSummaryPlan(menu.runtime.snapshot());
            D6R_REQUIRE_EQ(host ? 2u : 1u, plan.actions.size());
            const auto action = plan.actions.back().bounds; // Moved End session / Leave.
            D6R_REQUIRE_EQ(size.second - 56, action.y);
            fixture.draw();
            D6R_REQUIRE(std::any_of(fixture.recorder.quads.begin(), fixture.recorder.quads.end(), [&](const auto &q) {
                return q.material.getTexture() == Texture{} && q.material.getColor() == Color(192)
                        && q.vertices[0].x == action.x && q.vertices[0].y == size.second - action.y - action.height
                        && q.vertices[2].x == action.x + action.width && q.vertices[2].y == size.second - action.y;
            }));
            fixture.click(action.x + 5, size.second - action.y + 112 - 5);
            fixture.click(action.x + 5, size.second - action.y + 112 - 5, false);
            D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::None);
            menu.mouseButtonEvent(MouseButtonEvent(action.x + 5, size.second - action.y - 5,
                SysEvent::MouseButton::LEFT, SysEvent::ButtonState::PRESSED, false));
            D6R_REQUIRE(menu.confirmation == (host ? NetworkMenu::Confirmation::End : NetworkMenu::Confirmation::Leave));
            fixture.recorder.buffers.clear(); fixture.draw();
            D6R_REQUIRE(!fixture.recorder.buffers.empty());
            D6R_REQUIRE(fixture.text("End of Game"));
            menu.keyEvent(KeyPressEvent(SDLK_ESCAPE, SysEvent::ButtonState::PRESSED, 0));
            D6R_REQUIRE(menu.confirmation == NetworkMenu::Confirmation::None);
            D6R_REQUIRE(menu.runtime.snapshot().journey == Client::NetworkJourney::Summary);
            const auto restored = menu.finalSummaryPlan(menu.runtime.snapshot());
            D6R_REQUIRE_EQ(action.x, restored.actions.back().bounds.x);
            D6R_REQUIRE_EQ(action.y, restored.actions.back().bounds.y);
        }
    }
}

D6R_TEST_CASE("Shared arena absent exploded bodies stay absent while rings and translucent living bodies render") {
    ReviewMenuFixture f;
    auto state = canonical(91, Network::Replication::Phase::ActiveRound);
    state.matchId = 5; state.round = Network::Replication::RoundState{7, 1, "levels/duel_01.json"};
    state.settings.levels = {state.round->level};
    f.menu.worldPresenter.setCanonicalLevels({state.round->level});
    Network::Replication::PlayerState player;
    player.playerId = 101; player.visible = false;
    player.lifeState = Network::Replication::LifeState::Dead;
    state.players = {player};
    Network::Replication::ContinuingEffectState ring{17, "explosion-ring", 0, 0, 30};
    ring.visual.geometry = {65536, 131072, 0, 16384, 32768, 0, 0, 0};
    state.effects = {ring};
    f.menu.worldPresenter.update(0, &state, {}, true);
    const auto body = f.menu.worldPresenter.skinFor(player).getTexture();
    const auto explosion = f.application.gameResources.getExplosionTextures();
    const auto render = [&] {
        f.recorder.quads.clear();
        D6R_REQUIRE(f.menu.worldPresenter.render(state, {}, {}, 850, 700));
    };
    const auto draws = [&](Texture texture) {
        return std::count_if(f.recorder.quads.begin(), f.recorder.quads.end(),
            [texture](const auto &quad) { return quad.material.getTexture() == texture; });
    };
    render(); D6R_REQUIRE_EQ(0, draws(body)); D6R_REQUIRE(draws(explosion) > 0);
    state.players.front().visible = true;
    state.players.front().lifeState = Network::Replication::LifeState::Alive;
    state.players.front().presentationAlpha = 51;
    render(); D6R_REQUIRE(draws(body) > 0); D6R_REQUIRE(draws(explosion) > 0);
}

D6R_TEST_CASE("Fitting NET-06 Host and Guest show only cumulative scores and retain role controls") {
    namespace A = Server::Authoritative;
    namespace R = Network::Replication;
    namespace F = FinalSummaryPresentation;
    ReviewMenuFixture f;
    A::SessionResult result;
    result.config.hostParticipantId = 1; result.config.seed = 1234; result.config.roundLimit = 2;
    result.config.fixedLevel = "levels/duel_01.json";
    result.config.playableLevels = {result.config.fixedLevel}; result.config.enabledWeapons = {"pistol"};
    result.completedRounds = 2; result.finalNoWinner = true;
    for (unsigned i = 0; i < 2; ++i) {
        A::PlayerResultRow row;
        row.playerId = 11 + i; row.participantId = 1 + i; row.rosterOrder = i;
        row.displayName = i ? "Bea" : "Ada";
        auto &s = row.statistics;
        s.roundsPlayed = 2; s.kills = 4 - 2 * i; s.assists = 2 * i; s.deaths = 4 * i;
        s.shots = 20; s.damage = 300 - 100 * i;
        auto round = s;
        round.roundsPlayed = 1; round.kills /= 2; round.assists /= 2; round.deaths /= 2;
        round.shots /= 2; round.damage /= 2;
        row.rounds = {round, round};
        result.players.push_back(std::move(row));
    }
    for (unsigned number = 1; number <= 2; ++number) {
        A::RoundResult round;
        round.roundNumber = number; round.level = result.config.fixedLevel; round.noWinner = true;
        round.rosterOrder = {11, 12};
        result.rounds.push_back(std::move(round));
    }
    const auto serialized = A::serializeSessionResult(result);
    D6R_REQUIRE(serialized);
    auto state = canonical(91, R::Phase::FinalSummary);
    state.completedRounds = 2; state.result = {true, true, "Completed", *serialized};
    D6R_REQUIRE(R::retainedResultView(state.result));
    f.menu.runtime.current.canonical = state;
    f.menu.runtime.current.journey = Client::NetworkJourney::Summary;
    for (const bool host: {true, false}) {
        f.menu.runtime.current.host = host;
        f.menu.focus = 0;
        f.video.screen = ScreenParameters(host ? 1280 : 850, host ? 900 : 700, 24, 24, 0, false);
        const auto plan = [&] { return f.menu.finalSummaryPlan(f.menu.runtime.snapshot()); };
        const auto initial = plan();
        D6R_REQUIRE_EQ(2u, initial.bounds.totalRows);
        D6R_REQUIRE_EQ(0, initial.bounds.vertical);
        D6R_REQUIRE_EQ(0, initial.bounds.horizontal);
        D6R_REQUIRE_EQ(0, initial.layout.navigation.height);
        D6R_REQUIRE_EQ(224, initial.layout.panel.height);
        D6R_REQUIRE_EQ(64, initial.layout.rows.height);
        D6R_REQUIRE_EQ(host ? 2u : 1u, initial.actions.size());
        std::map<int, std::vector<std::string>> table;
        std::set<std::string> chrome;
        for (const auto &c: initial.commands) if (c.kind == F::Command::Kind::Text && c.text != "|") {
            if (initial.layout.body.contains(c.bounds.x, c.bounds.y))
                table[c.bounds.y].push_back(c.text);
            else chrome.insert(c.text);
        }
        std::vector<std::vector<std::string>> cells;
        for (const auto &[y, row]: table) cells.push_back(row);
        D6R_REQUIRE_EQ((std::vector<std::vector<std::string>>{{"K", "A", "D", "K/D", "PTS"},
                {"Ada", "4", "0", "0", " 4.00", "4"}, {"Bea", "2", "2", "4", " 0.50", "4"}}), cells);
        const std::string waiting = "Waiting for host to return to lobby or end session";
        std::set<std::string> expected{"---SCORE---", "Rounds: 2", "End of Game"};
        if (host) expected.insert({"Return to lobby", "End session"});
        else expected.insert({"Leave", waiting});
        D6R_REQUIRE_EQ(expected, chrome);
        const auto checkStatusText = [&] {
            D6R_REQUIRE_EQ(!host, f.text(waiting));
            D6R_REQUIRE(!f.text("Completed / Session only"));
            D6R_REQUIRE(!f.text("Not saved to local statistics or Elo"));
        };
        f.draw();
        for (const auto &value: expected) D6R_REQUIRE(f.text(value));
        checkStatusText();

        f.key(SDLK_TAB);
        D6R_REQUIRE_EQ(host ? 1 : 0, f.menu.focus);
        f.click(initial.layout.rows.x + 8, initial.layout.height - initial.layout.rows.y - 8);
        D6R_REQUIRE_EQ(host ? 1 : 0, f.menu.focus); // No phantom table focus.
        D6R_REQUIRE(f.menu.confirmation == NetworkMenu::Confirmation::None);
        f.key(SDLK_TAB);
        D6R_REQUIRE_EQ(0, f.menu.focus);
        f.key(SDLK_PAGEDOWN); f.key(SDLK_RIGHT);
        f.application.mouseWheelEvent(f.menu, MouseWheelEvent(425, 350, 1, -1));
        D6R_REQUIRE_EQ(0, plan().scroll.vertical);
        D6R_REQUIRE_EQ(0, plan().scroll.horizontal);
        const auto action = initial.actions.back().bounds;
        f.click(action.x + 5, initial.layout.height - action.y - 5);
        D6R_REQUIRE(f.menu.confirmation == (host ? NetworkMenu::Confirmation::End : NetworkMenu::Confirmation::Leave));
        f.draw();
        D6R_REQUIRE(f.text("---SCORE---") && f.text("Ada") && f.text("Bea"));
        D6R_REQUIRE(!f.text("No winner") && !f.text("MATCH SETTINGS"));
        checkStatusText();
        f.key(SDLK_ESCAPE);
        D6R_REQUIRE(f.menu.confirmation == NetworkMenu::Confirmation::None);
    }
}

D6R_TEST_CASE("NET-06 Guest can reach all 19 Team rows and exact scores at 850x700") {
    namespace A = Server::Authoritative;
    namespace R = Network::Replication;
    namespace F = FinalSummaryPresentation;
    ReviewMenuFixture f;
    f.video.screen = ScreenParameters(850, 700, 24, 24, 0, false);
    A::SessionResult result;
    result.config.hostParticipantId = 1; result.config.seed = 1234; result.config.roundLimit = 1;
    result.config.mode = A::Mode::TeamDeathmatch; result.config.teamCount = 4;
    result.config.fixedLevel = "levels/duel_01.json";
    result.config.playableLevels = {result.config.fixedLevel}; result.config.enabledWeapons = {"pistol"};
    result.completedRounds = 1; result.finalNoWinner = true;
    A::RoundResult round;
    round.roundNumber = 1; round.level = result.config.fixedLevel; round.noWinner = true;
    const std::string fullName = std::string(32, 'A') + "žžžžžžžžžžžžžžžž";
    D6R_REQUIRE_EQ(64u, fullName.size());
    const std::array<A::Team, 4> teams{A::Team::Bravo, A::Team::Charlie, A::Team::Alpha, A::Team::Delta};
    const std::array<unsigned, 4> firstSlots{1, 2, 0, 3};
    round.rosterOrder.resize(15);
    for (unsigned group = 0, index = 0; group < teams.size(); ++group) {
        A::TeamResultRow team;
        team.team = teams[group];
        for (unsigned player = 0; player < (group == 3 ? 3u : 4u); ++player, ++index) {
            A::PlayerResultRow row;
            row.playerId = 101 + index; row.participantId = 1 + (index % 2);
            row.rosterOrder = player * teams.size() + firstSlots[group]; // Team membership follows roster slots.
            row.team = team.team; row.displayName = index == 0 ? fullName : "Player " + std::to_string(index + 1);
            row.departed = index == 14;
            auto &s = row.statistics;
            s.roundsPlayed = 1; s.kills = 15 - index; s.assists = 1;
            s.deaths = row.departed ? UINT64_MAX : 0;
            row.rounds = {s};
            team.totalPoints += s.totalPoints(); team.rankedPlayerIds.push_back(row.playerId);
            round.rosterOrder[row.rosterOrder] = row.playerId;
            result.players.push_back(std::move(row));
        }
        result.teams.push_back(std::move(team));
    }
    result.rounds = {round};
    const auto bytes = A::serializeSessionResult(result); D6R_REQUIRE(bytes);
    auto state = canonical(91, R::Phase::FinalSummary);
    state.completedRounds = 1; state.result = {true, true, "Completed", *bytes};
    D6R_REQUIRE(R::retainedResultView(state.result));
    f.menu.runtime.current.canonical = state;
    f.menu.runtime.current.publicSession = true;
    f.menu.runtime.current.journey = Client::NetworkJourney::Summary;
    const auto plan = [&] { return f.menu.finalSummaryPlan(f.menu.runtime.snapshot()); };
    const auto initial = plan();
    D6R_REQUIRE_EQ(19u, initial.bounds.totalRows);
    D6R_REQUIRE(initial.bounds.vertical > 0 && initial.bounds.horizontal > 0);
    D6R_REQUIRE_EQ(1u, initial.actions.size());
    D6R_REQUIRE_EQ(F::Action::Leave, initial.actions.front().state.action);
    const auto &leave = initial.actions.front().bounds;
    D6R_REQUIRE_EQ(16, initial.layout.height - leave.y - leave.height);
    D6R_REQUIRE_EQ(16, initial.layout.status.height);
    D6R_REQUIRE_EQ(16, leave.y - initial.layout.status.y - initial.layout.status.height);
    D6R_REQUIRE_EQ(16, initial.layout.status.y - initial.layout.panel.y - initial.layout.panel.height);
    const auto click = [&](const F::Rect &rect) { f.click(rect.x + 5, initial.layout.height - rect.y - 5); };
    f.draw();
    f.key(SDLK_TAB);
    D6R_REQUIRE_EQ(1, f.menu.focus); // Overflow retains a navigation focus target.
    click(initial.layout.horizontalForward);
    D6R_REQUIRE_EQ(64, plan().scroll.horizontal);
    click(initial.layout.horizontalBack);
    D6R_REQUIRE_EQ(0, plan().scroll.horizontal);
    const auto wheel = [&](int direction) {
        f.application.mouseWheelEvent(f.menu, MouseWheelEvent(425, 350, 0, -direction));
    };
    const auto seekHorizontal = [&](bool right) {
        const int edge = right ? initial.bounds.horizontal : 0;
        for (int step = 0; plan().scroll.horizontal != edge; ++step) {
            D6R_REQUIRE(step <= initial.bounds.horizontal / 64);
            f.key(right ? SDLK_RIGHT : SDLK_LEFT);
        }
    };
    using Rows = std::map<int, std::vector<std::string>>;
    const auto observe = [&](bool right, Rows &seen) {
        const auto p = plan();
        D6R_REQUIRE_EQ(initial.layout.body.y, p.layout.body.y);
        D6R_REQUIRE_EQ(initial.layout.roundStatus.y, p.layout.roundStatus.y);
        D6R_REQUIRE_EQ(initial.layout.status.y, p.layout.status.y);
        D6R_REQUIRE_EQ(leave.y, p.actions.front().bounds.y);
        D6R_REQUIRE_EQ(F::Action::Leave, *F::hitAction(p, leave.x + 5, leave.y + 5));
        const std::set<std::string> fixed{"---SCORE---", "Rounds: 1", "End of Game",
                "Waiting for host to return to lobby or end session", "Leave"};
        std::set<std::string> visible;
        Rows rows;
        std::vector<std::string> headings;
        for (const auto &c: p.commands) if (c.kind == F::Command::Kind::Text) {
            visible.insert(c.text);
            if (c.bounds.y == p.layout.body.y) headings.push_back(c.text);
            if (c.bounds.y < p.layout.rows.y || c.bounds.y >= p.layout.rows.y + p.layout.rows.height) continue;
            D6R_REQUIRE_EQ(32, c.size);
            D6R_REQUIRE(c.bounds.y + c.bounds.height <= p.layout.rows.y + p.layout.rows.height);
            D6R_REQUIRE(c.bounds.x >= p.layout.rows.x);
            D6R_REQUIRE(c.bounds.x + c.bounds.width <= p.layout.rows.x + p.layout.rows.width);
            if (c.text != "|" && (right ? c.text.find_first_not_of(" 0123456789.-") == std::string::npos
                                        : c.bounds.x <= p.layout.rows.x + 5))
                rows[c.bounds.y + p.scroll.vertical].push_back(c.text);
        }
        for (const auto &value: fixed) D6R_REQUIRE(visible.count(value));
        D6R_REQUIRE(!visible.count("Completed / Session only"));
        D6R_REQUIRE(!visible.count("Not saved to local statistics or Elo"));
        D6R_REQUIRE(!visible.count("No winner") && !visible.count("MATCH SETTINGS") && !visible.count("Departed"));
        if (right) D6R_REQUIRE_EQ((std::vector<std::string>{"K", "A", "D", "K/D", "PTS"}), headings);
        for (const auto &[y, cells]: rows) seen[y] = cells;
    };
    for (const int direction: {1, -1}) {
        Rows names, scores;
        for (std::size_t step = 0; ; ++step) {
            D6R_REQUIRE(step < initial.bounds.verticalPositions.size());
            seekHorizontal(false); observe(false, names);
            seekHorizontal(true); observe(true, scores);
            const int before = plan().scroll.vertical;
            wheel(direction);
            const int after = plan().scroll.vertical;
            if (after == before) {
                D6R_REQUIRE_EQ(direction > 0 ? initial.bounds.vertical : 0, after);
                break;
            }
            D6R_REQUIRE((after - before) * direction > 0);
        }
        D6R_REQUIRE_EQ(19u, names.size()); D6R_REQUIRE_EQ(19u, scores.size());
        std::vector<std::string> expectedNames{"Bravo", fullName, "Player 2", "Player 3", "Player 4",
                "Charlie", "Player 5", "Player 6", "Player 7", "Player 8",
                "Alpha", "Player 9", "Player 10", "Player 11", "Player 12",
                "Delta", "Player 13", "Player 14", "Player 15"};
        const std::vector<std::vector<std::string>> expectedScores{
            {"54", "4", "0", "54.00", "58"}, {"15", "1", "0", "15.00", "16"},
            {"14", "1", "0", "14.00", "15"}, {"13", "1", "0", "13.00", "14"}, {"12", "1", "0", "12.00", "13"},
            {"38", "4", "0", "38.00", "42"}, {"11", "1", "0", "11.00", "12"},
            {"10", "1", "0", "10.00", "11"}, {"9", "1", "0", " 9.00", "10"}, {"8", "1", "0", " 8.00", "9"},
            {"22", "4", "0", "22.00", "26"}, {"7", "1", "0", " 7.00", "8"},
            {"6", "1", "0", " 6.00", "7"}, {"5", "1", "0", " 5.00", "6"}, {"4", "1", "0", " 4.00", "5"},
            {"6", "3", "18446744073709551615", " 0.00", "9"}, {"3", "1", "0", " 3.00", "4"},
            {"2", "1", "0", " 2.00", "3"}, {"1", "1", "18446744073709551615", " 0.00", "2"}};
        std::size_t index = 0;
        for (const auto &[y, name]: names) {
            D6R_REQUIRE_EQ((std::vector<std::string>{expectedNames[index]}), name);
            D6R_REQUIRE_EQ(expectedScores[index++], scores.at(y));
        }
    }

    f.key(SDLK_PAGEDOWN);
    D6R_REQUIRE(plan().scroll.vertical > 0);
    click(leave);
    D6R_REQUIRE(f.menu.confirmation == NetworkMenu::Confirmation::Leave);
    const auto blocked = plan().scroll;
    wheel(1);
    D6R_REQUIRE_EQ(blocked.vertical, plan().scroll.vertical);
    D6R_REQUIRE_EQ(blocked.horizontal, plan().scroll.horizontal);
    f.key(SDLK_ESCAPE);
    D6R_REQUIRE(f.menu.confirmation == NetworkMenu::Confirmation::None);
    f.key(SDLK_PAGEUP);
    D6R_REQUIRE_EQ(0, plan().scroll.vertical);
}

D6R_TEST_CASE("NET-04-R wheel over the sidebar and gap preserves settings focus and current membership") {
    ReviewMenuFixture f;
    for (const auto &size: {std::pair{850,700}, std::pair{1280,720}, std::pair{1280,900}}) {
        f.video.screen = ScreenParameters(size.first, size.second, 24, 24, 0, false);
        f.lobby(true, true);
        f.menu.runtime.current.canonical->settings.mode = "Team deathmatch";
        f.menu.setupScroll = 0;
        const auto scale = size.second / 700.0f;
        const auto wheel = [&](int x, int y) {
            const int px = (size.first - int(850 * scale)) / 2 + int(x * scale);
            f.menu.mouseWheelEvent(MouseWheelEvent(px, int(y * scale), 1, -1));
        };
        for (const auto &[focus, y]: {std::pair{3, 436}, std::pair{8, 268}}) { // Mode, then Rounds.
            f.menu.focus = focus;
            f.draw();
            for (const int x: {570, 600, 814}) { // Gutter, row, and panel padding.
                wheel(x, y);
                D6R_REQUIRE_EQ(0, f.menu.setupScroll);
                D6R_REQUIRE_EQ(focus, f.menu.focus);
                D6R_REQUIRE_EQ(0, f.menu.retainedScroll.vertical);
                D6R_REQUIRE_EQ(0, f.menu.retainedScroll.horizontal);
            }
        }
        wheel(100, 268); // Unfocused result also stays passive.
        D6R_REQUIRE_EQ(0, f.menu.setupScroll);
        D6R_REQUIRE_EQ(8, f.menu.focus);
        wheel(200, 420); // The membership list still owns its existing wheel path.
        D6R_REQUIRE_EQ(1, f.menu.setupScroll);
        D6R_REQUIRE_EQ(2, f.menu.focus);
    }
}

D6R_TEST_CASE("NET-04-R scrolls one retained scoreboard under fixed state and headings after Return to lobby") {
    namespace A = Server::Authoritative;
    namespace R = Network::Replication;
    namespace F = FinalSummaryPresentation;
    ReviewMenuFixture f;
    A::SessionResult result;
    result.config.hostParticipantId = 1; result.config.seed = 1234; result.config.roundLimit = 2;
    result.config.fixedLevel = "levels/duel_01.json";
    result.config.playableLevels = {result.config.fixedLevel}; result.config.enabledWeapons = {"pistol"};
    result.completedRounds = 2; result.finalNoWinner = true;
    for (unsigned i = 0; i < 15; ++i) {
        A::PlayerResultRow row;
        row.playerId = UINT64_MAX - i; row.participantId = i + 1; row.rosterOrder = i;
        row.displayName = i == 0 ? "ROUND RESULTS" : "Historical " + std::to_string(i);
        row.departed = true; row.statistics.roundsPlayed = 2;
        row.rounds.resize(2); for (auto &round: row.rounds) round.roundsPlayed = 1;
        if (i == 1) {
            row.displayName = std::string(62, 'x') + "É";
            for (auto &round: row.rounds) round.deaths = UINT64_MAX / 2;
            row.statistics.deaths = UINT64_MAX - 1;
        }
        result.players.push_back(row);
    }
    for (unsigned number = 1; number <= 2; ++number) {
        A::RoundResult round; round.roundNumber = number; round.level = result.config.fixedLevel; round.noWinner = true;
        for (const auto &player: result.players) round.rosterOrder.push_back(player.playerId);
        result.rounds.push_back(round);
    }
    const auto serialized = A::serializeSessionResult(result);
    D6R_REQUIRE(serialized);
    auto state = canonical(91, R::Phase::FinalSummary);
    state.completedRounds = 2; state.result = {true, true, "Completed", *serialized};
    D6R_REQUIRE(R::retainedResultView(state.result));
    f.menu.runtime.current.canonical = state;
    f.menu.runtime.current.host = true;
    // Exercise the actual action queue without opening a socket or directory.
    f.menu.runtime.current.publicSession = true;
    f.menu.runtime.current.journey = Client::NetworkJourney::Summary;
    f.video.screen = ScreenParameters(850, 700, 24, 24, 0, false);
    f.menu.focus = 0; f.draw(); f.key(SDLK_RETURN);
    D6R_REQUIRE_EQ(1u, f.menu.runtime.pendingGuestCommands.size());
    const auto command = Network::HostComposition::deserialize(f.menu.runtime.pendingGuestCommands.front());
    D6R_REQUIRE(command && command->kind == Network::HostComposition::Kind::ReturnToLobby);
    state.phase = R::Phase::Lobby;
    f.menu.runtime.current.canonical = state;
    f.menu.runtime.current.journey = Client::NetworkJourney::Lobby;
    f.menu.lastJourney = f.menu.lastStableJourney = Client::NetworkJourney::Lobby;
    for (const bool interrupted: {false, true}) {
        const auto [width, height] = interrupted ? std::pair{1280, 900} : std::pair{850, 700};
        f.video.screen = ScreenParameters(width, height, 24, 24, 0, false);
        const float scale = height / 700.0f;
        const auto toClient = [&](int x, int y) {
            return std::pair{(width - int(850 * scale)) / 2 + int(x * scale), int(y * scale)};
        };
        const auto click = [&](int x, int y) {
            const auto [px, py] = toClient(x, y);
            f.click(px, py); f.click(px, py, false);
        };
        auto retained = result;
        if (interrupted) {
            retained.state = A::ResultState::Interrupted;
            retained.config.roundLimit = 3; // Two complete rounds of an unfinished match.
        }
        const auto retainedBytes = A::serializeSessionResult(retained); D6R_REQUIRE(retainedBytes);
        state.result = {true, true, interrupted ? "Interrupted" : "Completed", *retainedBytes};
        D6R_REQUIRE(R::retainedResultView(state.result));
        f.menu.runtime.current.canonical = state;
        f.menu.retainedScroll = {};
        const auto plan = [&] { return f.menu.retainedResultPlan(state); };
        const auto initial = plan();
        D6R_REQUIRE_EQ(result.players.size(), initial.bounds.totalRows);
        D6R_REQUIRE(initial.bounds.horizontal > 0 && initial.bounds.vertical > 0);
        D6R_REQUIRE_EQ(492, initial.layout.body.width);
        f.draw();
        f.menu.focus = 0;
        click(570, 200); // The former result width would have captured this gap.
        D6R_REQUIRE_EQ(0, f.menu.focus);
        click(100, 200);
        const int resultFocus = static_cast<int>(f.menu.localPlayers.size() * 2 + 12 + state.players.size());
        D6R_REQUIRE_EQ(resultFocus, f.menu.focus);
        const auto membershipScroll = f.menu.setupScroll;
        for (const int y: {436, 268}) {
            const auto [wheelX, wheelY] = toClient(600, y);
            f.menu.mouseWheelEvent(MouseWheelEvent(wheelX, wheelY, 1, -1));
            D6R_REQUIRE_EQ(64, plan().scroll.horizontal);
            D6R_REQUIRE(plan().scroll.vertical > 0);
            D6R_REQUIRE_EQ(membershipScroll, f.menu.setupScroll);
            D6R_REQUIRE_EQ(resultFocus, f.menu.focus);
            f.menu.mouseWheelEvent(MouseWheelEvent(wheelX, wheelY, -1, 1));
            D6R_REQUIRE_EQ(0, plan().scroll.horizontal);
            D6R_REQUIRE_EQ(0, plan().scroll.vertical);
        }
        const auto clickArrow = [&](const F::Rect &rect) {
            click(rect.x + rect.width / 2, 700 - rect.y - rect.height / 2);
        };
        clickArrow(initial.layout.horizontalForward);
        D6R_REQUIRE_EQ(64, plan().scroll.horizontal);
        D6R_REQUIRE_EQ(0, plan().scroll.vertical);
        f.key(SDLK_PAGEDOWN);
        D6R_REQUIRE(plan().scroll.vertical > 0);
        D6R_REQUIRE_EQ(64, plan().scroll.horizontal);
        const auto paged = plan().scroll.vertical;
        clickArrow(initial.layout.horizontalBack);
        D6R_REQUIRE_EQ(0, plan().scroll.horizontal);
        D6R_REQUIRE_EQ(paged, plan().scroll.vertical);
        f.key(SDLK_PAGEUP);
        D6R_REQUIRE_EQ(0, plan().scroll.vertical);
        if (!interrupted) {
            ReviewController controller(f);
            controller.setButton(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, true);
            f.menu.update(0);
            D6R_REQUIRE_EQ(64, plan().scroll.horizontal);
            controller.setButton(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, false);
            f.menu.update(0);
            controller.setButton(SDL_CONTROLLER_BUTTON_DPAD_DOWN, true);
            f.menu.update(0);
            D6R_REQUIRE(plan().scroll.vertical > 0);
            D6R_REQUIRE_EQ(64, plan().scroll.horizontal);
            controller.setButton(SDL_CONTROLLER_BUTTON_DPAD_DOWN, false);
            f.menu.update(0);
            f.key(SDLK_PAGEUP);
        }

        const auto seek = [&](bool right) {
            const int end = right ? initial.bounds.horizontal : 0;
            for (int step = 0; plan().scroll.horizontal != end; ++step) {
                D6R_REQUIRE(step <= initial.bounds.horizontal / 64);
                f.key(right ? SDLK_RIGHT : SDLK_LEFT);
            }
        };
        using Rows = std::map<int, std::vector<std::string>>;
        const auto observe = [&](bool right, Rows &seen, bool &sawLongNameTail) {
            seek(right);
            const auto view = plan();
            f.draw();
            D6R_REQUIRE_EQ(initial.layout.body.y, view.layout.body.y);
            D6R_REQUIRE_EQ(332, reviewTextQuad(f, "RETAINED RESULT • SESSION ONLY").vertices[0].y);
            D6R_REQUIRE_EQ(308, reviewTextQuad(f, interrupted ? "State: Interrupted" : "State: Completed").vertices[0].y);
            D6R_REQUIRE_EQ(58, reviewTextQuad(f, "Start match").vertices[0].y);
            D6R_REQUIRE_EQ(58, reviewTextQuad(f, "End for All").vertices[0].y);
            std::vector<std::string> headings;
            Rows rows;
            std::vector<F::Rect> feedback;
            const auto &nav = view.layout.navigation;
            D6R_REQUIRE(nav.x - 3 > 32 && nav.x + nav.width + 3 < 566);
            D6R_REQUIRE(nav.y - 3 > view.layout.body.y + view.layout.body.height);
            D6R_REQUIRE(nav.y + nav.height + 3 < 565);
            D6R_REQUIRE(f.frame(nav.x - 2, 700 - nav.y - nav.height - 2, nav.width + 4, nav.height + 4, 2));
            for (const auto &c: view.commands) if (c.kind == F::Command::Kind::Text) {
                D6R_REQUIRE((static_cast<unsigned char>(c.text.front()) & 0xc0) != 0x80);
                if (c.bounds.y >= nav.y) {
                    if (feedback.empty()) {
                        D6R_REQUIRE(c.text.find("Rows ") == 0 && c.text.find(" • PgUp/PgDn") != std::string::npos);
                    } else {
                        D6R_REQUIRE(c.text.find("Position ") == 0 && c.text.find(" • ←/→") != std::string::npos);
                    }
                    D6R_REQUIRE(c.bounds.x >= view.layout.horizontalBack.x + view.layout.horizontalBack.width);
                    D6R_REQUIRE(c.bounds.x + c.bounds.width <= view.layout.horizontalForward.x);
                    D6R_REQUIRE(c.bounds.y + c.bounds.height <= nav.y + nav.height);
                    feedback.push_back(c.bounds);
                }
                if (c.bounds.y == view.layout.body.y) headings.push_back(c.text);
                if (c.bounds.y < view.layout.rows.y || c.bounds.y >= view.layout.rows.y + view.layout.rows.height) continue;
                D6R_REQUIRE(c.bounds.x >= view.layout.rows.x);
                D6R_REQUIRE(c.bounds.x + c.bounds.width <= view.layout.rows.x + view.layout.rows.width);
                D6R_REQUIRE(c.bounds.y + c.bounds.height <= view.layout.rows.y + view.layout.rows.height);
                if (c.text != "|" && (right ? c.text.find_first_not_of(" 0123456789.-") == std::string::npos
                                            : c.bounds.x == view.layout.rows.x + 8))
                    rows[c.bounds.y + view.scroll.vertical].push_back(c.text);
            }
            D6R_REQUIRE_EQ(2u, feedback.size());
            D6R_REQUIRE(feedback[0].y + feedback[0].height <= feedback[1].y);
            if (!right && rows.count(initial.layout.rows.y + 18)) {
                // The longest name is itself wider than the viewport. The
                // next glyph-aligned positions reveal its complete suffix.
                f.key(SDLK_RIGHT); f.key(SDLK_RIGHT);
                const auto shifted = plan();
                D6R_REQUIRE_EQ(view.scroll.vertical, shifted.scroll.vertical);
                D6R_REQUIRE(std::any_of(shifted.commands.begin(), shifted.commands.end(), [&](const auto &c) {
                    return c.kind == F::Command::Kind::Text
                        && c.bounds.y + shifted.scroll.vertical == initial.layout.rows.y + 18
                        && c.text == std::string(47, 'x') + "É • Departed";
                }));
                sawLongNameTail = true;
            }
            if (right) {
                D6R_REQUIRE_EQ((std::vector<std::string>{"K", "A", "D", "K/D", "PTS"}), headings);
                for (const auto &heading: headings)
                    D6R_REQUIRE_EQ(283, reviewTextQuad(f, heading, 16).vertices[0].y);
            }
            for (const auto *removed: {"OUTCOME WINNERS", "CUMULATIVE RANKING", "MATCH SETTINGS",
                     "ROUND 1", "ROUND 2", "Match outcome: Pending", "Last completed round 2: Pending",
                     "End of Game", "---SCORE---", "Return to lobby"})
                D6R_REQUIRE(!f.text(removed));
            for (auto &[row, cells]: rows) seen[row] = std::move(cells);
        };
        for (const int direction: {1, -1}) {
            Rows names, scores;
            bool sawLongNameTail = false;
            for (unsigned step = 0; ; ++step) {
                D6R_REQUIRE(step < initial.bounds.verticalPositions.size());
                observe(false, names, sawLongNameTail);
                observe(true, scores, sawLongNameTail);
                const int before = plan().scroll.vertical;
                const auto [px, py] = toClient(100, 200);
                f.menu.mouseWheelEvent(MouseWheelEvent(px, py, 0, -direction));
                const int after = plan().scroll.vertical;
                D6R_REQUIRE_EQ(initial.bounds.horizontal, plan().scroll.horizontal);
                if (after == before) {
                    D6R_REQUIRE_EQ(direction > 0 ? initial.bounds.vertical : 0, after);
                    break;
                }
                D6R_REQUIRE((after - before) * direction > 0);
            }
            D6R_REQUIRE_EQ(result.players.size(), names.size());
            D6R_REQUIRE_EQ(result.players.size(), scores.size());
            D6R_REQUIRE(sawLongNameTail);
            unsigned index = 0;
            for (const auto &[row, name]: names) {
                const auto &player = result.players[index++];
                D6R_REQUIRE_EQ((std::vector<std::string>{index == 2 ? std::string(60, 'x')
                        : player.displayName + " • Departed"}), name);
                D6R_REQUIRE_EQ((std::vector<std::string>{"0", "0", std::to_string(player.statistics.deaths), " 0.00", "0"}),
                               scores.at(row));
            }
        }
    }

    auto empty = result;
    empty.state = A::ResultState::Interrupted;
    empty.completedRounds = 0; empty.rounds.clear();
    for (auto &row: empty.players) {
        row.statistics = {}; row.rounds.clear();
    }
    const auto emptyBytes = A::serializeSessionResult(empty);
    D6R_REQUIRE(emptyBytes);
    state.result = {true, true, "Interrupted", *emptyBytes}; state.completedRounds = 0;
    D6R_REQUIRE(R::retainedResultView(state.result));
    f.menu.runtime.current.canonical = state; f.draw();
    const auto emptyView = f.menu.retainedResultPlan(state);
    D6R_REQUIRE_EQ(0u, emptyView.bounds.totalRows);
    D6R_REQUIRE_EQ(0, emptyView.layout.navigation.height);
    D6R_REQUIRE(f.text("State: Interrupted") && f.text("PTS"));
    D6R_REQUIRE(!f.text("ROUND RESULTS • Departed") && !f.text("<") && !f.text(">"));
}

D6R_TEST_CASE("NET-04-R keyboard paging reaches every retained score in both directions") {
    namespace A = Server::Authoritative;
    namespace R = Network::Replication;
    ReviewMenuFixture f;
    for (const bool teams: {false, true}) {
        f.lobby(false, true);
        f.menu.retainedScroll = {};
        auto &state = *f.menu.runtime.current.canonical;
        A::SessionResult result;
        result.config.hostParticipantId = 1; result.config.seed = 1234; result.config.roundLimit = 1;
        result.config.fixedLevel = "levels/duel_01.json";
        result.config.playableLevels = {result.config.fixedLevel}; result.config.enabledWeapons = {"pistol"};
        result.completedRounds = 1; result.finalNoWinner = true;
        A::RoundResult round;
        round.roundNumber = 1; round.level = result.config.fixedLevel; round.noWinner = true;
        std::set<std::string> expected;
        if (teams) {
            result.config.mode = A::Mode::TeamDeathmatch; result.config.teamCount = 4;
            result.teams = {{A::Team::Alpha, 0, {}}, {A::Team::Bravo, 0, {}},
                            {A::Team::Charlie, 0, {}}, {A::Team::Delta, 0, {}}};
            expected = {"Alpha", "Bravo", "Charlie", "Delta"};
        }
        for (unsigned index = 0; index < 13; ++index) {
            A::PlayerResultRow player;
            player.playerId = 101 + index; player.participantId = 1; player.rosterOrder = index;
            player.displayName = "Scored " + std::to_string(index + 1);
            player.statistics.roundsPlayed = 1; player.rounds = {player.statistics};
            if (teams) {
                auto &team = result.teams[index % result.teams.size()];
                player.team = team.team; team.rankedPlayerIds.push_back(player.playerId);
            }
            round.rosterOrder.push_back(player.playerId);
            expected.insert(player.displayName);
            result.players.push_back(std::move(player));
        }
        result.rounds = {round};
        const auto bytes = A::serializeSessionResult(result);
        D6R_REQUIRE(bytes);
        state.completedRounds = 1; state.result = {true, true, "Completed", *bytes};
        D6R_REQUIRE(R::retainedResultView(state.result));
        const auto initial = f.menu.retainedResultPlan(state);
        D6R_REQUIRE_EQ(0, initial.bounds.horizontal);
        D6R_REQUIRE(initial.bounds.vertical > 0);
        for (const bool forward: {true, false}) {
            const int end = forward ? initial.bounds.vertical : 0;
            std::set<std::string> visible;
            for (std::size_t page = 0; ; ++page) {
                D6R_REQUIRE(page < initial.bounds.verticalPositions.size());
                f.draw();
                for (const auto &label: expected) if (f.text(label)) visible.insert(label);
                const int before = f.menu.retainedScroll.vertical;
                if (before == end) break;
                f.key(forward ? SDLK_PAGEDOWN : SDLK_PAGEUP);
                D6R_REQUIRE(forward ? f.menu.retainedScroll.vertical > before : f.menu.retainedScroll.vertical < before);
            }
            D6R_REQUIRE(expected == visible);
        }
    }
}

D6R_TEST_CASE("Compact network score columns keep exact Team totals and duplicate display names") {
    namespace A = Server::Authoritative;
    namespace R = Network::Replication;
    namespace F = FinalSummaryPresentation;
    ReviewMenuFixture f;
    f.video.screen = ScreenParameters(1280, 900, 24, 24, 0, false);
    A::SessionResult result;
    result.config.hostParticipantId = 1; result.config.seed = 1234; result.config.roundLimit = 1;
    result.config.mode = A::Mode::TeamDeathmatch; result.config.teamCount = 2;
    result.config.fixedLevel = "levels/duel_01.json";
    result.config.playableLevels = {result.config.fixedLevel}; result.config.enabledWeapons = {"pistol"};
    result.completedRounds = 1; result.finalNoWinner = true;
    std::string duplicate;
    for (int i = 0; i < 30; ++i) duplicate += "É";
    duplicate += "Twin";
    D6R_REQUIRE_EQ(64u, duplicate.size());
    const std::array<unsigned, 4> kills{2, 5, 14, 0}, assists{1, 2, 0, 0}, deaths{3, 0, 3, 0};
    const std::array<unsigned, 4> penalties{5, 0, 0, 3};
    for (const unsigned i: {2, 1, 0, 3}) { // Actual authoritative cumulative order.
        A::PlayerResultRow row;
        row.playerId = 101 + i; row.participantId = 11 + i;
        row.rosterOrder = i == 1 ? 2 : i == 2 ? 1 : i;
        row.team = i < 2 ? A::Team::Alpha : A::Team::Bravo;
        row.displayName = i < 2 ? duplicate : i == 2 ? "Cora" : "Dara"; row.departed = i == 0;
        auto &s = row.statistics;
        s.roundsPlayed = 1; s.kills = kills[i]; s.assists = assists[i]; s.deaths = deaths[i];
        s.wins = i == 1 ? 1 : 0; s.penalties = penalties[i];
        s.shots = 17 + i; s.hits = 9 + i; s.survivalTicks = 501 + i;
        s.damage = 701 + i; s.assistedDamage = 801 + i; row.rounds = {s};
        result.players.push_back(row);
    }
    result.teams = {{A::Team::Bravo, 11, {103, 104}}, {A::Team::Alpha, 6, {102, 101}}};
    A::RoundResult round;
    round.roundNumber = 1; round.level = result.config.fixedLevel; round.noWinner = true;
    round.rosterOrder = {101, 103, 102, 104}; result.rounds = {round};
    const auto serialized = A::serializeSessionResult(result); D6R_REQUIRE(serialized);
    auto state = canonical(91, R::Phase::FinalSummary);
    state.result = {true, true, "Completed", *serialized};
    D6R_REQUIRE(R::retainedResultView(state.result));
    f.menu.runtime.current.canonical = state; f.menu.runtime.current.host = true;
    f.menu.runtime.current.journey = Client::NetworkJourney::Summary;
    const std::vector<std::vector<std::string>> rows{
        {"Bravo", "14", "0", "3", " 4.66", "11"}, {"Cora", "14", "0", "3", " 4.66", "14"},
        {"Dara", "0", "0", "0", " 0.00", "-3"}, {"Alpha", "7", "3", "3", " 2.33", "6"},
        {duplicate, "5", "2", "0", " 5.00", "8"}, {duplicate, "2", "1", "3", " 0.66", "-2"}};
    const auto rendered = [&](const F::Command &command) {
        return std::any_of(f.recorder.quads.begin(), f.recorder.quads.end(), [&](const auto &q) {
            return q.vertices[0].x == command.bounds.x
                && q.vertices[0].y == f.video.screen.getClientHeight() - command.bounds.y - command.size
                && std::any_of(f.font.fontCache.entryList.begin(), f.font.fontCache.entryList.end(), [&](const auto &entry) {
                    return entry.texture == q.material.getTexture() && entry.text == command.text;
                });
        });
    };
    const auto checkScores = [&](const F::Plan &plan) {
        std::vector<std::vector<std::string>> actual;
        std::vector<std::string> headings;
        std::map<int, std::vector<std::string>> byY;
        for (const auto &c: plan.commands) {
            if (c.size == 32 && c.kind == F::Command::Kind::Text && c.bounds.y == plan.layout.body.y)
                headings.push_back(c.text);
            if (c.size != 32 || c.kind != F::Command::Kind::Text
                || c.bounds.y < plan.layout.rows.y || c.bounds.y >= plan.layout.rows.y + plan.layout.rows.height) continue;
            D6R_REQUIRE(rendered(c));
            if (c.text != "|") byY[c.bounds.y].push_back(c.text);
        }
        for (const auto &[y, cells]: byY) actual.push_back(cells);
        D6R_REQUIRE_EQ((std::vector<std::string>{"K", "A", "D", "K/D", "PTS"}), headings);
        D6R_REQUIRE_EQ(rows, actual);
        for (const auto *removed: {"Rank", "R", "Sh", "Hi", "W", "P", "Survival ticks", "Damage", "Assist dmg"})
            D6R_REQUIRE(!f.text(removed));
    };
    f.draw();
    const auto initial = f.menu.finalSummaryPlan(f.menu.runtime.snapshot());
    checkScores(initial);
    D6R_REQUIRE_EQ(rows.size(), initial.bounds.totalRows);
    D6R_REQUIRE_EQ(0, initial.layout.navigation.height);

    // The short retained Team table fits without navigation, while keeping
    // the same duplicate-name ordering, scores and departure text.
    for (auto &row: result.players) if (row.displayName == duplicate) row.displayName = "Twin";
    const auto shortResult = A::serializeSessionResult(result); D6R_REQUIRE(shortResult);
    state.result.serialized = *shortResult;
    state.phase = R::Phase::Lobby;
    f.menu.runtime.current.journey = Client::NetworkJourney::Lobby;
    f.menu.runtime.current.canonical = state;
    f.video.screen = ScreenParameters(850, 700, 24, 24, 0, false);
    f.draw();
    const auto retained = f.menu.retainedResultPlan(state);
    D6R_REQUIRE_EQ(492, retained.layout.body.width);
    D6R_REQUIRE_EQ(0, retained.bounds.horizontal);
    D6R_REQUIRE_EQ(0, retained.bounds.vertical);
    D6R_REQUIRE_EQ(0, retained.layout.navigation.height);
    D6R_REQUIRE(!f.text("<") && !f.text(">"));
    D6R_REQUIRE(f.text("State: Completed"));
    f.click(100, 200);
    D6R_REQUIRE_EQ(0, f.menu.focus); // No result target for a fitting table.
    f.menu.mouseWheelEvent(MouseWheelEvent(100, 200, 1, -1));
    D6R_REQUIRE_EQ(0, f.menu.focus);
    D6R_REQUIRE_EQ(0, f.menu.retainedScroll.vertical);
    D6R_REQUIRE_EQ(0, f.menu.retainedScroll.horizontal);
    // The disabled publication slot and non-interactive result must both be
    // skipped when traversing backwards from the first owned control.
    f.menu.runtime.current.directoryAvailable = true;
    f.menu.moveFocus(-1);
    D6R_REQUIRE_EQ(13, f.menu.focus); // Existing End session, no fixture roster.
    std::map<int, std::vector<std::string>> retainedRows;
    std::vector<int> rightEdges;
    for (const auto &c: retained.commands) if (c.kind == F::Command::Kind::Text) {
        D6R_REQUIRE_EQ(16, c.size);
        D6R_REQUIRE_EQ(Color::BLACK, c.color);
        if (c.bounds.y == retained.layout.body.y) rightEdges.push_back(c.bounds.x + c.bounds.width);
        if (c.bounds.y < retained.layout.rows.y || c.text == "|") continue;
        D6R_REQUIRE(rendered(c));
        auto &cells = retainedRows[c.bounds.y];
        if (!cells.empty()) D6R_REQUIRE_EQ(rightEdges.at(cells.size() - 1), c.bounds.x + c.bounds.width);
        cells.push_back(c.text);
    }
    D6R_REQUIRE_EQ(rows.size(), retainedRows.size());
    auto expected = rows;
    for (auto &cells: expected) if (cells.front() == duplicate) cells.front() = "Twin";
    expected.back().front() += " • Departed";
    unsigned row = 0;
    for (const auto &[y, cells]: retainedRows) D6R_REQUIRE_EQ(expected[row++], cells);
    const auto &bravo = reviewTextQuad(f, "Bravo");
    const auto &cora = reviewTextQuad(f, "Cora");
    const auto &dara = reviewTextQuad(f, "Dara");
    const auto &alpha = reviewTextQuad(f, "Alpha");
    D6R_REQUIRE(cora.vertices[0].x > bravo.vertices[0].x);
    D6R_REQUIRE_EQ(18, bravo.vertices[0].y - cora.vertices[0].y);
    D6R_REQUIRE_EQ(26, dara.vertices[0].y - alpha.vertices[0].y);

    state.phase = R::Phase::FinalSummary;
    f.menu.runtime.current.journey = Client::NetworkJourney::Summary;
    // Legal UInt64 counters must not narrow to Person's Int32 or wrap when
    // display-only Team sums exceed UInt64. Zero kills keep PTS0.
    std::sort(result.players.begin(), result.players.end(), [](const auto &a, const auto &b) {
        return a.rosterOrder < b.rosterOrder;
    });
    for (auto &p: result.players) {
        auto &s = p.statistics;
        s.deaths = UINT64_MAX; s.kills = s.penalties = s.assists = s.wins = s.damage = 0;
        p.rounds = {s};
    }
    result.teams = {{A::Team::Alpha, 0, {101, 102}}, {A::Team::Bravo, 0, {103, 104}}};
    const auto extreme = A::serializeSessionResult(result); D6R_REQUIRE(extreme);
    state.result.serialized = *extreme; D6R_REQUIRE(R::retainedResultView(state.result));
    f.menu.runtime.current.canonical = state; f.menu.finalScroll = {};
    f.video.screen = ScreenParameters(1920, 1080, 24, 24, 0, false); f.draw();
    const auto wide = f.menu.finalSummaryPlan(f.menu.runtime.snapshot());
    for (const auto *team: {"Alpha", "Bravo"}) {
        const auto label = std::find_if(wide.commands.begin(), wide.commands.end(), [&](const auto &c) {
            return c.text == team && c.size == 32;
        });
        D6R_REQUIRE(label != wide.commands.end());
        std::vector<std::string> cells;
        for (const auto &c: wide.commands) if (c.size == 32 && c.bounds.y == label->bounds.y && c.text != "|") {
            D6R_REQUIRE(rendered(c)); cells.push_back(c.text);
        }
        D6R_REQUIRE_EQ((std::vector<std::string>{team, "0", "0",
                           "36893488147419103230", " 0.00", "0"}), cells);
    }

    auto sparse = result;
    sparse.config.teamCount = 4;
    sparse.players.resize(2);
    for (unsigned i = 0; i < sparse.players.size(); ++i) {
        auto &p = sparse.players[i];
        p.rosterOrder = i; p.statistics = {}; p.statistics.roundsPlayed = 1;
        p.rounds = {p.statistics};
    }
    sparse.rounds[0].rosterOrder = {101, 103};
    sparse.teams = {{A::Team::Alpha, 0, {101}}, {A::Team::Bravo, 0, {103}},
                    {A::Team::Charlie, 0, {}}, {A::Team::Delta, 0, {}}};
    const auto sparseBytes = A::serializeSessionResult(sparse); D6R_REQUIRE(sparseBytes);
    state.result.serialized = *sparseBytes; D6R_REQUIRE(R::retainedResultView(state.result));
    f.menu.runtime.current.canonical = state; f.menu.finalScroll = {}; f.draw();
    const auto sparsePlan = f.menu.finalSummaryPlan(f.menu.runtime.snapshot());
    for (const auto *team: {"Alpha", "Bravo", "Charlie", "Delta"}) {
        const auto label = std::find_if(sparsePlan.commands.begin(), sparsePlan.commands.end(), [&](const auto &c) {
            return c.text == team && c.size == 32;
        });
        D6R_REQUIRE(label != sparsePlan.commands.end());
        std::vector<std::string> cells;
        for (const auto &c: sparsePlan.commands)
            if (c.size == 32 && c.bounds.y == label->bounds.y && c.text != "|") {
                D6R_REQUIRE(rendered(c)); cells.push_back(c.text);
            }
        D6R_REQUIRE_EQ((std::vector<std::string>{team, "0", "0", "0", " 0.00", "0"}), cells);
    }
}

D6R_TEST_CASE("Local shared final retains established outcomes across later deaths and isolates completed navigation") {
    char name[] = "duel6r-local-final-integration";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto controls = PlayerControls::keyboardControls("QA", application.input,
        SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    std::vector<Person> people;
    people.reserve(15);
    for (unsigned i = 0; i < 15; ++i)
        people.emplace_back("Final player " + std::to_string(i) + std::string(100, 'x'), nullptr);
    application.video->screen = ScreenParameters(850, 700, 24, 24, 0, false);
    application.gameSettings.setMaxRounds(1);
    std::vector<std::unique_ptr<GameMode>> modes;
    modes.push_back(std::make_unique<DeathMatch>());
    modes.push_back(std::make_unique<Predator>());
    modes.push_back(std::make_unique<TeamDeathMatch>(4, false));
    for (auto &mode: modes) {
        std::vector<Game::PlayerDefinition> definitions;
        for (auto &person: people) {
            person.reset();
            definitions.emplace_back(person, PlayerSkinColors(Color::WHITE),
                application.menu->defaultPlayerSounds, *controls);
        }
        auto &game = *application.game;
        game.playedRounds = 0;
        game.start(definitions, {"levels/duel_01.json"}, {}, *mode);
        auto &round = game.getRound();
        const auto *predator = dynamic_cast<Predator *>(mode.get());
        const auto *teams = dynamic_cast<TeamDeathMatch *>(mode.get());
        for (auto &player: game.getPlayers()) {
            const bool survive = predator ? &player != predator->getPredator()
                : teams ? player.getRosterSlot() % 4 == 1 : player.getRosterSlot() == 1;
            player.setBonus(BonusType::NONE, 0);
            if (!survive) D6R_REQUIRE(player.hit(1000));
        }
        round.checkWinner();
        D6R_REQUIRE(round.hasWinner());
        const auto established = round.getEstablishedOutcome();
        D6R_REQUIRE(!established.winners.empty());
        people.front().addKills(100); // Cumulative leader is NOT the last-round winner.
        const auto before = game.getWorldRenderer().finalSummaryPlan();
        D6R_REQUIRE(before.bounds.vertical > 0);
        D6R_REQUIRE_EQ(1, std::count_if(before.commands.begin(), before.commands.end(), [](const auto &command) {
            return command.text == "End of Game";
        }));
        for (auto &player: game.getPlayers()) if (player.isAlive()) D6R_REQUIRE(player.hit(1000));
        round.update(1.0f / 90);
        D6R_REQUIRE(round.getEstablishedOutcome().winners == established.winners);
        application.keyEvent(game, KeyPressEvent(SDLK_PAGEDOWN, SysEvent::ButtonState::PRESSED, 0));
        D6R_REQUIRE_EQ(0, game.getFinalScroll().vertical);
        round.gameOverWait = 0;
        game.finalScroll = {std::numeric_limits<int>::max(), 0};
        const auto styled = game.getWorldRenderer().finalSummaryPlan();
        bool deadName = false;
        for (const auto &command: styled.commands)
            if (command.size == 32 && command.text.find("Final player ") == 0) {
                D6R_REQUIRE_EQ(Color::RED, command.color);
                deadName = true;
            }
        D6R_REQUIRE(deadName);
        game.finalScroll = {};
        const auto completed = game.getWorldRenderer().finalSummaryPlan();
        D6R_REQUIRE_EQ(before.layout.roundStatus.y, completed.layout.roundStatus.y);
        D6R_REQUIRE(std::any_of(completed.commands.begin(), completed.commands.end(), [](const auto &command) {
            return command.text == "End of Game";
        }));
        application.keyEvent(game, KeyPressEvent(SDLK_PAGEDOWN, SysEvent::ButtonState::PRESSED, 0));
        D6R_REQUIRE(game.getFinalScroll().vertical > 0);
        const auto scroll = game.getFinalScroll();
        game.mouseWheelEvent(MouseWheelEvent(0, 0, 0, -2));
        D6R_REQUIRE_EQ(scroll.vertical, game.getFinalScroll().vertical);
        application.console.toggle();
        application.keyEvent(game, KeyPressEvent(SDLK_PAGEDOWN, SysEvent::ButtonState::PRESSED, 0));
        D6R_REQUIRE_EQ(scroll.vertical, game.getFinalScroll().vertical);
        application.console.toggle();
        game.mouseWheelEvent(MouseWheelEvent(completed.layout.body.x + 5,
            application.video->getScreen().getClientHeight() - completed.layout.body.y - 5, 0, -2));
        D6R_REQUIRE(game.getFinalScroll().vertical >= scroll.vertical);
    }
}

D6R_TEST_CASE("Local final score adapter keeps all four configured teams styled with only two players") {
    char name[] = "duel6r-sparse-final-team-style";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto controls = PlayerControls::keyboardControls("QA", application.input,
        SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    std::vector<Person> people;
    people.reserve(2);
    people.emplace_back("Ada", nullptr);
    people.emplace_back("Bea", nullptr);
    std::vector<Game::PlayerDefinition> definitions;
    for (auto &person: people)
        definitions.emplace_back(person, PlayerSkinColors(Color::WHITE),
            application.menu->defaultPlayerSounds, *controls);
    application.video->screen = ScreenParameters(1280, 900, 24, 24, 0, false);
    application.gameSettings.setMaxRounds(1);
    TeamDeathMatch mode(4, false);
    auto &game = *application.game;
    game.start(definitions, {"levels/duel_01.json"}, {}, mode);
    game.getPlayers()[1].setBonus(BonusType::NONE, 0);
    D6R_REQUIRE(game.getPlayers()[1].hit(1000));
    game.getRound().checkWinner();
    D6R_REQUIRE(game.getRound().hasWinner());
    game.getRound().gameOverWait = 0;
    const auto plan = game.getWorldRenderer().finalSummaryPlan();
    D6R_REQUIRE_EQ(std::size_t(6), plan.bounds.totalRows);
    D6R_REQUIRE_EQ(0, plan.bounds.vertical);
    const std::vector<std::pair<std::string, Color>> teams{
        {"Alpha", Color::RED}, {"Bravo", Color::GREEN},
        {"Charlie", Color::YELLOW}, {"Delta", Color::MAGENTA}};
    for (const auto &team: teams) {
        const auto identity = std::find_if(plan.commands.begin(), plan.commands.end(), [&](const auto &command) {
            return command.kind == FinalSummaryPresentation::Command::Kind::Text && command.text == team.first;
        });
        D6R_REQUIRE(identity != plan.commands.end());
        D6R_REQUIRE_EQ(32, identity->size);
        D6R_REQUIRE_EQ(Color::BLACK, identity->color);
        const auto fill = std::find_if(plan.commands.begin(), plan.commands.end(), [&](const auto &command) {
            return command.kind == FinalSummaryPresentation::Command::Kind::Fill
                    && command.bounds.y == identity->bounds.y - 1 && command.bounds.height == 32;
        });
        D6R_REQUIRE(fill != plan.commands.end());
        D6R_REQUIRE_EQ(team.second.withAlpha(178), fill->color);
        D6R_REQUIRE(fill->bounds.width > identity->bounds.width);
        std::size_t values = 0, pipes = 0;
        for (const auto &command: plan.commands)
            if (command.kind == FinalSummaryPresentation::Command::Kind::Text
                && command.bounds.y == identity->bounds.y) {
                D6R_REQUIRE_EQ(32, command.size);
                D6R_REQUIRE_EQ(Color::BLACK, command.color);
                if (command.text == "|") ++pipes;
                else if (command.text != team.first) ++values;
            }
        D6R_REQUIRE_EQ(std::size_t(5), values);
        D6R_REQUIRE_EQ(std::size_t(5), pipes);
    }
    D6R_REQUIRE_EQ(std::size_t(3), std::count_if(plan.commands.begin(), plan.commands.end(), [](const auto &command) {
        return command.kind == FinalSummaryPresentation::Command::Kind::Fill
                && command.color == Color(255, 255, 255, 178) && command.bounds.height == 2;
    }));
}

D6R_TEST_CASE("Retained results preserve Predator multiwinner identities without additional scoreboard rows") {
    namespace A = Server::Authoritative;
    namespace R = Network::Replication;
    char name[] = "duel6r-pr83-outcome-layout-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    Test::RecordingRenderer recorder;
    Font font(recorder);
    font.load("data/font.ttf", application.console);
    auto &original = *application.service;
    AppService service(font, original.getConsole(), original.getTextureManager(), original.getVideo(),
            original.getInput(), original.getControlsManager(), original.getSound(), original.getScriptManager());
    NetworkMenu menu(service, application.gameResources, {}, [] {});
    A::SessionResult result;
    result.config.mode = A::Mode::Predator;
    result.config.hostParticipantId = 1;
    result.config.seed = 1234;
    result.config.roundLimit = 1;
    result.config.fixedLevel = "levels/duel_01.json";
    result.config.playableLevels = {result.config.fixedLevel};
    result.config.enabledWeapons = {"pistol"};
    result.completedRounds = 1;
    A::RoundResult round;
    round.roundNumber = 1; round.level = result.config.fixedLevel;
    for (unsigned index = 0; index < 15; ++index) {
        A::PlayerResultRow row;
        row.playerId = (std::numeric_limits<A::Identity>::max)() - index;
        row.participantId = index + 1;
        row.rosterOrder = index;
        row.displayName = std::string(63, static_cast<char>('A' + index)) + static_cast<char>('a' + index);
        row.departed = true;
        row.statistics.roundsPlayed = 1;
        row.rounds.resize(1); row.rounds[0].roundsPlayed = 1;
        round.rosterOrder.push_back(row.playerId);
        if (index < 14) round.winnerPlayerIds.push_back(row.playerId);
        result.players.push_back(row);
    }
    result.rounds = {round}; result.finalWinnerPlayerIds = round.winnerPlayerIds;
    const auto serialized = A::serializeSessionResult(result);
    D6R_REQUIRE(serialized.has_value());
    R::CanonicalState state;
    state.completedRounds = 1;
    state.settings.mode = "Predator";
    state.score.winner.winnerPlayerIds = result.finalWinnerPlayerIds;
    state.round = R::RoundState{3, 1, round.level, false, round.rosterOrder, state.score.winner};
    state.result = {true, true, "Completed", *serialized};
    const auto outcomes = R::retainedOutcomeRows(state.result);
    D6R_REQUIRE(outcomes);
    D6R_REQUIRE_EQ(28u, outcomes->size());
    for (unsigned index = 0; index < 28; ++index) {
        const auto &player = result.players[index % 14];
        const auto &row = (*outcomes)[index];
        D6R_REQUIRE_EQ(index / 14, row.roundNumber);
        D6R_REQUIRE_EQ(player.playerId, row.playerId);
        D6R_REQUIRE_EQ(player.displayName, row.displayName);
        D6R_REQUIRE(row.departed);
    }
    const auto projected = R::retainedResultView(state.result);
    D6R_REQUIRE(projected && projected->players.size() == result.players.size());
    for (std::size_t i = 0; i < result.players.size(); ++i) {
        D6R_REQUIRE_EQ(result.players[i].playerId, projected->players[i].playerId);
        D6R_REQUIRE_EQ(result.players[i].displayName, projected->players[i].displayName);
    }
    state.phase = R::Phase::FinalSummary;
    menu.runtime.current.journey = Client::NetworkJourney::Summary;
    menu.runtime.current.canonical = state;
    D6R_REQUIRE_EQ(result.players.size(), menu.finalSummaryPlan(menu.runtime.snapshot()).bounds.totalRows);
    state.phase = R::Phase::Lobby;
    menu.runtime.current.journey = Client::NetworkJourney::Lobby;
    menu.runtime.current.canonical = state;
    const auto retained = menu.retainedResultPlan(state);
    D6R_REQUIRE_EQ(result.players.size(), retained.bounds.totalRows);
    menu.drawRetainedResult(menu.runtime.snapshot());
    for (const auto &draw: recorder.draws) {
        const auto entry = std::find_if(font.fontCache.entryList.begin(), font.fontCache.entryList.end(),
                [&](const auto &item) { return item.texture == draw.material.getTexture(); });
        if (entry == font.fontCache.entryList.end()) continue;
        D6R_REQUIRE(entry->text.find("winner") == std::string::npos);
        D6R_REQUIRE(entry->text.find("Player " + std::to_string(result.players[0].playerId)) == std::string::npos);
    }
}

D6R_TEST_CASE("PR83 host emits movement and fire-release masks until exact round-end freeze boundary") {
    char name[] = "duel6r-pr83-round-input-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    auto controls = PlayerControls::keyboardControls("QA", application.input,
            SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
    Client::NetworkSessionRuntime host;
    host.players = {{"Host", controls.get(), "QA"}};
    host.sampledActions.resize(1);
    host.current.host = true;
    host.current.canonical = canonical(91, Network::Replication::Phase::ActiveRound);
    auto &state = *host.current.canonical;
    state.hostParticipantId = 1;
    state.participants = {{1, true, Network::Replication::ConnectionState::Connected, true, {101}}};
    std::vector<Network::Input::Command> commands;
    host.hostInput = std::make_unique<Network::Input::ClientCommandSession>(1,
            std::vector<Network::Input::Identity>{101}, [&](auto payload) {
                const auto decoded = Network::Input::deserializeFrame(payload);
                D6R_REQUIRE(decoded && decoded->command);
                commands.push_back(*decoded->command);
                return Network::SendResult::Accepted;
            });
    application.input.setPressed(SDLK_LEFT, true);
    application.input.setPressed(SDLK_RCTRL, true);
    host.update();
    D6R_REQUIRE_EQ(1u, commands.size());
    D6R_REQUIRE_EQ(Network::Input::MoveLeft | Network::Input::Shoot, commands.back().actions);
    state.phase = Network::Replication::Phase::RoundSummary;
    state.roundEndCountdown = 360;
    ++state.phaseTime;
    application.input.setPressed(SDLK_LEFT, false);
    application.input.setPressed(SDLK_RCTRL, false); // Charged-fire release.
    host.update();
    D6R_REQUIRE_EQ(2u, commands.size());
    D6R_REQUIRE_EQ(0u, commands.back().actions);
    state.roundEndCountdown = 301;
    ++state.phaseTime;
    application.input.setPressed(SDLK_RIGHT, true);
    host.update();
    D6R_REQUIRE_EQ(3u, commands.size());
    D6R_REQUIRE_EQ(Network::Input::MoveRight, commands.back().actions);
    for (const unsigned countdown : {300u, 299u, 1u, 0u}) {
        state.roundEndCountdown = countdown;
        ++state.phaseTime;
        host.update();
        D6R_REQUIRE_EQ(3u, commands.size());
    }
}

D6R_TEST_CASE("NET-SOLO host and guest charged bows release while solo team continues after departure") {
    using namespace std::chrono_literals;
    char name[] = "duel6r-pr83-charged-release-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    Input input(application.console);
    auto hostControls = PlayerControls::keyboardControls("Host bow", input,
            SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_q, SDLK_RSHIFT, SDLK_RETURN);
    auto guestControls = PlayerControls::keyboardControls("Guest bow", input,
            SDLK_a, SDLK_d, SDLK_w, SDLK_s, SDLK_u, SDLK_1, SDLK_2);
    const auto root = std::filesystem::temp_directory_path()
            / ("duel6r-pr83-bow-" + std::to_string(::getpid()));
    D6R_REQUIRE(std::filesystem::create_directory(root));
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
    } cleanup{root};
    std::filesystem::create_directory(root / "data");
    std::filesystem::create_directory(root / "levels");
    std::filesystem::copy_file(std::filesystem::path(D6R_TEST_RESOURCE_DIR) / "data/blocks.json", root / "data/blocks.json");
    {
        std::ofstream config(root / "data/config.script");
        config << "volume 128\nmusic on\n";
        for (unsigned weapon = 0; weapon < 17; ++weapon)
            config << "gun " << weapon << (weapon == 9 ? " true\n" : " false\n");
        D6R_REQUIRE(config.good());
        std::ofstream level(root / "levels/bow.json");
        level << R"({"width":10,"height":4,"blocks":[1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,1,1,0,0,0,0,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1],"elevators":[]})";
        D6R_REQUIRE(level.good());
    }
    Client::NetworkSessionRuntime host, opponent, ally;
    const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
    Network::HostComposition::Setup setup;
    setup.localPlayerNames = {"Host archer"};
    setup.mode = "Team deathmatch"; setup.teamCount = 2;
    setup.fixedLevel = "levels/bow.json"; setup.roundLimit = 1; setup.quickLiquid = false;
    D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, root.string(), setup,
                              {{"Host archer", hostControls.get(), "Host bow"}}));
    D6R_REQUIRE(pumpRuntimes(host, opponent, ally, 10s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    D6R_REQUIRE(opponent.join(endpoint, root.string(), {player("Departing Bravo")}));
    D6R_REQUIRE(pumpRuntimes(host, opponent, ally, 10s, [&] {
        return opponent.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    D6R_REQUIRE(ally.join(endpoint, root.string(), {{"Guest archer", guestControls.get(), "Guest bow"}}));
    D6R_REQUIRE(pumpRuntimes(host, opponent, ally, 10s, [&] {
        return ally.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    host.setReady(true); opponent.setReady(true); ally.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, opponent, ally, 5s, [&] { return everyParticipantReady(host.snapshot(), true); }));
    host.startMatch();
    const auto chargedArchers = [](const Client::NetworkRuntimeSnapshot &snapshot) {
        return snapshot.canonical && std::count_if(snapshot.canonical->players.begin(), snapshot.canonical->players.end(),
                [](const auto &slot) { return slot.team == 1 && slot.heldWeapon == "bow" && slot.charge >= 49152
                    && (slot.actionMask & Network::Input::Shoot) != 0; }) == 2;
    };
    input.setPressed(SDLK_q, true); input.setPressed(SDLK_u, true);
    D6R_REQUIRE(pumpRuntimes(host, opponent, ally, 5s, [&] {
        return chargedArchers(host.snapshot()) && chargedArchers(ally.snapshot());
    }));
    const auto before = *host.snapshot().canonical;
    std::map<Network::Replication::Identity, int> ammo;
    for (const auto &slot : before.players) if (slot.team == 1) ammo.emplace(slot.playerId, slot.ammunition);
    D6R_REQUIRE_EQ(2u, ammo.size());
    const auto opposingPlayer = std::find_if(before.players.begin(), before.players.end(),
            [](const auto &slot) { return slot.team == 2; });
    D6R_REQUIRE(opposingPlayer != before.players.end());
    const auto opposingId = opposingPlayer->playerId;
    D6R_REQUIRE_EQ(opponent.snapshot().localParticipantId, opposingPlayer->ownerParticipantId);
    std::map<const Client::NetworkSessionRuntime *, std::uint64_t> departureTicks;
    // Removing the sole opposing team restores solo play, not a victory. Both
    // archers must retain their charge and remain controllable without a reset.
    opponent.leave();
    const bool departureConfirmed = pumpRuntimes(host, opponent, ally, 3s, [&] {
        for (const auto *runtime : {&host, &ally}) {
            const auto snapshot = runtime->snapshot();
            if (snapshot.journey != Client::NetworkJourney::Match || !snapshot.failure.empty()
                || !snapshot.canonical || snapshot.canonical->phase != Network::Replication::Phase::ActiveRound
                || snapshot.canonical->roundEndCountdown != 0 || !chargedArchers(snapshot)
                || snapshot.canonical->matchId != before.matchId
                || !snapshot.canonical->round || !before.round
                || snapshot.canonical->round->roundId != before.round->roundId
                || !snapshot.canonical->score.winner.winnerPlayerIds.empty()
                || snapshot.canonical->score.winner.winningTeam != 0
                || snapshot.canonical->score.winner.noWinner) return false;
            const auto removed = std::find_if(snapshot.canonical->players.begin(), snapshot.canonical->players.end(),
                    [opposingId](const auto &slot) { return slot.playerId == opposingId; });
            if (removed == snapshot.canonical->players.end()
                || removed->lifeState != Network::Replication::LifeState::Departed) return false;
            for (const auto &[id, previousAmmo] : ammo) {
                const auto archer = std::find_if(snapshot.canonical->players.begin(), snapshot.canonical->players.end(),
                        [id](const auto &slot) { return slot.playerId == id; });
                if (archer == snapshot.canonical->players.end() || archer->ammunition != previousAmmo) return false;
            }
            // Require a later live tick after this peer first confirms removal,
            // not merely a stale charged snapshot from before Leave was applied.
            const auto observed = departureTicks.emplace(runtime, snapshot.canonical->phaseTime).first->second;
            if (snapshot.canonical->phaseTime <= observed) return false;
        }
        return true;
    });
    if (!departureConfirmed) {
        std::ostringstream detail;
        detail << "expected-departed=" << opposingId << ";match=" << before.matchId
               << ";round=" << (before.round ? before.round->roundId : 0) << '\n';
        for (const auto *runtime : {&host, &opponent, &ally}) {
            const auto snapshot = runtime->snapshot();
            detail << "peer=" << snapshot.localParticipantId << ";journey=" << unsigned(snapshot.journey)
                   << ";failure=" << snapshot.failure;
            if (snapshot.canonical) {
                const auto &state = *snapshot.canonical;
                detail << ";phase=" << unsigned(state.phase) << ";tick=" << state.phaseTime
                       << ";match=" << state.matchId << ";round=" << (state.round ? state.round->roundId : 0)
                       << ";countdown=" << state.roundEndCountdown;
                for (const auto &participant : state.participants)
                    detail << ";participant=" << participant.participantId << ":connection=" << unsigned(participant.connection);
                for (const auto &slot : state.players)
                    detail << ";player=" << slot.playerId << ":life-state=" << unsigned(slot.lifeState)
                           << ":ammo=" << slot.ammunition << ":charge=" << slot.charge << ":actions=" << slot.actionMask;
            }
            detail << '\n';
        }
        Test::fail("charged archers retain live solo state after confirmed opponent departure",
                   __FILE__, __LINE__, detail.str());
    }
    input.setPressed(SDLK_q, false); input.setPressed(SDLK_u, false);
    const bool firedOnRelease = pumpRuntimes(host, opponent, ally, 500ms, [&] {
        for (const auto *runtime : {&host, &ally}) {
            const auto snapshot = runtime->snapshot();
            if (snapshot.journey != Client::NetworkJourney::Match || !snapshot.failure.empty()
                || !snapshot.canonical || snapshot.canonical->phase != Network::Replication::Phase::ActiveRound
                || snapshot.canonical->roundEndCountdown != 0) return false;
            for (const auto &[id, previousAmmo] : ammo) {
                const auto slot = std::find_if(snapshot.canonical->players.begin(), snapshot.canonical->players.end(),
                        [id](const auto &player) { return player.playerId == id; });
                if (slot == snapshot.canonical->players.end() || slot->charge >= 32768 || slot->actionMask != 0
                    || slot->ammunition != previousAmmo - 1) return false;
                const auto score = std::find_if(snapshot.canonical->score.players.begin(), snapshot.canonical->score.players.end(),
                        [id](const auto &row) { return row.playerId == id; });
                if (score == snapshot.canonical->score.players.end() || score->shots != 1) return false;
                if (!snapshot.host && std::none_of(snapshot.presentationEvents.begin(), snapshot.presentationEvents.end(),
                        [id](const auto &event) { return event.playerId == id && event.type == "shot-fired"; })) return false;
            }
        }
        return true;
    });
    if (!firedOnRelease) {
        std::ostringstream detail;
        for (const auto *runtime : {&host, &ally}) {
            const auto snapshot = runtime->snapshot();
            detail << "host=" << snapshot.host << ";journey=" << static_cast<unsigned>(snapshot.journey)
                   << ";status=" << snapshot.status << ";failure=" << snapshot.failure;
            if (snapshot.canonical) {
                detail << ";countdown=" << snapshot.canonical->roundEndCountdown;
                for (const auto &slot : snapshot.canonical->players)
                    detail << ";player=" << slot.playerId << ":ammo=" << slot.ammunition
                           << ":charge=" << slot.charge << ":mask=" << slot.actionMask;
            }
            for (const auto &event : snapshot.presentationEvents)
                detail << ";event=" << event.type << ":player=" << event.playerId;
            detail << '\n';
        }
        Test::fail("host and guest fire charged bows during continued solo play", __FILE__, __LINE__, detail.str());
    }
    const auto endBegan = std::chrono::steady_clock::now();
    std::optional<std::chrono::steady_clock::time_point> cleanedAt;
    host.endSession();
    D6R_REQUIRE(pumpRuntimes(host, opponent, ally, 5s, [&] {
        const auto hostSnapshot = host.snapshot();
        if (!cleanedAt && host.supervisor && hostSnapshot.journey == Client::NetworkJourney::Inactive) {
            const auto service = host.supervisor->snapshot();
            if (service.cleanupComplete && service.state == Client::HostServiceState::NoService)
                cleanedAt = std::chrono::steady_clock::now();
        }
        return cleanedAt && hostSnapshot.journey == Client::NetworkJourney::Inactive
               && ally.snapshot().journey == Client::NetworkJourney::HostEnded;
    }));
    D6R_REQUIRE(cleanedAt && *cleanedAt - endBegan < 3s);
}

D6R_TEST_CASE("PR83 menu Team preferences converge then fourteen host slots and guest sustain release edges") {
    using namespace std::chrono_literals;
    const auto caseStarted = std::chrono::steady_clock::now();
    char name[] = "duel6r-pr83-capacity-tests";
    char *arguments[] = {name};
    Application application(1, arguments);
    const auto root = std::filesystem::temp_directory_path()
            / ("duel6r-pr83-capacity-" + std::to_string(::getpid()));
    D6R_REQUIRE(std::filesystem::create_directory(root));
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
    } cleanup{root};
    std::filesystem::create_directory(root / "data");
    std::filesystem::create_directory(root / "levels");
    for (const auto *file : {"blocks.json", "config.script"})
        std::filesystem::copy_file(std::filesystem::path(D6R_TEST_RESOURCE_DIR) / "data" / file, root / "data" / file);
    {
        // A long input-rate test must not mistake an arena hazard killing an
        // idle player for rejected release input. Keep all fifteen slots alive.
        std::ofstream level(root / "levels/capacity.json");
        level << "{\"width\":40,\"height\":6,\"blocks\":[";
        for (unsigned y = 0; y < 6; ++y) for (unsigned x = 0; x < 40; ++x) {
            if (y || x) level << ',';
            level << ((x == 0 || x == 39 || y == 0 || y == 5) ? 1 : 0);
        }
        level << "],\"elevators\":[]}";
        D6R_REQUIRE(level.good());
    }
    NetworkMenu menu(*application.service, application.gameResources, {}, [] {});
    Client::NetworkSessionRuntime guest, unused;
    auto &host = menu.runtime;
    const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
    std::vector<std::unique_ptr<PlayerControls>> controls;
    Input input(application.console);
    for (unsigned index = 0; index < 15; ++index) {
        // Independent real keyboard controls; crouch is harmless on the arena
        // floor and its accepted mask exposes both press and release per slot.
        controls.push_back(PlayerControls::keyboardControls("QA", input,
                SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_a + index,
                SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN));
        if (index < 14) menu.localPlayers.push_back({"Host " + std::to_string(index), controls.back().get(), "QA"});
    }
    menu.hostSetup.localPlayerNames.clear();
    for (const auto &slot : menu.localPlayers) {
        menu.hostSetup.localPlayerNames.push_back(slot.name);
        menu.hostSetup.localPlayerAppearances.push_back(slot.appearance);
    }
    menu.hostSetup.mode = "Team deathmatch";
    menu.hostSetup.teamCount = 4;
    menu.hostSetup.friendlyFire = true;
    menu.hostSetup.fixedLevel = "levels/capacity.json";
    menu.hostSetup.quickLiquid = false;
    menu.preferredTeamCount = 4;
    menu.preferredFriendlyFire = true;
    D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, root.string(),
                              menu.hostSetup, menu.localPlayers));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    D6R_REQUIRE(guest.join(endpoint, root.string(), {{"Guest", controls.back().get(), "QA"}}));
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
        return guest.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    for (const std::string mode : {"Deathmatch", "Predator", "Team deathmatch"}) {
        host.setReady(true); guest.setReady(true);
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] {
            return everyParticipantReady(host.snapshot(), true);
        }));
        menu.focus = 2 * 14 + 1; // Mode, after fourteen person/control pairs and Ready.
        application.keyEvent(menu, KeyPressEvent(SDLK_RETURN, SysEvent::ButtonState::PRESSED, 0));
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] {
            for (auto *runtime : {&host, &guest}) {
                const auto snapshot = runtime->snapshot();
                if (!snapshot.canonical || snapshot.canonical->settings.mode != mode
                    || snapshot.canonical->settings.teamCount != (mode == "Team deathmatch" ? 4 : 0)
                    || snapshot.canonical->settings.friendlyFire != (mode == "Team deathmatch")
                    || !everyParticipantReady(snapshot, false)) return false;
            }
            return true;
        }));
        // A subsequent unrelated edit must not disappear into an invalid draft.
        const auto previousRounds = menu.hostSetup.roundLimit;
        menu.focus = 2 * 14 + 1 + 5;
        application.keyEvent(menu, KeyPressEvent(SDLK_RETURN, SysEvent::ButtonState::PRESSED, 0));
        D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] {
            return guest.snapshot().canonical->settings.roundLimit == previousRounds + 1;
        }));
    }
    host.setReady(true); guest.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 5s, [&] { return everyParticipantReady(host.snapshot(), true); }));
    host.startMatch();
    D6R_REQUIRE(pumpRuntimes(host, guest, unused, 10s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Match
               && guest.snapshot().journey == Client::NetworkJourney::Match;
    }));
    const auto initialTick = host.snapshot().canonical->phaseTime;
    const auto ids = host.snapshot().canonical->participants.front().ownedPlayerIds;
    D6R_REQUIRE_EQ(14u, ids.size());
    std::size_t edges = 0;
    for (unsigned step = 0; step < 120; ++step) {
        for (unsigned index = 0; index < 15; ++index)
            input.setPressed(SDLK_a + index, (step + index) % 2 == 0);
        const auto until = std::chrono::steady_clock::now() + 300ms;
        const bool converged = pumpRuntimes(host, guest, unused, 250ms, [&] {
            const auto snapshot = guest.snapshot();
            if (!snapshot.canonical || snapshot.canonical->players.size() != 15) return false;
            for (const auto &slot : snapshot.canonical->players) {
                if (slot.lifeState != Network::Replication::LifeState::Alive) return false;
                const auto found = std::find(ids.begin(), ids.end(), slot.playerId);
                const auto index = found == ids.end() ? 14u : static_cast<unsigned>(found - ids.begin());
                const auto expected = (step + index) % 2 == 0 ? Network::Input::Crouch : 0u;
                if (slot.actionMask != expected) return false;
            }
            return true;
        });
        if (!converged) {
            std::ostringstream detail;
            detail << "step=" << step;
            for (const auto *runtime : {&host, &guest}) {
                const auto snapshot = runtime->snapshot();
                detail << ";host=" << snapshot.host << ";journey=" << static_cast<unsigned>(snapshot.journey)
                       << ";failure=" << snapshot.failure;
                if (snapshot.canonical) {
                    detail << ";tick=" << snapshot.canonical->phaseTime;
                    for (const auto &slot : snapshot.canonical->players)
                        detail << ";player=" << slot.playerId << ":life=" << static_cast<unsigned>(slot.lifeState)
                               << ":mask=" << slot.actionMask;
                }
            }
            Test::fail("all fifteen slots converge under sustained input", __FILE__, __LINE__, detail.str());
        }
        ++edges;
        // Continue pumping at normal frame cadence after convergence; a test
        // that stops the producer on each early success hides growing backlog.
        while (std::chrono::steady_clock::now() < until) {
            host.update(); guest.update();
            std::this_thread::sleep_for(5ms);
        }
        try {
            D6R_REQUIRE(host.snapshot().journey == Client::NetworkJourney::Match);
            D6R_REQUIRE(guest.snapshot().journey == Client::NetworkJourney::Match);
        } catch (...) {
            // Failure-only observations: never pump, retry, or replace the original assertion.
            try {
                const auto bounded = [](const std::string &text) {
                    auto result = text.substr(0, 160);
                    for (auto &character : result)
                        if (static_cast<unsigned char>(character) < 32) character = '?';
                    return result;
                };
                std::ostringstream detail;
                detail << "PR83 capacity Match assertion;step=" << step << ";elapsed_ms="
                       << std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - caseStarted).count();
                for (const auto *runtime : {&host, &guest}) {
                    const auto snapshot = runtime->snapshot();
                    detail << "\npeer=" << (runtime == &host ? "host" : "guest")
                           << ";journey=" << unsigned(snapshot.journey)
                           << ";status=" << bounded(snapshot.status) << ";failure=" << bounded(snapshot.failure);
                    if (snapshot.canonical) {
                        const auto &state = *snapshot.canonical;
                        detail << ";phase=" << unsigned(state.phase) << ";tick=" << state.phaseTime
                               << ";round=" << unsigned(state.currentRoundNumber)
                               << ";round_id=" << (state.round ? state.round->roundId : 0)
                               << ";players=" << state.players.size();
                        for (std::size_t index = 0; index < std::min<std::size_t>(15, state.players.size()); ++index) {
                            const auto &slot = state.players[index];
                            detail << ";player=" << slot.playerId << ":life=" << unsigned(slot.lifeState)
                                   << ":mask=" << slot.actionMask;
                        }
                    } else detail << ";canonical=unavailable";
                }
                // These objects are already exposed by this existing test harness.
                if (host.supervisor) {
                    const auto service = host.supervisor->snapshot();
                    detail << "\nhost-service-state=" << unsigned(service.state)
                           << ";outcome=" << unsigned(service.outcome)
                           << ";stop_reason=" << unsigned(service.stopReason)
                           << ";cleanup=" << service.cleanupComplete;
                } else detail << "\nhost-service=unavailable";
                if (host.hostInput) {
                    detail << ";input-policy-violation=" << host.hostInput->policyViolation();
                    const auto outcome = host.hostInput->lastOutcome();
                    if (outcome) detail << ";input-outcome=" << unsigned(outcome->category)
                                        << ";effective_tick=" << outcome->effectiveTick;
                    else detail << ";input-outcome=unavailable";
                } else detail << ";host-input=unavailable";
                std::cerr << detail.str() << std::endl;
            } catch (...) {
                try { std::cerr << "PR83 capacity failure context unavailable" << std::endl; } catch (...) {}
            }
            throw;
        }
    }
    D6R_REQUIRE_EQ(120u, edges);
    D6R_REQUIRE(host.snapshot().canonical->phaseTime > initialTick + 1800);
    D6R_REQUIRE(guest.snapshot().canonical->phaseTime > initialTick + 1800);
    D6R_REQUIRE(host.hostInput && !host.hostInput->policyViolation());
    host.endSession();
    const bool shutdownConverged = pumpRuntimes(host, guest, unused, 5s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Inactive
               && guest.snapshot().journey == Client::NetworkJourney::HostEnded;
    });
    if (!shutdownConverged) {
        std::ostringstream detail;
        detail << "host-journey=" << static_cast<unsigned>(host.snapshot().journey)
               << ";guest-journey=" << static_cast<unsigned>(guest.snapshot().journey)
               << ";host-inactive=" << (host.snapshot().journey == Client::NetworkJourney::Inactive)
               << ";guest-host-ended=" << (guest.snapshot().journey == Client::NetworkJourney::HostEnded);
        Test::fail("host and guest converge after intentional End", __FILE__, __LINE__, detail.str());
    }
}

D6R_TEST_CASE("NET-VIS committed person recovery preserves ordered control and readiness commands") {
    Client::NetworkSessionRuntime runtime;
    runtime.current.localParticipantId = 17;
    auto committed = player("Committed B"); committed.appearance = Test::appearance(4);
    runtime.players = {committed}; runtime.ownedPlayerBindings = {{301, 0}};
    auto state = canonical(91, Network::Replication::Phase::Lobby);
    state.participants = {{17, false, Network::Replication::ConnectionState::Connected, false, {301}}};
    Network::Replication::PlayerState slot;
    slot.playerId = 301; slot.ownerParticipantId = 17;
    slot.displayName = committed.name; slot.appearance = committed.appearance;
    state.players = {slot};
    runtime.current.canonical = state;
    runtime.localConfigurationChanged(); runtime.setReady(true);
    const auto pending = runtime.pendingGuestCommands;
    runtime.current.journey = Client::NetworkJourney::Reconnecting;
    runtime.restoringOwnedConfiguration = true;
    runtime.applyCanonical(state);
    D6R_REQUIRE_EQ(pending, runtime.pendingGuestCommands);
    const auto restored = runtime.takeRestoredLocalPlayers();
    D6R_REQUIRE(restored && restored->front().name == committed.name);
    D6R_REQUIRE(restored->front().appearance == committed.appearance);
    D6R_REQUIRE(!runtime.takeRestoredLocalPlayers());
    runtime.reset();
    D6R_REQUIRE(!runtime.restoringOwnedConfiguration && !runtime.takeRestoredLocalPlayers());
}

namespace {
void verifyLostOwnedEditRecovery(bool changeControl) {
    using namespace std::chrono_literals;
    // Keep the real secure adapter owner alive through both admission/reconnect.
    Server::HeadlessServer adapterOwner(Server::ServerConfig{});
    const auto factory = (adapterOwner.*admissionDependenciesMember(AdmissionDependenciesMember{})).clientFactory;
    const auto loss = std::make_shared<OwnedEditLoss>();
    char name[] = "duel6r-owned-edit-recovery-tests"; char *arguments[] = {name};
    Application application(1, arguments);
    NetworkMenu menu(*application.service, application.gameResources, {}, [] {});
    Client::NetworkSessionRuntime host, observer;
    auto &guest = menu.runtime;
    guest.guestClientFactory = [factory, loss] {
        return std::make_unique<LostOwnedEditClient>(factory(), loss);
    };
    unsigned resolutions = 0;
    // These names have no matched profile. Distinct deterministic draws model
    // the random branch and make an accidental second resolution observable.
    menu.resolveAppearance = [&](const auto &) { return Test::appearance(++resolutions); };
    auto a = player("Unmatched A"), c = player("Unmatched C");
    a.appearance = menu.resolveAppearance(a.name); c.appearance = menu.resolveAppearance(c.name);
    const auto &controls = application.service->getControlsManager().get(0);
    a.controls = &controls; a.controlDescription = controls.getDescription();
    menu.localPlayers = {a, c};
    menu.availablePersons = {a.name, "Unmatched B", c.name, "Unmatched D"};
    const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
    auto h = player("Recovery Host"), o = player("Recovery Observer");
    h.appearance = Test::appearance(8); o.appearance = Test::appearance(9);
    Network::HostComposition::Setup setup;
    setup.localPlayerNames = {h.name}; setup.fixedLevel = "levels/duel_16.json";
    D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {h}));
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 10s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Lobby;
    }));
    D6R_REQUIRE(guest.join(endpoint, D6R_TEST_RESOURCE_DIR, menu.localPlayers));
    D6R_REQUIRE(observer.join(endpoint, D6R_TEST_RESOURCE_DIR, {o}));
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 10s, [&] {
        return guest.snapshot().journey == Client::NetworkJourney::Lobby
            && observer.snapshot().journey == Client::NetworkJourney::Lobby
            && host.snapshot().canonical->players.size() == 4;
    }));
    const auto participant = guest.snapshot().localParticipantId;
    const auto hostParticipant = host.snapshot().localParticipantId;
    const auto observerParticipant = observer.snapshot().localParticipantId;
    const auto slotFor = [](const auto &snapshot, const auto &name) {
        const auto found = std::find_if(snapshot.canonical->players.begin(), snapshot.canonical->players.end(),
            [&](const auto &slot) { return slot.displayName == name; });
        D6R_REQUIRE(found != snapshot.canonical->players.end()); return *found;
    };
    const auto originalA = slotFor(host.snapshot(), a.name);
    const auto originalC = slotFor(host.snapshot(), c.name);
    host.moveRosterPlayer(originalA.playerId, 1);
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 5s, [&] {
        return slotFor(guest.snapshot(), a.name).rosterPosition != originalA.rosterPosition;
    }));
    host.setReady(true); observer.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 5s, [&] {
        return participantReady(host.snapshot(), hostParticipant)
            && participantReady(host.snapshot(), observerParticipant)
            && !participantReady(host.snapshot(), participant);
    }));

    loss->armed = true;
    menu.cyclePerson(0, 1); // Optimistic editor B, with an uncommitted new draw.
    D6R_REQUIRE_EQ(std::string("Unmatched B"), menu.localPlayers[0].name);
    D6R_REQUIRE_EQ(3u, resolutions);
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 3s, [&] { return loss->enqueued.load(); }));
    if (changeControl) {
        D6R_REQUIRE(application.service->getControlsManager().getNumAvailable() > 1);
        menu.cycleControl(0, 1); // Effective controls survive even when the person edit does not.
        D6R_REQUIRE(menu.localPlayers[0].controls != a.controls);
        D6R_REQUIRE(menu.localPlayers[0].controlDescription != a.controlDescription);
    }
    const auto retainedControls = menu.localPlayers[0];
    guest.setReady(true); // Must not replay readiness based on the discarded edit.
    {
        std::lock_guard<std::mutex> lock(guest.mutex);
        D6R_REQUIRE_EQ(changeControl ? 3u : 2u, guest.pendingGuestCommands.size());
        const auto edit = Network::HostComposition::deserialize(guest.pendingGuestCommands.front());
        D6R_REQUIRE(edit && edit->kind == Network::HostComposition::Kind::UpdateOwnedPersons);
        if (changeControl) {
            const auto changed = Network::Lifecycle::deserializeParticipantAction(guest.pendingGuestCommands[1]);
            D6R_REQUIRE(changed && changed->kind == Network::Lifecycle::ParticipantActionKind::ConfigurationChanged);
        }
        const auto ready = Network::Lifecycle::deserializeParticipantAction(guest.pendingGuestCommands.back());
        D6R_REQUIRE(ready && ready->kind == Network::Lifecycle::ParticipantActionKind::Ready);
    }
    loss->release = true;
    // Deliberately do not call menu.update: reconnect may complete between UI
    // frames. The accepted configuration must still be delivered durably.
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 10s, [&] {
        std::lock_guard<std::mutex> lock(guest.mutex);
        return loss->discarded && guest.restoredLocalPlayers
            && guest.current.journey == Client::NetworkJourney::Lobby;
    }));
    D6R_REQUIRE(loss->clients >= 2);
    D6R_REQUIRE_EQ(participant, guest.snapshot().localParticipantId);
    D6R_REQUIRE_EQ(std::string("Unmatched B"), menu.localPlayers[0].name);
    D6R_REQUIRE(slotFor(host.snapshot(), a.name).appearance == a.appearance);
    D6R_REQUIRE(slotFor(observer.snapshot(), c.name).appearance == c.appearance);

    menu.availablePersons = {a.name};
    menu.cyclePerson(0, 1); // Original A is now a genuine no-op, not a new draw Y.
    D6R_REQUIRE_EQ(a.name, menu.localPlayers[0].name);
    D6R_REQUIRE(menu.localPlayers[0].appearance == a.appearance);
    D6R_REQUIRE_EQ(c.name, menu.localPlayers[1].name);
    D6R_REQUIRE(menu.localPlayers[1].appearance == c.appearance);
    D6R_REQUIRE_EQ(retainedControls.controls, menu.localPlayers[0].controls);
    D6R_REQUIRE_EQ(retainedControls.controlDescription, menu.localPlayers[0].controlDescription);
    D6R_REQUIRE_EQ(3u, resolutions);
    D6R_REQUIRE_EQ(std::vector<std::string>({a.name, c.name}), menu.hostSetup.localPlayerNames);
    D6R_REQUIRE_EQ(std::vector<PlayerAppearance>({a.appearance, c.appearance}), menu.hostSetup.localPlayerAppearances);
    if (changeControl) {
        D6R_REQUIRE(pumpRuntimes(host, guest, observer, 5s, [&] {
            return everyParticipantReady(host.snapshot(), false)
                && everyParticipantReady(guest.snapshot(), false)
                && everyParticipantReady(observer.snapshot(), false);
        }));
    }
    D6R_REQUIRE(!pumpRuntimes(host, guest, observer, 250ms, [] { return false; }));
    D6R_REQUIRE(guest.snapshot().journey == Client::NetworkJourney::Lobby);
    D6R_REQUIRE(!participantReady(host.snapshot(), participant));
    D6R_REQUIRE_EQ(!changeControl, participantReady(host.snapshot(), hostParticipant));
    D6R_REQUIRE_EQ(!changeControl, participantReady(host.snapshot(), observerParticipant));
    {
        std::lock_guard<std::mutex> lock(guest.mutex);
        D6R_REQUIRE(guest.pendingGuestCommands.empty());
        D6R_REQUIRE(guest.players[0].appearance == a.appearance);
        D6R_REQUIRE_EQ(retainedControls.controls, guest.players[0].controls);
        D6R_REQUIRE_EQ(retainedControls.controlDescription, guest.players[0].controlDescription);
    }
    {
        std::lock_guard<std::mutex> lock(loss->mutex);
        const std::vector<Network::Lifecycle::ParticipantActionKind> expected = changeControl
            ? std::vector{Network::Lifecycle::ParticipantActionKind::ConfigurationChanged}
            : std::vector<Network::Lifecycle::ParticipantActionKind>{};
        D6R_REQUIRE_EQ(expected, loss->acceptedActions);
    }
    if (changeControl) {
        guest.setReady(true); // A new vote follows, never precedes, retained control invalidation.
        D6R_REQUIRE(pumpRuntimes(host, guest, observer, 5s, [&] {
            return participantReady(host.snapshot(), participant)
                && !participantReady(host.snapshot(), hostParticipant)
                && !participantReady(host.snapshot(), observerParticipant);
        }));
        std::lock_guard<std::mutex> lock(loss->mutex);
        D6R_REQUIRE_EQ(std::vector({Network::Lifecycle::ParticipantActionKind::ConfigurationChanged,
                                   Network::Lifecycle::ParticipantActionKind::Ready}), loss->acceptedActions);
    }

    menu.availablePersons = {c.name, "Unmatched D"};
    menu.cyclePerson(1, 1); // Editing another slot must not resend stale B/Y.
    const auto d = menu.localPlayers[1];
    D6R_REQUIRE_EQ(4u, resolutions);
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 5s, [&] {
        const auto snapshot = observer.snapshot();
        return std::any_of(snapshot.canonical->players.begin(), snapshot.canonical->players.end(), [&](const auto &slot) {
            return slot.playerId == originalC.playerId && slot.displayName == d.name && slot.appearance == d.appearance;
        }) && everyParticipantReady(snapshot, false);
    }));
    for (const auto *runtime: {&host, &guest, &observer}) {
        const auto snapshot = runtime->snapshot();
        const auto restoredA = slotFor(snapshot, a.name);
        D6R_REQUIRE_EQ(originalA.playerId, restoredA.playerId);
        D6R_REQUIRE_EQ(participant, restoredA.ownerParticipantId);
        D6R_REQUIRE(restoredA.appearance == a.appearance);
        D6R_REQUIRE(slotFor(snapshot, h.name).appearance == h.appearance);
        D6R_REQUIRE(slotFor(snapshot, o.name).appearance == o.appearance);
        D6R_REQUIRE(snapshot.journey == Client::NetworkJourney::Lobby);
    }
    host.endSession();
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 5s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Inactive
            && guest.snapshot().journey == Client::NetworkJourney::HostEnded;
    }));
}
}

D6R_TEST_CASE("NET-VIS lost enqueued person edit restores accepted random appearance before other owned edits") {
    verifyLostOwnedEditRecovery(false);
}

D6R_TEST_CASE("NET-VIS lost person edit retains actual control change readiness invalidation and command order") {
    verifyLostOwnedEditRecovery(true);
}

D6R_TEST_CASE("NET-VIS real owned configuration retains no-op appearance and rejects independent edits without changing peers") {
    using namespace std::chrono_literals;
    Client::NetworkSessionRuntime host, guest, observer;
    const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};
    auto hostPlayer = player("Appearance Host"), guestPlayer = player("Appearance Guest"), observerPlayer = player("Appearance Observer");
    hostPlayer.appearance = Test::appearance(1); guestPlayer.appearance = Test::appearance(2);
    observerPlayer.appearance = Test::appearance(3);
    Network::HostComposition::Setup setup;
    setup.localPlayerNames = {hostPlayer.name}; setup.fixedLevel = "levels/duel_16.json";
    D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR, setup, {hostPlayer}));
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 10s, [&] { return host.snapshot().journey == Client::NetworkJourney::Lobby; }));
    D6R_REQUIRE(guest.join(endpoint, D6R_TEST_RESOURCE_DIR, {guestPlayer}));
    D6R_REQUIRE(observer.join(endpoint, D6R_TEST_RESOURCE_DIR, {observerPlayer}));
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 10s, [&] {
        return observer.snapshot().journey == Client::NetworkJourney::Lobby
            && host.snapshot().canonical->players.size() == 3 && guest.snapshot().canonical
            && guest.snapshot().canonical->players.size() == 3;
    }));
    const auto slotFor = [](const auto &snapshot, auto participant) {
        const auto found = std::find_if(snapshot.canonical->players.begin(), snapshot.canonical->players.end(),
            [&](const auto &slot) { return slot.ownerParticipantId == participant; });
        D6R_REQUIRE(found != snapshot.canonical->players.end()); return *found;
    };
    const auto participant = guest.snapshot().localParticipantId;
    const auto original = slotFor(guest.snapshot(), participant);
    D6R_REQUIRE(original.appearance == guestPlayer.appearance);
    guest.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 5s, [&] { return participantReady(host.snapshot(), participant); }));
    guest.ownedPersonsChanged(); // Exact no-op must not clear readiness or reroll.
    D6R_REQUIRE(!pumpRuntimes(host, guest, observer, 150ms, [] { return false; }));
    D6R_REQUIRE(participantReady(host.snapshot(), participant));
    D6R_REQUIRE(slotFor(host.snapshot(), participant).appearance == original.appearance);
    guest.localConfigurationChanged();
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 5s, [&] { return !participantReady(host.snapshot(), participant); }));
    D6R_REQUIRE(slotFor(host.snapshot(), participant).appearance == original.appearance);
    guestPlayer.name = "Replaced Appearance Guest"; guestPlayer.appearance = Test::appearance(5);
    guest.rebindLocalPlayers({guestPlayer}); guest.ownedPersonsChanged();
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 5s, [&] {
        const auto slot = slotFor(observer.snapshot(), participant);
        return slot.displayName == guestPlayer.name && slot.appearance == guestPlayer.appearance;
    }));
    const auto replaced = slotFor(host.snapshot(), participant);
    D6R_REQUIRE_EQ(original.playerId, replaced.playerId); D6R_REQUIRE_EQ(original.ownerParticipantId, replaced.ownerParticipantId);
    auto independent = guestPlayer.appearance; independent.colors[8][0] ^= 255;
    {
        std::lock_guard<std::mutex> lock(guest.mutex);
        guest.pendingGuestCommands.push_back(Network::HostComposition::serializeOwnedPersons({guestPlayer.name}, {independent}));
    }
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 3s, [&] {
        return guest.snapshot().journey == Client::NetworkJourney::Reconnecting;
    }));
    D6R_REQUIRE(slotFor(host.snapshot(), participant).appearance == guestPlayer.appearance);
    D6R_REQUIRE(slotFor(observer.snapshot(), participant).appearance == guestPlayer.appearance);
    D6R_REQUIRE(slotFor(observer.snapshot(), host.snapshot().localParticipantId).appearance == hostPlayer.appearance);
    D6R_REQUIRE(host.snapshot().journey == Client::NetworkJourney::Lobby);
    D6R_REQUIRE(observer.snapshot().journey == Client::NetworkJourney::Lobby);
    host.endSession();
    D6R_REQUIRE(pumpRuntimes(host, guest, observer, 5s, [&] {
        return host.snapshot().journey == Client::NetworkJourney::Inactive && observer.snapshot().journey == Client::NetworkJourney::HostEnded;
    }));
}

D6R_TEST_CASE("NET-AC-004 NET-AC-006 NET-AC-009 NET-AC-017 three NetworkSessionRuntime participants preserve team lobby composition and survive authenticated reconnect probes") {
    using namespace std::chrono_literals;
    Client::NetworkSessionRuntime host;
    Client::NetworkSessionRuntime first;
    Client::NetworkSessionRuntime second;
    const Network::Endpoint endpoint{"127.0.0.1", unusedLoopbackPort()};

    const auto configured = [](std::string name, unsigned variant) {
        auto value = player(std::move(name)); value.appearance = Test::appearance(variant); return value;
    };
    const std::vector<Client::NetworkLocalPlayer> hostPlayers{configured("Håkon", 0), configured("Zoë", 1)};
    const std::vector<Client::NetworkLocalPlayer> firstPlayers{configured("Jiří", 2), configured("Renée", 3)};
    const std::vector<Client::NetworkLocalPlayer> secondPlayers{configured("Søren", 4), configured("Łukasz", 5)};
    Network::HostComposition::Setup setup;
    setup.localPlayerNames = {hostPlayers[0].name, hostPlayers[1].name};
    setup.localPlayerAppearances = {hostPlayers[0].appearance, hostPlayers[1].appearance};
    setup.mode = "Team deathmatch";
    setup.teamCount = 2;
    setup.fixedLevel = "levels/duel_01.json";
    setup.roundLimit = 3;

    D6R_REQUIRE(host.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, D6R_TEST_RESOURCE_DIR,
                               setup, hostPlayers));
    D6R_REQUIRE(pumpRuntimes(host, first, second, 10s, [&] {
        const auto snapshot = host.snapshot();
        return snapshot.journey == Client::NetworkJourney::Lobby && snapshot.canonical
               && snapshot.canonical->players.size() == 2;
    }));
    D6R_REQUIRE(first.join(endpoint, D6R_TEST_RESOURCE_DIR, firstPlayers));
    D6R_REQUIRE(second.join(endpoint, D6R_TEST_RESOURCE_DIR, secondPlayers));
    D6R_REQUIRE(pumpRuntimes(host, first, second, 10s, [&] {
        return sixPlayerLobby(host.snapshot()) && sixPlayerLobby(first.snapshot())
               && sixPlayerLobby(second.snapshot());
    }));

    const auto hostLobby = host.snapshot();
    const auto firstLobby = first.snapshot();
    const auto secondLobby = second.snapshot();
    D6R_REQUIRE(hostLobby.canonical->sessionId != 0);
    D6R_REQUIRE_EQ(hostLobby.canonical->sessionId, firstLobby.canonical->sessionId);
    D6R_REQUIRE_EQ(hostLobby.canonical->sessionId, secondLobby.canonical->sessionId);
    D6R_REQUIRE(firstLobby.localParticipantId != 0);
    D6R_REQUIRE(secondLobby.localParticipantId != 0);
    D6R_REQUIRE(firstLobby.localParticipantId != secondLobby.localParticipantId);
    D6R_REQUIRE_EQ(std::string("Team deathmatch"), hostLobby.canonical->settings.mode);
    D6R_REQUIRE_EQ(2u, hostLobby.canonical->settings.teamCount);
    D6R_REQUIRE(!hostLobby.canonical->settings.friendlyFire);

    std::vector<std::pair<Network::Replication::Identity, Network::Replication::Identity>> immutableSlots;
    std::map<Network::Replication::Identity, PlayerAppearance> expectedAppearances;
    for (const auto &slot: hostLobby.canonical->players)
        immutableSlots.emplace_back(slot.playerId, slot.ownerParticipantId);
    for (const auto *owners: {&hostPlayers, &firstPlayers, &secondPlayers})
        for (const auto &owned: *owners) {
            const auto slot = std::find_if(hostLobby.canonical->players.begin(), hostLobby.canonical->players.end(),
                [&](const auto &value) { return value.displayName == owned.name; });
            D6R_REQUIRE(slot != hostLobby.canonical->players.end());
            D6R_REQUIRE(slot->appearance == owned.appearance);
            expectedAppearances.emplace(slot->playerId, owned.appearance);
        }
    std::sort(immutableSlots.begin(), immutableSlots.end());
    const auto requireImmutableSixSlots = [&](const Client::NetworkRuntimeSnapshot &snapshot) {
        D6R_REQUIRE(sixPlayerLobby(snapshot));
        std::vector<std::pair<Network::Replication::Identity, Network::Replication::Identity>> slots;
        for (const auto &slot: snapshot.canonical->players)
            slots.emplace_back(slot.playerId, slot.ownerParticipantId);
        std::sort(slots.begin(), slots.end());
        D6R_REQUIRE(slots == immutableSlots);
        for (const auto &slot: snapshot.canonical->players)
            D6R_REQUIRE(slot.appearance == expectedAppearances.at(slot.playerId));
    };
    const auto ownedPlayerIds = [](const Client::NetworkRuntimeSnapshot &snapshot,
                                   Network::Replication::Identity participantId) {
        const auto participant = std::find_if(snapshot.canonical->participants.begin(),
                snapshot.canonical->participants.end(), [participantId](const auto &value) {
                    return value.participantId == participantId;
                });
        D6R_REQUIRE(participant != snapshot.canonical->participants.end());
        return participant->ownedPlayerIds;
    };
    const auto hostPlayerIds = ownedPlayerIds(hostLobby, hostLobby.localParticipantId);
    const auto firstPlayerIds = ownedPlayerIds(firstLobby, firstLobby.localParticipantId);
    D6R_REQUIRE_EQ(2u, hostPlayerIds.size());
    D6R_REQUIRE_EQ(2u, firstPlayerIds.size());

    const auto readyEveryone = [&] {
        host.setReady(true); first.setReady(true); second.setReady(true);
        D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
            return everyParticipantReady(host.snapshot(), true)
                   && everyParticipantReady(first.snapshot(), true)
                   && everyParticipantReady(second.snapshot(), true);
        }));
    };
    const auto hostTransition = [&](const std::string &mode, std::uint8_t teamCount,
                                    bool friendlyFire) {
        readyEveryone();
        setup.mode = mode;
        setup.teamCount = teamCount;
        setup.friendlyFire = friendlyFire;
        host.updateHostSetup(setup);
        D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
            for (const auto *runtime: {&host, &first, &second}) {
                const auto snapshot = runtime->snapshot();
                if (!sixPlayerLobby(snapshot) || snapshot.canonical->settings.mode != mode
                    || snapshot.canonical->settings.teamCount != teamCount
                    || snapshot.canonical->settings.friendlyFire != friendlyFire
                    || !everyParticipantReady(snapshot, false)) return false;
                if (snapshot.canonical->score.teamTotals.size() != teamCount
                    || snapshot.canonical->score.teamRanking.size() != teamCount) return false;
                for (std::size_t team = 0; team < teamCount; ++team)
                    if (snapshot.canonical->score.teamRanking[team] != team + 1) return false;
            }
            return true;
        }));
        requireImmutableSixSlots(host.snapshot());
        requireImmutableSixSlots(first.snapshot());
        requireImmutableSixSlots(second.snapshot());
    };

    hostTransition("Team deathmatch", 3, true);
    hostTransition("Team deathmatch", 4, false);
    hostTransition("Predator", 0, false);
    hostTransition("Deathmatch", 0, false);
    hostTransition("Team deathmatch", 2, true);

    readyEveryone();
    host.setReady(false);
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        return !participantReady(host.snapshot(), hostLobby.localParticipantId)
               && participantReady(host.snapshot(), firstLobby.localParticipantId)
               && participantReady(host.snapshot(), secondLobby.localParticipantId);
    }));
    host.setReady(true);
    first.setReady(false);
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        return participantReady(host.snapshot(), hostLobby.localParticipantId)
               && !participantReady(host.snapshot(), firstLobby.localParticipantId)
               && participantReady(host.snapshot(), secondLobby.localParticipantId);
    }));
    first.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        return everyParticipantReady(host.snapshot(), true);
    }));

    first.localConfigurationChanged();
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        return everyParticipantReady(host.snapshot(), false)
               && everyParticipantReady(first.snapshot(), false)
               && everyParticipantReady(second.snapshot(), false);
    }));
    readyEveryone();
    host.localConfigurationChanged();
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        return everyParticipantReady(host.snapshot(), false)
               && everyParticipantReady(first.snapshot(), false)
               && everyParticipantReady(second.snapshot(), false);
    }));

    readyEveryone();
    first.rebindLocalPlayers({player("Guest Renamed One"), player("Guest Renamed Two")});
    first.ownedPersonsChanged();
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        const auto snapshot = host.snapshot();
        if (!snapshot.canonical || !everyParticipantReady(snapshot, false)) return false;
        std::map<Network::Replication::Identity, std::string> names;
        for (const auto &slot: snapshot.canonical->players) names[slot.playerId] = slot.displayName;
        return names[firstPlayerIds[0]] == "Guest Renamed One"
               && names[firstPlayerIds[1]] == "Guest Renamed Two";
    }));
    expectedAppearances[firstPlayerIds[0]] = PlayerAppearance{};
    expectedAppearances[firstPlayerIds[1]] = PlayerAppearance{};
    requireImmutableSixSlots(host.snapshot());

    readyEveryone();
    setup.localPlayerNames = {"Host Renamed One", "Host Renamed Two"};
    host.updateHostSetup(setup);
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        const auto snapshot = host.snapshot();
        if (!snapshot.canonical || !everyParticipantReady(snapshot, false)) return false;
        std::map<Network::Replication::Identity, std::string> names;
        for (const auto &slot: snapshot.canonical->players) names[slot.playerId] = slot.displayName;
        return names[hostPlayerIds[0]] == "Host Renamed One"
               && names[hostPlayerIds[1]] == "Host Renamed Two";
    }));
    requireImmutableSixSlots(host.snapshot());

    readyEveryone();
    std::map<Network::Replication::Identity, std::uint8_t> positionsBefore;
    const auto beforeRosterMove = host.snapshot();
    D6R_REQUIRE(beforeRosterMove.canonical.has_value());
    for (const auto &slot: beforeRosterMove.canonical->players)
        positionsBefore[slot.playerId] = slot.rosterPosition;
    const auto movedPlayer = beforeRosterMove.canonical->players.front().playerId;
    host.moveRosterPlayer(movedPlayer, 1);
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        const auto snapshot = host.snapshot();
        if (!snapshot.canonical || !everyParticipantReady(snapshot, false)) return false;
        const auto moved = std::find_if(snapshot.canonical->players.begin(),
                snapshot.canonical->players.end(), [&](const auto &slot) {
                    return slot.playerId == movedPlayer;
                });
        return moved != snapshot.canonical->players.end()
               && moved->rosterPosition != positionsBefore.at(movedPlayer);
    }));
    requireImmutableSixSlots(host.snapshot());
    requireImmutableSixSlots(first.snapshot());
    requireImmutableSixSlots(second.snapshot());
    const bool configurationConverged = pumpRuntimes(host, first, second, 5s, [&] {
        const auto hostNow = host.snapshot();
        const auto firstNow = first.snapshot();
        const auto secondNow = second.snapshot();
        return everyParticipantReady(hostNow, false)
               && lobbyConfigurationFingerprint(hostNow) == lobbyConfigurationFingerprint(firstNow)
               && lobbyConfigurationFingerprint(hostNow) == lobbyConfigurationFingerprint(secondNow);
    });
    if (!configurationConverged) {
        const auto hostNow = host.snapshot();
        const auto firstNow = first.snapshot();
        const auto secondNow = second.snapshot();
        Duel6::Test::fail("lobby configuration converged", __FILE__, __LINE__,
                "host=" + lobbyConfigurationFingerprint(hostNow)
                + "\nfirst=" + lobbyConfigurationFingerprint(firstNow)
                + "\nsecond=" + lobbyConfigurationFingerprint(secondNow));
    }

    const auto guestBefore = canonicalFingerprint(first.snapshot());
    auto unauthorizedGuestSetup = setup;
    unauthorizedGuestSetup.teamCount = 3;
    first.updateHostSetup(unauthorizedGuestSetup);
    D6R_REQUIRE(pumpRuntimes(host, first, second, 250ms, [&] { return false; }) == false);
    D6R_REQUIRE_EQ(guestBefore, canonicalFingerprint(first.snapshot()));

    const auto rejectHostCommandWithoutMutation = [&](std::vector<std::uint8_t> command) {
        const auto hostBefore = canonicalFingerprint(host.snapshot());
        const auto firstBefore = canonicalFingerprint(first.snapshot());
        const auto secondBefore = canonicalFingerprint(second.snapshot());
        {
            std::lock_guard<std::mutex> lock(host.mutex);
            host.pendingHostCommands.push_back(std::move(command));
        }
        D6R_REQUIRE(pumpRuntimes(host, first, second, 250ms, [&] { return false; }) == false);
        D6R_REQUIRE(host.snapshot().journey == Client::NetworkJourney::Lobby);
        D6R_REQUIRE_EQ(hostBefore, canonicalFingerprint(host.snapshot()));
        D6R_REQUIRE_EQ(firstBefore, canonicalFingerprint(first.snapshot()));
        D6R_REQUIRE_EQ(secondBefore, canonicalFingerprint(second.snapshot()));
    };

    rejectHostCommandWithoutMutation({0x44, 0x36, 0x48});

    auto invalidNonTeam = setup;
    invalidNonTeam.mode = "Deathmatch";
    invalidNonTeam.teamCount = 0;
    invalidNonTeam.friendlyFire = false;
    auto invalidNonTeamPayload = Network::HostComposition::serializeSetupUpdate(invalidNonTeam);
    std::size_t teamOffset = 9;
    for (const auto &name: invalidNonTeam.localPlayerNames) teamOffset += 2 + name.size() + 32;
    teamOffset += 2 + invalidNonTeam.mode.size();
    D6R_REQUIRE(teamOffset < invalidNonTeamPayload.size());
    invalidNonTeamPayload[teamOffset] = 2;
    rejectHostCommandWithoutMutation(std::move(invalidNonTeamPayload));

    auto slotChanging = setup;
    slotChanging.localPlayerNames.resize(1);
    slotChanging.localPlayerAppearances.resize(1);
    rejectHostCommandWithoutMutation(Network::HostComposition::serializeSetupUpdate(slotChanging));
    rejectHostCommandWithoutMutation(Network::HostComposition::serializeRosterMove(
            (std::numeric_limits<Network::Replication::Identity>::max)(), 1));

    // A valid command after rejected inputs proves the host session remains usable.
    hostTransition("Team deathmatch", 3, false);

    first.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        return participantReady(host.snapshot(), firstLobby.localParticipantId)
               && participantReady(first.snapshot(), firstLobby.localParticipantId)
               && participantReady(second.snapshot(), firstLobby.localParticipantId);
    }));
    D6R_REQUIRE(first.snapshot().journey == Client::NetworkJourney::Lobby);
    D6R_REQUIRE(second.snapshot().journey == Client::NetworkJourney::Lobby);

    second.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        for (const auto *runtime: {&host, &first, &second}) {
            const auto snapshot = runtime->snapshot();
            if (!sixPlayerLobby(snapshot)
                || !participantReady(snapshot, firstLobby.localParticipantId)
                || !participantReady(snapshot, secondLobby.localParticipantId)) return false;
        }
        return true;
    }));

    const auto readyProbeDeadline = std::chrono::steady_clock::now() + 1200ms;
    while (std::chrono::steady_clock::now() < readyProbeDeadline) {
        host.update(); first.update(); second.update();
        D6R_REQUIRE(sixPlayerLobby(first.snapshot()));
        D6R_REQUIRE(sixPlayerLobby(second.snapshot()));
        std::this_thread::sleep_for(5ms);
    }

    // A correctly framed action authenticated to the wrong session must close only
    // the offender. The runtime must consume its reconnect grant, restore the same
    // participant and canonical session, and continue beyond several 250 ms probes.
    const auto wrongSession = hostLobby.canonical->sessionId
                              == (std::numeric_limits<std::uint64_t>::max)()
                              ? hostLobby.canonical->sessionId - 1
                              : hostLobby.canonical->sessionId + 1;
    {
        std::lock_guard<std::mutex> lock(first.mutex);
        first.pendingGuestCommands.push_back(Network::Lifecycle::serializeParticipantAction({
                wrongSession, firstLobby.localParticipantId,
                Network::Lifecycle::ParticipantActionKind::Ready}));
    }
    bool reconnectObserved = false;
    bool hostObservedReservedParticipant = false;
    std::vector<unsigned> countdown;
    bool countdownMonotonic = true;
    std::ostringstream reconnectTrace;
    std::optional<Client::NetworkJourney> lastJourney;
    const bool restored = pumpRuntimes(host, first, second, 5s, [&] {
        const auto firstNow = first.snapshot();
        const auto hostNow = host.snapshot();
        const auto secondNow = second.snapshot();
        if (!lastJourney || *lastJourney != firstNow.journey) {
            reconnectTrace << "journey=" << static_cast<unsigned>(firstNow.journey);
            if (firstNow.reconnectSeconds) reconnectTrace << ":seconds=" << *firstNow.reconnectSeconds;
            reconnectTrace << ';';
            lastJourney = firstNow.journey;
        }
        if (firstNow.journey == Client::NetworkJourney::Reconnecting) {
            reconnectObserved = true;
            if (firstNow.reconnectSeconds) {
                if (!countdown.empty() && *firstNow.reconnectSeconds > countdown.back()) {
                    countdownMonotonic = false;
                    reconnectTrace << "increase=" << countdown.back() << "->"
                                   << *firstNow.reconnectSeconds << ';';
                }
                countdown.push_back(*firstNow.reconnectSeconds);
            }
        }
        if (hostNow.canonical) {
            const auto participant = std::find_if(hostNow.canonical->participants.begin(),
                    hostNow.canonical->participants.end(), [&](const auto &value) {
                        return value.participantId == firstLobby.localParticipantId;
                    });
            hostObservedReservedParticipant = hostObservedReservedParticipant
                    || (participant != hostNow.canonical->participants.end()
                        && participant->connection == Network::Replication::ConnectionState::Reconnecting);
        }
        if (secondNow.journey != Client::NetworkJourney::Lobby)
            reconnectTrace << "peer-journey=" << static_cast<unsigned>(secondNow.journey) << ';';
        return reconnectObserved && sixPlayerLobby(firstNow)
               && firstNow.localParticipantId == firstLobby.localParticipantId
               && firstNow.canonical->sessionId == hostLobby.canonical->sessionId;
    });
    if (!restored) {
        const auto failed = first.snapshot();
        reconnectTrace << "final-journey=" << static_cast<unsigned>(failed.journey);
        if (failed.reconnectSeconds) reconnectTrace << ":seconds=" << *failed.reconnectSeconds;
        reconnectTrace << ":failure=" << failed.failure;
        if (failed.canonical)
            reconnectTrace << ":participants=" << failed.canonical->participants.size()
                           << ":players=" << failed.canonical->players.size();
        Duel6::Test::fail("restored", __FILE__, __LINE__, reconnectTrace.str());
    }
    D6R_REQUIRE(reconnectObserved);
    D6R_REQUIRE(hostObservedReservedParticipant);
    D6R_REQUIRE(!countdown.empty());
    if (!countdownMonotonic)
        Duel6::Test::fail("countdownMonotonic", __FILE__, __LINE__, reconnectTrace.str());

    const auto probeDeadline = std::chrono::steady_clock::now() + 1200ms;
    const auto probeStarted = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() < probeDeadline) {
        host.update(); first.update(); second.update();
        const auto restored = first.snapshot();
        if (!sixPlayerLobby(restored)) {
            std::ostringstream details;
            details << "elapsed-ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - probeStarted).count()
                    << ";journey=" << static_cast<unsigned>(restored.journey)
                    << ";seconds=";
            if (restored.reconnectSeconds) details << *restored.reconnectSeconds;
            else details << "none";
            details << ";participants="
                    << (restored.canonical ? restored.canonical->participants.size() : 0)
                    << ";players=" << (restored.canonical ? restored.canonical->players.size() : 0)
                    << ";failure=" << restored.failure;
            Duel6::Test::fail("restored six-player lobby survives quality probes",
                              __FILE__, __LINE__, details.str());
        }
        D6R_REQUIRE(sixPlayerLobby(second.snapshot()));
        D6R_REQUIRE(participantReady(first.snapshot(), firstLobby.localParticipantId));
        std::this_thread::sleep_for(5ms);
    }

    host.setReady(true);
    D6R_REQUIRE(pumpRuntimes(host, first, second, 5s, [&] {
        for (const auto *runtime: {&host, &first, &second}) {
            const auto snapshot = runtime->snapshot();
            if (!snapshot.canonical || snapshot.canonical->participants.size() != 3
                || snapshot.canonical->players.size() != 6
                || !std::all_of(snapshot.canonical->participants.begin(),
                                snapshot.canonical->participants.end(),
                                [](const auto &participant) { return participant.ready; })) return false;
        }
        return true;
    }));

    host.startMatch();
    D6R_REQUIRE(pumpRuntimes(host, first, second, 10s, [&] {
        for (const auto *runtime: {&host, &first, &second}) {
            const auto snapshot = runtime->snapshot();
            if (snapshot.journey != Client::NetworkJourney::Match || !snapshot.canonical
                || snapshot.canonical->phase != Network::Replication::Phase::ActiveRound
                || !snapshot.canonical->round || snapshot.canonical->round->roundNumber != 1
                || snapshot.canonical->round->level != "levels/duel_01.json"
                || snapshot.canonical->settings.roundLimit != 3
                || snapshot.canonical->players.size() != 6) return false;
        }
        return true;
    }));

    const auto activeBeforeRejectedSetup = host.snapshot();
    D6R_REQUIRE(activeBeforeRejectedSetup.canonical.has_value());
    host.updateHostSetup(setup);
    D6R_REQUIRE(pumpRuntimes(host, first, second, 250ms, [&] { return false; }) == false);
    for (const auto *runtime: {&host, &first, &second}) {
        const auto current = runtime->snapshot();
        D6R_REQUIRE(current.journey == Client::NetworkJourney::Match);
        D6R_REQUIRE(current.canonical.has_value());
        D6R_REQUIRE_EQ(activeBeforeRejectedSetup.canonical->sessionId, current.canonical->sessionId);
        D6R_REQUIRE_EQ(activeBeforeRejectedSetup.canonical->matchId, current.canonical->matchId);
        D6R_REQUIRE_EQ(activeBeforeRejectedSetup.canonical->round->roundId,
                       current.canonical->round->roundId);
        D6R_REQUIRE_EQ(activeBeforeRejectedSetup.canonical->settings.mode,
                       current.canonical->settings.mode);
        D6R_REQUIRE_EQ(activeBeforeRejectedSetup.canonical->settings.teamCount,
                       current.canonical->settings.teamCount);
        D6R_REQUIRE_EQ(activeBeforeRejectedSetup.canonical->settings.friendlyFire,
                       current.canonical->settings.friendlyFire);
        D6R_REQUIRE_EQ(6u, current.canonical->players.size());
    }

    char applicationName[] = "duel6r-network-session-runtime-tests";
    char *arguments[] = {applicationName};
    Application application(1, arguments);
    ScopedLevelVariant levelVariant(std::string(D6R_TEST_RESOURCE_DIR) + "/levels/duel_01.json");
    const auto &backgroundMap = application.gameResources.getBcgTextures().getTextures();
    std::vector<std::string> eligibleBackgrounds;
    for (const auto &entry: backgroundMap) eligibleBackgrounds.push_back(entry.first);
    std::sort(eligibleBackgrounds.begin(), eligibleBackgrounds.end());
    D6R_REQUIRE(!eligibleBackgrounds.empty());

    std::vector<std::unique_ptr<CanonicalWorldPresenter>> presenters;
    for (unsigned index = 0; index < 3; ++index)
        presenters.emplace_back(std::make_unique<CanonicalWorldPresenter>(
                *application.service, application.gameResources));
    const std::array<Client::NetworkRuntimeSnapshot, 3> active{
            host.snapshot(), first.snapshot(), second.snapshot()};
    for (std::size_t index = 1; index < active.size(); ++index) {
        D6R_REQUIRE_EQ(active[0].canonical->sessionId, active[index].canonical->sessionId);
        D6R_REQUIRE_EQ(active[0].canonical->matchId, active[index].canonical->matchId);
        D6R_REQUIRE_EQ(active[0].canonical->round->roundId, active[index].canonical->round->roundId);
        D6R_REQUIRE_EQ(active[0].canonical->round->level, active[index].canonical->round->level);
        D6R_REQUIRE(active[0].canonical->settings.levels == active[index].canonical->settings.levels);
    }

    const auto canonicalBeforePresentation = Network::Replication::serializeReplicationSnapshot(
            {1, *active[0].canonical, active[0].canonical->phaseTime});
    for (std::size_t index = 0; index < active.size(); ++index) {
        const auto &snapshot = active[index];
        D6R_REQUIRE(snapshot.canonical.has_value());
        presenters[index]->setCanonicalLevels(snapshot.canonical->settings.levels);
        presenters[index]->update(1.0f / 60.0f, &*snapshot.canonical, snapshot.presentationEvents);
        D6R_REQUIRE(presenters[index]->render(*snapshot.canonical, snapshot.presentation,
                                              snapshot.presentedPlayers, 1024, 768));
        D6R_REQUIRE(std::binary_search(eligibleBackgrounds.begin(), eligibleBackgrounds.end(),
                                      presenters[index]->backgroundIdentity()));
        D6R_REQUIRE_EQ(presenters[0]->backgroundIdentity(), presenters[index]->backgroundIdentity());
    }
    D6R_REQUIRE(canonicalBeforePresentation == Network::Replication::serializeReplicationSnapshot(
            {1, *active[0].canonical, active[0].canonical->phaseTime}));

    auto &mutableBackgrounds = const_cast<GameResources::BackgroundList::Container &>(backgroundMap);
    std::vector<std::pair<std::string, Texture>> backgroundEntries(
            mutableBackgrounds.begin(), mutableBackgrounds.end());
    mutableBackgrounds.clear();
    for (auto entry = backgroundEntries.rbegin(); entry != backgroundEntries.rend(); ++entry)
        mutableBackgrounds.emplace(entry->first, entry->second);
    CanonicalWorldPresenter reordered(*application.service, application.gameResources);
    reordered.setCanonicalLevels(active[0].canonical->settings.levels);
    reordered.update(1.0f / 60.0f, &*active[0].canonical, {});
    D6R_REQUIRE_EQ(presenters[0]->backgroundIdentity(), reordered.backgroundIdentity());

    Network::Replication::AuthoritativeStateReplicator publisher;
    D6R_REQUIRE(publisher.initialize(*active[0].canonical));
    const auto full = publisher.fullSnapshot();
    D6R_REQUIRE(full.has_value());
    Network::Replication::ReplicatedState replicated;
    D6R_REQUIRE(replicated.apply(*full) == Network::Replication::ApplyResult::Applied);
    auto incrementalState = *active[0].canonical;
    ++incrementalState.phaseTime;
    const auto incremental = publisher.publish(incrementalState);
    D6R_REQUIRE(incremental.has_value());
    D6R_REQUIRE(replicated.apply(*incremental) == Network::Replication::ApplyResult::Applied);
    replicated.requireResynchronization();
    D6R_REQUIRE(replicated.apply(*publisher.fullSnapshot()) == Network::Replication::ApplyResult::Applied);
    CanonicalWorldPresenter resynchronized(*application.service, application.gameResources);
    resynchronized.setCanonicalLevels(replicated.state()->settings.levels);
    resynchronized.update(1.0f / 60.0f, replicated.state(), {});
    D6R_REQUIRE_EQ(presenters[0]->backgroundIdentity(), resynchronized.backgroundIdentity());

    std::set<std::string> roundSelections;
    for (std::size_t index = 0; index < eligibleBackgrounds.size(); ++index) {
        auto varied = *active[0].canonical;
        varied.round->roundId = static_cast<Network::Replication::Identity>(index);
        CanonicalWorldPresenter variedPresenter(*application.service, application.gameResources);
        variedPresenter.setCanonicalLevels(varied.settings.levels);
        variedPresenter.update(1.0f / 60.0f, &varied, {});
        roundSelections.insert(variedPresenter.backgroundIdentity());
    }
    D6R_REQUIRE_EQ(eligibleBackgrounds.size(), roundSelections.size());

    levelVariant.write(eligibleBackgrounds.back());
    auto namedState = *active[0].canonical;
    ++namedState.round->roundId;
    CanonicalWorldPresenter named(*application.service, application.gameResources);
    named.setCanonicalLevels(namedState.settings.levels);
    named.update(1.0f / 60.0f, &namedState, {});
    D6R_REQUIRE_EQ(eligibleBackgrounds.back(), named.backgroundIdentity());
    D6R_REQUIRE(named.render(namedState, active[0].presentation, active[0].presentedPlayers, 1024, 768));

    levelVariant.write("not-a-local-background");
    ++namedState.round->roundId;
    CanonicalWorldPresenter unavailable(*application.service, application.gameResources);
    unavailable.setCanonicalLevels(namedState.settings.levels);
    unavailable.update(1.0f / 60.0f, &namedState, {});
    D6R_REQUIRE(std::binary_search(eligibleBackgrounds.begin(), eligibleBackgrounds.end(),
                                  unavailable.backgroundIdentity()));
    D6R_REQUIRE(unavailable.render(namedState, active[0].presentation,
                                   active[0].presentedPlayers, 1024, 768));

    const std::string removedIdentity = unavailable.backgroundIdentity();
    const Texture removedTexture = mutableBackgrounds.at(removedIdentity);
    mutableBackgrounds.erase(removedIdentity);
    D6R_REQUIRE_THROW(unavailable.backgroundTexture(), DataException);
    mutableBackgrounds.emplace(removedIdentity, removedTexture);

    first.leave(); second.leave();
    (void) pumpRuntimes(host, first, second, 3s, [&] {
        return first.snapshot().journey == Client::NetworkJourney::Inactive
               && second.snapshot().journey == Client::NetworkJourney::Inactive;
    });
    host.endSession();
}
#endif

#include "tests/LocalPersistenceRuntimeCases.h"
