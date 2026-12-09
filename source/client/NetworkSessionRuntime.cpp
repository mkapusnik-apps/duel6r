#include "NetworkSessionRuntime.h"

#include <algorithm>
#include <limits>
#include <sstream>

#include "../network/StateReplicationProtocol.h"
#include "../network/PlayerInputProtocol.h"
#include "../network/NetworkTrustPolicy.h"
#include "../network/ListeningSelection.h"
#include "../server/HeadlessServer.h"
#include "../server/ServerConfig.h"

namespace Duel6::Client {
    namespace {
        NetworkJourney journeyFor(const Network::Replication::CanonicalState &state) {
            switch (state.phase) {
                case Network::Replication::Phase::Lobby: return NetworkJourney::Lobby;
                case Network::Replication::Phase::ActiveRound:
                case Network::Replication::Phase::RoundSummary: return NetworkJourney::Match;
                case Network::Replication::Phase::FinalSummary: return NetworkJourney::Summary;
                case Network::Replication::Phase::Ended: return NetworkJourney::HostEnded;
            }
            return NetworkJourney::Failure;
        }

        std::string finalLine(const std::string &value) {
            std::istringstream input(value); std::string line, result;
            while (std::getline(input, line)) if (!line.empty()) result = line;
            if (result.find('=') != std::string::npos || result.find("-id") != std::string::npos
                || (result.find('.') == std::string::npos && result.find('!') == std::string::npos)) return {};
            return result;
        }

    }

    NetworkSessionRuntime::NetworkSessionRuntime() = default;
    NetworkSessionRuntime::~NetworkSessionRuntime() { reset(); }

    bool NetworkSessionRuntime::startHost(
            const Network::Endpoint &endpoint, const std::string &serverExecutable,
            const std::string &resourcePath, const Network::HostComposition::Setup &setup,
            std::vector<NetworkLocalPlayer> localPlayers, std::vector<std::string> additionalListenHosts,
            std::string sessionName) {
        if (endpoint.host == "0.0.0.0") {
            if (!additionalListenHosts.empty()) return false;
        } else {
            Network::ListeningSelection selection;
            selection.all = false; selection.selected = additionalListenHosts;
            selection.selected.insert(selection.selected.begin(), endpoint.host);
            selection.available = Network::Trust::localListenerAddresses();
            if (!selection.validation().empty()) return false;
        }
        std::vector<std::uint8_t> setupPayload;
        auto resolvedSetup = setup;
        resolvedSetup.localPlayerAppearances.clear();
        for (const auto &player: localPlayers) resolvedSetup.localPlayerAppearances.push_back(player.appearance);
        try { setupPayload = Network::HostComposition::serializeSetup(resolvedSetup); }
        catch (...) { return false; }
        if (localPlayers.size() != setup.localPlayerNames.size()
            || !std::all_of(localPlayers.begin(), localPlayers.end(), [](const auto &player) {
                return Network::Trust::validParticipantName(player.name) && player.appearance.valid();
            })) return false;
        for (std::size_t index = 0; index < localPlayers.size(); ++index)
            if (localPlayers[index].name != setup.localPlayerNames[index]) return false;
        reset();
        HostServiceDependencies dependencies;
        passwordRequired = setup.password && setup.password->required();
        auto coverage = additionalListenHosts;
        coverage.insert(coverage.begin(), endpoint.host);
        publisher = std::make_unique<DirectoryPublisher>(std::move(coverage),
                DirectoryPublisherDependencies{}, std::move(sessionName));
        dependencies.lifecycleObserver = [this](const auto &value) { observeHostLifecycle(value); };
        dependencies.sessionPayloadObserver = [this](const auto &payload) { receiveHostPayload(payload); };
        supervisor = std::make_unique<HostServiceSupervisor>(std::move(dependencies));
        {
            std::lock_guard<std::mutex> lock(mutex);
            players = std::move(localPlayers);
            sampledActions.assign(players.size(), 0);
            current = {}; current.host = true; current.endpoint = endpoint;
            current.journey = NetworkJourney::Starting;
            current.status = "Starting session…";
        }
        HostServiceStartConfig config;
        config.serverExecutable = serverExecutable; config.endpoint = endpoint;
        config.additionalListenHosts = std::move(additionalListenHosts);
        config.resourcePath = resourcePath; config.localPlayers = static_cast<std::uint8_t>(players.size());
        config.graphicalComposition = true;
        if (!supervisor->start(config)) { reset(); return false; }
        if (!supervisor->sendSessionPayload(std::move(setupPayload))) {
            supervisor->cancelStartup(); return false;
        }
        return true;
    }

    bool NetworkSessionRuntime::join(const Network::Endpoint &endpoint, const std::string &resourcePath,
                                     std::vector<NetworkLocalPlayer> localPlayers,
                                     std::shared_ptr<const Network::SessionPassword> password,
                                      std::string expectedSessionId, std::optional<bool> expectedDedicated) {
        if (localPlayers.empty() || localPlayers.size() > Network::MaxNetworkPlayers
            || !std::all_of(localPlayers.begin(), localPlayers.end(), [](const auto &player) {
                return Network::Trust::validParticipantName(player.name) && player.appearance.valid();
            })) return false;
        reset();
        {
            std::lock_guard<std::mutex> lock(mutex);
            players = std::move(localPlayers); current = {}; current.endpoint = endpoint;
            sampledActions.assign(players.size(), 0);
            current.status = "Connecting to " + endpoint.host + ':' + std::to_string(endpoint.port) + "…";
            current.journey = NetworkJourney::Starting;
        }
        guestCancelled = false;
        guestWorker = std::thread([this, endpoint, resourcePath, expectedDedicated,
                                  password = std::move(password), expectedSessionId = std::move(expectedSessionId)] {
            Server::ServerConfig config; config.admissionClient = true; config.listenEndpoint = endpoint;
            config.resourcePath = resourcePath; config.localPlayers = static_cast<std::uint8_t>(players.size());
            for (const auto &player: players) {
                config.localPlayerNames.push_back(player.name);
                config.localPlayerAppearances.push_back(player.appearance);
            }
            Server::AdmissionRuntimeDependencies dependencies;
            dependencies.clientFactory = guestClientFactory;
            dependencies.productionReplicationProtocol = true;
            dependencies.sessionPassword = password;
            dependencies.secureLimits = sessionLimits;
            dependencies.expectedHostingKind = expectedDedicated
                ? (*expectedDedicated ? Network::HostingKind::Dedicated : Network::HostingKind::PlayerHosted)
                : Network::HostingKind::Unbound;
            dependencies.guestHostingKind = [this](Network::HostingKind kind) {
                std::lock_guard<std::mutex> lock(mutex);
                current.publicSession = kind == Network::HostingKind::Dedicated;
            };
            if (!expectedSessionId.empty()) {
                try {
                    if (expectedSessionId.size() != 32 || expectedSessionId.substr(0, 16) != std::string(16, '0'))
                        throw std::invalid_argument("Invalid selected session.");
                    if (expectedSessionId.find_first_not_of("0123456789abcdef") != std::string::npos)
                        throw std::invalid_argument("Invalid selected session.");
                    dependencies.expectedSessionId = std::stoull(expectedSessionId.substr(16), nullptr, 16);
                    if (dependencies.expectedSessionId == 0) throw std::invalid_argument("Invalid selected session.");
                } catch (...) {
                    std::lock_guard<std::mutex> lock(mutex);
                    current.journey = NetworkJourney::Failure;
                    current.selectedSessionChanged = true;
                    current.retryAllowed = false;
                    current.failure = "Selected session changed. Return to the browser and refresh.";
                    return;
                }
            }
            dependencies.cancelled = [this] { return guestCancelled.load(); };
            dependencies.guestAdmission = [this](auto participant, const auto &playerIds) {
                std::lock_guard<std::mutex> lock(mutex);
                current.localParticipantId = participant;
                confirmedAdmissionPending = true;
                ownedPlayerBindings.clear();
                for (std::size_t index = 0; index < playerIds.size() && index < players.size(); ++index)
                    ownedPlayerBindings[playerIds[index]] = index;
                (void) participant;
            };
            dependencies.localPlayerActions = [this](std::uint64_t playerId) {
                std::lock_guard<std::mutex> lock(mutex);
                const auto found = ownedPlayerBindings.find(playerId);
                return found == ownedPlayerBindings.end() || found->second >= sampledActions.size()
                       ? 0u : sampledActions[found->second];
            };
            dependencies.localParticipantCommand = [this]() {
                std::lock_guard<std::mutex> lock(mutex);
                return pendingGuestCommands.empty()
                       ? std::optional<std::vector<std::uint8_t>>{}
                       : std::optional<std::vector<std::uint8_t>>{pendingGuestCommands.front()};
            };
            dependencies.localParticipantCommandAccepted = [this]() {
                std::lock_guard<std::mutex> lock(mutex);
                if (!pendingGuestCommands.empty()) pendingGuestCommands.pop_front();
            };
            dependencies.guestAdmissionOutcome = [this](auto outcome, bool local) {
                std::lock_guard<std::mutex> lock(mutex);
                if (outcome == Network::AdmissionResultCode::SelectedSessionChanged) {
                    current.selectedSessionChanged = true;
                    current.retryAllowed = false;
                    current.retryBlockReason = NetworkRetryBlockReason::InvalidSetup;
                }
                if (local && outcome == Network::AdmissionResultCode::GameplayContentManifestInvalid) {
                    current.retryAllowed = false;
                    current.retryBlockReason = NetworkRetryBlockReason::RestartRequired;
                }
            };
            dependencies.guestPresentation = [this](const auto &state, const auto &presentation,
                                                     const auto &poses, const auto &events) {
                applyCanonical(state, presentation, poses, events);
            };
            dependencies.guestRecoveryPresentation = [this](auto journey, auto seconds, std::string_view failure) {
                observeGuestRecovery(journey, seconds, failure);
            };
            std::ostringstream output;
            const int result = Server::HeadlessServer(config, std::move(dependencies)).run(output);
            finishGuestRun(result, output.str());
        });
        return true;
    }

    void NetworkSessionRuntime::observeGuestRecovery(Network::Lifecycle::GuestJourney journey,
                                                      std::optional<unsigned> seconds, std::string_view failure) {
        using GuestJourney = Network::Lifecycle::GuestJourney;
        std::lock_guard<std::mutex> lock(mutex);
        if (current.journey == NetworkJourney::Cancelling) {
            if (!current.canonical || guestCancelled.load()
                || (journey != GuestJourney::HostEnded && journey != GuestJourney::ConnectionFailure)) return;
            // The reservation may expire after the worker takes Leave. The
            // accepted local departure still completes without restoring it,
            // even though the expired reservation cannot deliver the request.
            if (departureRequestedDuringReconnect && journey == GuestJourney::ConnectionFailure
                && failure == Network::Lifecycle::ReconnectExpiredCopy) return;
        }
        if (journey == GuestJourney::Reconnecting) {
            // Resolve enqueue versus commit from the fresh recovery snapshot
            // before replaying commands on the next binding.
            restoringOwnedConfiguration = true;
            if (current.journey == NetworkJourney::Reconnecting && current.reconnectSeconds && seconds)
                current.reconnectSeconds = std::min(*current.reconnectSeconds, *seconds);
            else current.reconnectSeconds = seconds;
            current.journey = NetworkJourney::Reconnecting;
        } else {
            current.reconnectSeconds.reset();
            if (journey == GuestJourney::HostEnded) current.journey = NetworkJourney::HostEnded;
            else if (journey == GuestJourney::ConnectionFailure) {
                current.journey = NetworkJourney::Failure; current.failure = std::string(failure);
                current.retryAllowed = false;
                current.retryBlockReason = failure == Network::PublicSession::ControllerExpired
                                            || failure == Network::PublicSession::Maintenance
                                            ? NetworkRetryBlockReason::EndedSession
                                            : NetworkRetryBlockReason::TerminalReconnect;
            }
        }
    }

    void NetworkSessionRuntime::finishGuestRun(int result, const std::string &output) {
        std::lock_guard<std::mutex> lock(mutex);
        departureRequestedDuringReconnect = false;
        if (guestCancelled.load() || current.journey == NetworkJourney::Cancelling) {
            current = {}; return;
        }
        if (current.journey == NetworkJourney::HostEnded || current.journey == NetworkJourney::Inactive) return;
        current.journey = NetworkJourney::Failure;
        if (current.failure.empty()) current.failure = finalLine(output);
        if (current.failure.empty()) current.failure = result == 0 ? "Connection ended." : "Connection timed out.";
        current.securityFailure = current.failure == Network::PublicSession::SecurityFailure;
        if (current.securityFailure) {
            current.retryAllowed = false;
            current.retryBlockReason = NetworkRetryBlockReason::InvalidSetup;
        } else if (current.retryBlockReason == NetworkRetryBlockReason::TerminalReconnect
                   || current.retryBlockReason == NetworkRetryBlockReason::EndedSession) {
            current.retryAllowed = false;
        } else if (current.retryBlockReason != NetworkRetryBlockReason::RestartRequired) {
            current.retryAllowed = true;
            current.retryBlockReason = NetworkRetryBlockReason::None;
        }
    }

    void NetworkSessionRuntime::applyCanonical(
            const Network::Replication::CanonicalState &state,
            const Network::Responsiveness::ConnectionPresentationState &presentation,
            std::vector<Network::Responsiveness::PresentedPlayerPose> presentedPlayers,
            std::vector<Network::Replication::PresentationEvent> events) {
        std::lock_guard<std::mutex> lock(mutex);
        applyCanonicalLocked(state, presentation, std::move(presentedPlayers), std::move(events));
    }

    void NetworkSessionRuntime::applyCanonicalLocked(
            const Network::Replication::CanonicalState &state,
            const Network::Responsiveness::ConnectionPresentationState &presentation,
            std::vector<Network::Responsiveness::PresentedPlayerPose> presentedPlayers,
            std::vector<Network::Replication::PresentationEvent> events) {
        const bool cancelling = current.journey == NetworkJourney::Cancelling;
        updatePredatorPresentation(state, presentation);
        current.canonical = state; current.presentation = presentation;
        current.presentedPlayers = std::move(presentedPlayers);
        current.presentationEvents.insert(current.presentationEvents.end(), events.begin(), events.end());
        if (current.presentationEvents.size() > Network::Replication::MaxReplicatedEvents) {
            current.presentationEvents.erase(current.presentationEvents.begin(),
                    current.presentationEvents.end() - Network::Replication::MaxReplicatedEvents);
        }
        if (current.publicSession)
            current.host = current.localParticipantId != 0 && current.localParticipantId == state.hostParticipantId;
        else if (current.host) current.localParticipantId = state.hostParticipantId;
        if (!cancelling && restoringOwnedConfiguration && !presentation.reconnecting
            && !presentation.resynchronizing) {
            auto restored = players;
            const auto owner = std::find_if(state.participants.begin(), state.participants.end(), [&](const auto &entry) {
                return entry.participantId == current.localParticipantId
                    && entry.connection == Network::Replication::ConnectionState::Connected;
            });
            bool complete = owner != state.participants.end()
                && owner->ownedPlayerIds.size() == players.size() && ownedPlayerBindings.size() == players.size();
            std::vector<bool> found(players.size(), false);
            for (const auto &slot: state.players) {
                const auto binding = ownedPlayerBindings.find(slot.playerId);
                if (binding == ownedPlayerBindings.end()) continue;
                if (slot.ownerParticipantId != current.localParticipantId || binding->second >= restored.size()) {
                    complete = false;
                    continue;
                }
                auto &local = restored[binding->second];
                local.name = slot.displayName;
                local.appearance = slot.appearance;
                found[binding->second] = true;
            }
            if (complete && std::all_of(found.begin(), found.end(), [](bool value) { return value; })) {
                const bool abandonedEdit = !std::equal(players.begin(), players.end(), restored.begin(),
                    [](const auto &pending, const auto &accepted) {
                        return pending.name == accepted.name && pending.appearance == accepted.appearance;
                    });
                // Abandon person edits and votes based on that selection, but
                // retain readiness invalidation for effective local controls.
                // Filtering keeps those notifications in their original order.
                if (abandonedEdit) {
                    pendingGuestCommands.erase(std::remove_if(pendingGuestCommands.begin(), pendingGuestCommands.end(),
                        [](const auto &payload) {
                            const auto action = Network::Lifecycle::deserializeParticipantAction(payload);
                            return !action || action->kind != Network::Lifecycle::ParticipantActionKind::ConfigurationChanged;
                        }), pendingGuestCommands.end());
                }
                players = restored;
                restoredLocalPlayers = std::move(restored);
                restoringOwnedConfiguration = false;
            }
        }
        if (current.localParticipantId != 0) confirmedAdmissionPending = true;
        if (!cancelling) {
            current.journey = journeyFor(state); current.status = "Connected";
            current.reconnectSeconds.reset();
        }
    }

    void NetworkSessionRuntime::updatePredatorPresentation(
            const Network::Replication::CanonicalState &state,
            const Network::Responsiveness::ConnectionPresentationState &presentation) {
        namespace R = Network::Replication;
        const auto &prior = current.canonical;
        const bool activePredatorRound = state.phase == R::Phase::ActiveRound && state.settings.mode == "Predator"
                && state.round && state.round->roundId != 0;
        if (!activePredatorRound || !prior || !prior->round || prior->round->roundId != state.round->roundId
            || prior->matchId != state.matchId || prior->sessionId != state.sessionId) {
            observedPredatorId = 0;
            predatorDepartureObserved = false;
        }

        current.confirmedPredatorDeparted = false;
        if (!activePredatorRound || current.journey == NetworkJourney::Cancelling
            || presentation.retainingLastConfirmedState || presentation.reconnecting || presentation.resynchronizing) return;

        if (!predatorDepartureObserved && observedPredatorId == 0) {
            // Only the unmasked canonical Predator alpha identifies the selected role.
            const auto &roster = state.round->rosterOrder;
            const auto known = std::find_if(state.players.begin(), state.players.end(), [&](const auto &player) {
                return player.presentationAlpha == 25 && player.lifeState != R::LifeState::Waiting
                    && std::find(roster.begin(), roster.end(), player.playerId) != roster.end();
            });
            if (known != state.players.end()) {
                observedPredatorId = known->playerId;
            } else {
                // A nonempty set of entirely opaque members contains only
                // Marines. Unlike a solo count, this proves the fixed Predator
                // is gone even if its own departure frame masked the role.
                bool hasMember = false, allMembersOpaque = true;
                for (const auto &player: state.players) {
                    if (player.lifeState != R::LifeState::Alive && player.lifeState != R::LifeState::Dead) continue;
                    hasMember = true;
                    allMembersOpaque &= player.presentationAlpha == 255;
                }
                predatorDepartureObserved = hasMember && allMembersOpaque;
            }
        }
        // The role cannot change within a round. A dead or reserved Predator is
        // still a member; only current, accepted removal allows this conclusion.
        if (!predatorDepartureObserved && observedPredatorId != 0) {
            predatorDepartureObserved = std::none_of(state.players.begin(), state.players.end(),
                    [&](const auto &player) {
                        return player.playerId == observedPredatorId && player.lifeState != R::LifeState::Departed;
                    });
        }
        current.confirmedPredatorDeparted = predatorDepartureObserved;
    }

    void NetworkSessionRuntime::receiveHostPayload(const std::vector<std::uint8_t> &payload) {
        const auto message = Network::HostComposition::deserialize(payload);
        if (!message) return;
        if (message->kind == Network::HostComposition::Kind::CanonicalSnapshot) {
            std::lock_guard<std::mutex> lock(mutex);
            if (!hostPresentation) {
                hostPresentation = std::make_unique<Network::Replication::ClientReplicationConnection>(
                        [](std::vector<std::uint8_t>) { return Network::SendResult::Accepted; },
                        Network::Responsiveness::Environment::SameMachine);
            }
            const auto acceptedAt = Network::Responsiveness::Clock::now();
            const auto result = hostPresentation->receive(message->payload, acceptedAt);
            if (result != Network::Replication::ClientReplicationResult::Applied) return;
            (void) hostPresentation->observeNetworkSample({std::chrono::milliseconds::zero(), 1, 0}, acceptedAt);
            const auto *state = hostPresentation->replicatedState().retainedState();
            if (!state) return;
            const auto host = std::find_if(state->participants.begin(), state->participants.end(),
                    [state](const auto &participant) { return participant.participantId == state->hostParticipantId; });
            if (host != state->participants.end()) {
                hostPresentation->setLocallyControlledPlayers(
                        std::set<Network::Replication::Identity>(host->ownedPlayerIds.begin(), host->ownedPlayerIds.end()));
            }
            const auto revealsRestoredParticipant = current.canonical
                    && std::any_of(current.canonical->participants.begin(), current.canonical->participants.end(),
                            [&](const auto &previous) {
                                if (previous.connection != Network::Replication::ConnectionState::Reconnecting)
                                    return false;
                                const auto restored = std::find_if(state->participants.begin(), state->participants.end(),
                                        [&](const auto &next) {
                                            return next.participantId == previous.participantId
                                                    && next.connection == Network::Replication::ConnectionState::Connected;
                                        });
                                return restored != state->participants.end();
                            });
            auto presentation = hostPresentation->presentationState(acceptedAt);
            auto presentedPlayers = hostPresentation->presentedPlayers(acceptedAt);
            auto events = hostPresentation->takePresentationEvents();
            if (revealsRestoredParticipant) {
                const bool firstDeferredRestore = !deferredHostPresentation.has_value();
                deferredHostPresentation = DeferredHostPresentation{
                        *state, std::move(presentation), std::move(presentedPlayers), std::move(events)};
                if (firstDeferredRestore) deferredHostPresentationUpdates = 1;
            } else {
                deferredHostPresentation.reset();
                deferredHostPresentationUpdates = 0;
                applyCanonicalLocked(*state, presentation, std::move(presentedPlayers), std::move(events));
            }
        } else if (message->kind == Network::HostComposition::Kind::PlayerInputOutcome) {
            std::lock_guard<std::mutex> lock(mutex);
            if (hostInput) (void) hostInput->receive(message->payload);
        }
    }

    void NetworkSessionRuntime::observeHostLifecycle(const HostServiceSnapshot &value) {
        std::lock_guard<std::mutex> lock(mutex);
        if (value.state == HostServiceState::Stopping) {
            if (value.stopReason == HostServiceStopReason::StartupFailure
                || value.stopReason == HostServiceStopReason::SessionFailure) {
                current.journey = NetworkJourney::Failure;
                current.failure = value.stopReason == HostServiceStopReason::SessionFailure
                                  ? "Hosted session stopped unexpectedly."
                                  : "Hosted session could not start.";
                current.retryAllowed = false;
                current.retryBlockReason = NetworkRetryBlockReason::CleanupInProgress;
            } else {
                current.journey = NetworkJourney::Cancelling; current.status = "Cancelling session…";
            }
        } else if (value.state == HostServiceState::StartupFailed || value.state == HostServiceState::SessionFailed) {
            current.journey = NetworkJourney::Failure; current.failure = hostServiceOutcomeCopy(value.outcome);
            current.retryAllowed = value.retryAllowed;
            current.retryBlockReason = value.retryAllowed ? NetworkRetryBlockReason::None
                    : value.outcome == HostServiceOutcome::HostManifestInvalid
                      ? NetworkRetryBlockReason::RestartRequired
                      : value.state == HostServiceState::SessionFailed
                        ? NetworkRetryBlockReason::EndedSession
                        : NetworkRetryBlockReason::InvalidSetup;
        } else if (value.state == HostServiceState::NoService
                   && current.journey == NetworkJourney::Cancelling) {
            current = {};
        }
    }

    std::uint32_t NetworkSessionRuntime::sampleActionsOnInputThread(std::size_t binding) const {
        if (gameplayInputSuppressed || binding >= players.size() || !players[binding].controls) return 0;
        const auto &c = *players[binding].controls;
        return (c.getLeft().isPressed() ? Network::Input::MoveLeft : 0u)
               | (c.getRight().isPressed() ? Network::Input::MoveRight : 0u)
               | (c.getUp().isPressed() ? Network::Input::Jump : 0u)
               | (c.getDown().isPressed() ? Network::Input::Crouch : 0u)
               | (c.getShoot().isPressed() ? Network::Input::Shoot : 0u)
               | (c.getPick().isPressed() ? Network::Input::PickOrSwapWeapon : 0u)
               | (c.getStatus().isPressed() ? Network::Input::ShowStatus : 0u);
    }

    void NetworkSessionRuntime::suppressGameplayInput(bool suppressed) {
        std::lock_guard<std::mutex> lock(mutex);
        gameplayInputSuppressed = suppressed;
    }

    void NetworkSessionRuntime::update() {
        drainHostCommands();
        if (publisher && supervisor && supervisor->snapshot().state != HostServiceState::Active
            && supervisor->snapshot().state != HostServiceState::Starting) publisher.reset();
        if (publisher && supervisor && supervisor->snapshot().state == HostServiceState::Active) {
            std::lock_guard<std::mutex> lock(mutex);
            if (current.canonical) {
                DirectoryListing listing;
                const auto &state = *current.canonical;
                listing.sessionId = directorySessionId(state.sessionId);
                listing.endpoint = current.endpoint;
                listing.capacity = 15;
                for (const auto &player: state.players)
                    if (player.lifeState != Network::Replication::LifeState::Departed) ++listing.players;
                listing.connectedPlayers = directoryConnectedPlayers(state, listing.players);
                listing.passwordRequired = passwordRequired;
                listing.protection = passwordRequired ? "password" : "none";
                listing.mode = state.settings.mode == "Predator" ? "predator" : state.settings.mode == "Team deathmatch" ? "teams" : "deathmatch";
                listing.phase = state.phase == Network::Replication::Phase::Lobby ? "lobby"
                    : state.phase == Network::Replication::Phase::ActiveRound
                        ? state.currentRoundNumber == state.settings.roundLimit ? "final-round"
                            : state.currentRoundNumber == 1 ? "first-round" : "started"
                        : state.phase == Network::Replication::Phase::RoundSummary
                            && state.currentRoundNumber < state.settings.roundLimit ? "started" : "closed";
                if (listing.phase != "lobby" && listing.phase != "closed") listing.capacity = static_cast<unsigned>(
                    std::min<std::size_t>(15, listing.players + Network::Replication::MaxReplicatedPlayers - state.players.size()));
                publisher->update(std::move(listing));
                current.directoryAvailable = publisher->available();
                current.directoryRegistering = publisher->busy() && !current.directoryAvailable;
            }
        }
        std::vector<std::pair<Network::Replication::Identity, std::size_t>> bindings;
        std::uint64_t tick = 0; Network::Replication::Identity participant = 0;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (deferredHostPresentation) {
                if (deferredHostPresentationUpdates != 0) --deferredHostPresentationUpdates;
                else {
                    auto deferred = std::move(*deferredHostPresentation);
                    deferredHostPresentation.reset();
                    applyCanonicalLocked(deferred.state, deferred.presentation,
                            std::move(deferred.presentedPlayers), std::move(deferred.events));
                }
            }
            for (std::size_t index = 0; index < players.size(); ++index)
                sampledActions[index] = sampleActionsOnInputThread(index);
            if (current.host && hostPresentation && current.canonical) {
                const auto now = Network::Responsiveness::Clock::now();
                current.presentation = hostPresentation->presentationState(now);
                current.presentedPlayers = hostPresentation->presentedPlayers(now);
            }
            if (!current.host || current.publicSession || !current.canonical
                || !Network::Replication::acceptsGameplayInput(*current.canonical)
                || (submittedHostTick && *submittedHostTick == current.canonical->phaseTime)) return;
            tick = current.canonical->phaseTime; submittedHostTick = tick;
            participant = current.canonical->hostParticipantId;
            const auto found = std::find_if(current.canonical->participants.begin(), current.canonical->participants.end(),
                                            [participant](const auto &p) { return p.participantId == participant; });
            if (found == current.canonical->participants.end()) return;
            for (std::size_t index = 0; index < found->ownedPlayerIds.size() && index < players.size(); ++index)
                bindings.emplace_back(found->ownedPlayerIds[index], index);
            if (!hostInput) {
                std::vector<Network::Input::Identity> ids;
                for (const auto &binding: bindings) ids.push_back(binding.first);
                hostInput = std::make_unique<Network::Input::ClientCommandSession>(participant, std::move(ids),
                        [this](std::vector<std::uint8_t> payload) {
                            try {
                                return supervisor && supervisor->sendSessionPayload(
                                        Network::HostComposition::serializePayload(
                                                Network::HostComposition::Kind::PlayerInput, payload))
                                       ? Network::SendResult::Accepted : Network::SendResult::NotConnected;
                            } catch (...) { return Network::SendResult::NotConnected; }
                        });
            }
        }
        for (const auto &binding: bindings) {
            std::lock_guard<std::mutex> lock(mutex);
            const auto actions = binding.second < sampledActions.size() ? sampledActions[binding.second] : 0u;
            if (hostPresentation && current.canonical) {
                const auto player = std::find_if(current.canonical->players.begin(), current.canonical->players.end(),
                        [&](const auto &value) { return value.playerId == binding.first; });
                if (player != current.canonical->players.end()) {
                    const bool left = (actions & Network::Input::MoveLeft) != 0;
                    const bool right = (actions & Network::Input::MoveRight) != 0;
                    const auto predicted = Network::Responsiveness::localInputPose(
                            *player, left, right, (actions & Network::Input::Crouch) != 0);
                    (void) hostPresentation->predictLocalMovement(
                            predicted, Network::Responsiveness::Clock::now());
                }
            }
            if (hostInput) (void) hostInput->submit(binding.first, tick, actions);
        }
    }

    void NetworkSessionRuntime::sendHostAction(Network::HostComposition::Kind kind) {
        try {
            if (supervisor) enqueueHostCommand(Network::HostComposition::serializeAction(kind));
            else {
                std::lock_guard<std::mutex> lock(mutex);
                if (current.publicSession && current.host)
                    pendingGuestCommands.push_back(Network::HostComposition::serializeAction(kind));
            }
        }
        catch (...) {}
    }
    void NetworkSessionRuntime::enqueueGuestAction(Network::Lifecycle::ParticipantActionKind kind) {
        std::lock_guard<std::mutex> lock(mutex);
        pendingGuestCommands.push_back(Network::Lifecycle::serializeParticipantAction({
                current.canonical ? current.canonical->sessionId : 0, current.localParticipantId, kind}));
    }
    void NetworkSessionRuntime::enqueueHostCommand(std::vector<std::uint8_t> payload) {
        std::lock_guard<std::mutex> lock(mutex);
        pendingHostCommands.push_back(std::move(payload));
    }
    void NetworkSessionRuntime::drainHostCommands() {
        std::optional<std::vector<std::uint8_t>> command;
        bool end = false;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!supervisor) return;
            if (pendingHostEnd && current.journey != NetworkJourney::Cancelling) {
                pendingHostEnd = false; // The supervisor published a newer outcome.
                return;
            }
            if (!pendingHostCommands.empty()) {
                command = std::move(pendingHostCommands.front());
                pendingHostCommands.pop_front();
            } else {
                end = pendingHostEnd;
                pendingHostEnd = false;
            }
        }
        // Supervisor observers synchronously re-enter the runtime. Never invoke them
        // under its mutex. Earlier commands remain ordered before intentional End.
        if (command && !supervisor->sendSessionPayload(*command)) {
            std::lock_guard<std::mutex> lock(mutex);
            pendingHostCommands.push_front(std::move(*command));
        } else if (end) {
            (void) supervisor->endSession();
        }
    }
    void NetworkSessionRuntime::setReady(bool ready) {
        if (supervisor) sendHostAction(ready ? Network::HostComposition::Kind::Ready
                                            : Network::HostComposition::Kind::NotReady);
        else enqueueGuestAction(ready ? Network::Lifecycle::ParticipantActionKind::Ready
                                      : Network::Lifecycle::ParticipantActionKind::NotReady);
    }
    void NetworkSessionRuntime::startMatch() { sendHostAction(Network::HostComposition::Kind::StartMatch); }
    void NetworkSessionRuntime::returnToLobby() { sendHostAction(Network::HostComposition::Kind::ReturnToLobby); }
    void NetworkSessionRuntime::advanceRound() { sendHostAction(Network::HostComposition::Kind::AdvanceRound); }
    bool NetworkSessionRuntime::updateHostSetup(const Network::HostComposition::Setup &setup) {
        try {
            if (!supervisor) {
                std::lock_guard<std::mutex> lock(mutex);
                if (!current.publicSession || !current.host) return false;
                pendingGuestCommands.push_back(Network::HostComposition::serializeSetupUpdate(setup));
                return true;
            }
            enqueueHostCommand(Network::HostComposition::serializeSetupUpdate(setup));
            return true;
        } catch (...) { return false; }
    }
    void NetworkSessionRuntime::rebindLocalPlayers(std::vector<NetworkLocalPlayer> localPlayers) {
        std::lock_guard<std::mutex> lock(mutex);
        if (localPlayers.size() != players.size()
            || !std::all_of(localPlayers.begin(), localPlayers.end(), [](const auto &player) {
                return Network::Trust::validParticipantName(player.name) && player.appearance.valid();
            })) return;
        players = std::move(localPlayers);
        sampledActions.assign(players.size(), 0);
    }
    void NetworkSessionRuntime::ownedPersonsChanged() {
        std::vector<std::string> names;
        std::vector<PlayerAppearance> appearances;
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto &player: players) {
                if (!Network::Trust::validParticipantName(player.name) || !player.appearance.valid()) return;
                names.push_back(player.name);
                appearances.push_back(player.appearance);
            }
            if (!supervisor) {
                pendingGuestCommands.push_back(Network::HostComposition::serializeOwnedPersons(names, appearances));
                return;
            }
        }
        try { if (supervisor) enqueueHostCommand(Network::HostComposition::serializeOwnedPersons(names, appearances)); }
        catch (...) {}
    }
    void NetworkSessionRuntime::localConfigurationChanged() {
        if (supervisor) sendHostAction(Network::HostComposition::Kind::ConfigurationChanged);
        else enqueueGuestAction(Network::Lifecycle::ParticipantActionKind::ConfigurationChanged);
    }
    void NetworkSessionRuntime::moveRosterPlayer(Network::Replication::Identity playerId, int direction) {
        try {
            if (supervisor) enqueueHostCommand(Network::HostComposition::serializeRosterMove(
                    playerId, static_cast<std::int8_t>(direction)));
            else {
                std::lock_guard<std::mutex> lock(mutex);
                if (current.publicSession && current.host)
                    pendingGuestCommands.push_back(Network::HostComposition::serializeRosterMove(
                            playerId, static_cast<std::int8_t>(direction)));
            }
        } catch (...) {}
    }
    void NetworkSessionRuntime::cancel() {
        { std::lock_guard<std::mutex> lock(mutex); current.journey = NetworkJourney::Cancelling;
          current.status = "Cancelling session…"; current.failure.clear(); }
        if (supervisor) (void) supervisor->cancelStartup(); else guestCancelled = true;
    }
    bool NetworkSessionRuntime::requestDeparture(bool end) {
        std::lock_guard<std::mutex> lock(mutex);
        // The guest worker or supervisor can publish a terminal outcome after
        // the UI reads its snapshot. Validate and enqueue under the same lock.
        if (current.host != end || !current.canonical || current.localParticipantId == 0
            || (current.journey != NetworkJourney::Lobby && current.journey != NetworkJourney::Match
                && current.journey != NetworkJourney::Summary && current.journey != NetworkJourney::Reconnecting))
            return false;
        if (supervisor) {
            if (!end || supervisor->snapshot().state != HostServiceState::Active) return false;
            pendingHostEnd = true;
        } else {
            if (end && !current.publicSession) return false;
            departureRequestedDuringReconnect = current.journey == NetworkJourney::Reconnecting;
            if (departureRequestedDuringReconnect) pendingGuestCommands.clear();
            pendingGuestCommands.push_back(Network::Lifecycle::serializeParticipantAction({
                    current.canonical->sessionId, current.localParticipantId,
                    Network::Lifecycle::ParticipantActionKind::Leave}));
        }
        current.journey = NetworkJourney::Cancelling;
        current.status = end ? "Ending session…" : "Leaving session…";
        return true;
    }
    bool NetworkSessionRuntime::leave() { return requestDeparture(false); }
    bool NetworkSessionRuntime::endSession() { return requestDeparture(true); }
    NetworkRuntimeSnapshot NetworkSessionRuntime::snapshot() const {
        std::lock_guard<std::mutex> lock(mutex); return current;
    }
    void NetworkSessionRuntime::stopGuest() {
        guestCancelled = true;
        if (guestWorker.joinable()) guestWorker.join();
    }
    bool NetworkSessionRuntime::takeConfirmedAdmission() {
        std::lock_guard<std::mutex> lock(mutex);
        const bool confirmed = confirmedAdmissionPending;
        confirmedAdmissionPending = false;
        return confirmed;
    }

    std::optional<std::vector<NetworkLocalPlayer>> NetworkSessionRuntime::takeRestoredLocalPlayers() {
        std::lock_guard<std::mutex> lock(mutex);
        auto restored = std::move(restoredLocalPlayers);
        restoredLocalPlayers.reset();
        return restored;
    }

    void NetworkSessionRuntime::reset() {
        // Request controller departure on normal application teardown. An unreachable
        // service still ends it at the unchanged reservation deadline.
        const auto before = snapshot();
        if (before.publicSession && before.host && before.canonical && guestWorker.joinable()
            && (before.journey == NetworkJourney::Cancelling || endSession())) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
            while (std::chrono::steady_clock::now() < deadline
                   && snapshot().journey == NetworkJourney::Cancelling)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        publisher.reset();
        stopGuest();
        if (supervisor) { supervisor->applicationExit(); supervisor.reset(); }
        std::lock_guard<std::mutex> lock(mutex);
        current = {}; players.clear(); sampledActions.clear(); ownedPlayerBindings.clear();
        pendingGuestCommands.clear(); pendingHostCommands.clear();
        restoringOwnedConfiguration = false; restoredLocalPlayers.reset();
        pendingHostEnd = false;
        departureRequestedDuringReconnect = false;
        gameplayInputSuppressed = false;
        hostInput.reset(); hostPresentation.reset(); deferredHostPresentation.reset();
        deferredHostPresentationUpdates = 0; submittedHostTick.reset();
    }

    void NetworkSessionRuntime::retryPublication() { if (publisher) publisher->retry(); }
}
