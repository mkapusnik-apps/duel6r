#ifndef DUEL6_CLIENT_NETWORKSESSIONRUNTIME_H
#define DUEL6_CLIENT_NETWORKSESSIONRUNTIME_H

#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "HostServiceSupervisor.h"
#include "HostDirectory.h"
#include "../input/PlayerControls.h"
#include "../network/HostCompositionProtocol.h"
#include "../network/NetworkResponsiveness.h"
#include "../network/PlayerInputProtocol.h"
#include "../network/Protocol.h"
#include "../network/PublicSession.h"
#include "../network/SessionLifecycle.h"
#include "../network/StateReplication.h"
#include "../network/StateReplicationProtocol.h"

namespace Duel6::Server { class AdmissionRuntimeClient; }

namespace Duel6::Client {
    enum class NetworkJourney { Inactive, Starting, Cancelling, Lobby, Match, Summary,
                                Reconnecting, Failure, HostEnded };

    enum class NetworkRetryBlockReason {
        None,
        CleanupInProgress,
        InvalidSetup,
        RestartRequired,
        EndedSession,
        TerminalReconnect
    };

    struct NetworkLocalPlayer {
        std::string name;
        const PlayerControls *controls = nullptr;
        std::string controlDescription;
        PlayerAppearance appearance;
    };

    struct NetworkRuntimeSnapshot {
        NetworkJourney journey = NetworkJourney::Inactive;
        bool host = false;
        bool publicSession = false;
        bool securityFailure = false;
        Network::Replication::Identity localParticipantId = 0;
        Network::Endpoint endpoint;
        std::optional<Network::Replication::CanonicalState> canonical;
        Network::Responsiveness::ConnectionPresentationState presentation;
        std::vector<Network::Responsiveness::PresentedPlayerPose> presentedPlayers;
        std::vector<Network::Replication::PresentationEvent> presentationEvents;
        std::optional<unsigned> reconnectSeconds;
        std::string status;
        std::string failure;
        bool retryAllowed = false;
        bool directoryAvailable = false;
        bool selectedSessionChanged = false;
        bool directoryRegistering = false;
        NetworkRetryBlockReason retryBlockReason = NetworkRetryBlockReason::None;
        bool confirmedPredatorDeparted = false;
    };

    class NetworkSessionRuntime final {
    public:
        NetworkSessionRuntime();
        ~NetworkSessionRuntime();
        bool startHost(const Network::Endpoint &endpoint, const std::string &serverExecutable,
                       const std::string &resourcePath,
                       const Network::HostComposition::Setup &setup,
                        std::vector<NetworkLocalPlayer> players,
                        std::vector<std::string> additionalListenHosts = {}, std::string sessionName = {});
        bool join(const Network::Endpoint &endpoint, const std::string &resourcePath,
                  std::vector<NetworkLocalPlayer> players,
                  std::shared_ptr<const Network::SessionPassword> password = {},
                  std::string expectedSessionId = {}, std::optional<bool> expectedDedicated = {});
        void cancel();
        bool leave();
        bool endSession();
        void setReady(bool ready);
        void startMatch();
        void returnToLobby();
        void advanceRound();
        bool updateHostSetup(const Network::HostComposition::Setup &setup);
        void rebindLocalPlayers(std::vector<NetworkLocalPlayer> players);
        void ownedPersonsChanged();
        void localConfigurationChanged();
        void moveRosterPlayer(Network::Replication::Identity playerId, int direction);
        void update();
        void suppressGameplayInput(bool suppressed);
        NetworkRuntimeSnapshot snapshot() const;
        // Durable, secret-free admission event. Survives recovery/terminal/reset
        // snapshots until the UI consumes it and erases editable Password state.
        bool takeConfirmedAdmission();
        // A durable recovery result, even if the UI missed the reconnect frames.
        std::optional<std::vector<NetworkLocalPlayer>> takeRestoredLocalPlayers();
        void reset();
        void retryPublication();

    private:
        mutable std::mutex mutex;
        NetworkRuntimeSnapshot current;
        // Presentation evidence scoped to the round in current.canonical.
        Network::Replication::Identity observedPredatorId = 0;
        bool predatorDepartureObserved = false;
        bool confirmedAdmissionPending = false;
        std::vector<NetworkLocalPlayer> players;
        std::vector<std::uint32_t> sampledActions;
        std::map<Network::Replication::Identity, std::size_t> ownedPlayerBindings;
        std::deque<std::vector<std::uint8_t>> pendingGuestCommands;
        std::deque<std::vector<std::uint8_t>> pendingHostCommands;
        bool restoringOwnedConfiguration = false;
        std::optional<std::vector<NetworkLocalPlayer>> restoredLocalPlayers;
        // Reuse the admission adapter seam for deterministic queue-loss checks.
        std::function<std::unique_ptr<Server::AdmissionRuntimeClient>()> guestClientFactory;
        bool pendingHostEnd = false;
        bool departureRequestedDuringReconnect = false;
        bool gameplayInputSuppressed = false;
        std::unique_ptr<Network::Input::ClientCommandSession> hostInput;
        std::unique_ptr<Network::Replication::ClientReplicationConnection> hostPresentation;
        struct DeferredHostPresentation {
            Network::Replication::CanonicalState state;
            Network::Responsiveness::ConnectionPresentationState presentation;
            std::vector<Network::Responsiveness::PresentedPlayerPose> presentedPlayers;
            std::vector<Network::Replication::PresentationEvent> events;
        };
        std::optional<DeferredHostPresentation> deferredHostPresentation;
        unsigned deferredHostPresentationUpdates = 0;
        std::optional<std::uint64_t> submittedHostTick;
        std::unique_ptr<HostServiceSupervisor> supervisor;
        std::unique_ptr<DirectoryPublisher> publisher;
        bool passwordRequired = false;
        Network::SecureSessionLimits sessionLimits;
        std::thread guestWorker;
        std::atomic<bool> guestCancelled{false};

        void receiveHostPayload(const std::vector<std::uint8_t> &payload);
        void observeHostLifecycle(const HostServiceSnapshot &snapshot);
        void observeGuestRecovery(Network::Lifecycle::GuestJourney journey, std::optional<unsigned> seconds,
                                  std::string_view failure);
        void finishGuestRun(int result, const std::string &output);
        void applyCanonical(const Network::Replication::CanonicalState &state,
                            const Network::Responsiveness::ConnectionPresentationState &presentation = {},
                            std::vector<Network::Responsiveness::PresentedPlayerPose> presentedPlayers = {},
                            std::vector<Network::Replication::PresentationEvent> events = {});
        void applyCanonicalLocked(const Network::Replication::CanonicalState &state,
                                  const Network::Responsiveness::ConnectionPresentationState &presentation,
                                  std::vector<Network::Responsiveness::PresentedPlayerPose> presentedPlayers,
                                  std::vector<Network::Replication::PresentationEvent> events);
        void updatePredatorPresentation(const Network::Replication::CanonicalState &state,
                                       const Network::Responsiveness::ConnectionPresentationState &presentation);
        std::uint32_t sampleActionsOnInputThread(std::size_t binding) const;
        void sendHostAction(Network::HostComposition::Kind kind);
        void enqueueGuestAction(Network::Lifecycle::ParticipantActionKind kind);
        void enqueueHostCommand(std::vector<std::uint8_t> payload);
        void drainHostCommands();
        bool requestDeparture(bool end);
        void stopGuest();
    };
}

#endif
