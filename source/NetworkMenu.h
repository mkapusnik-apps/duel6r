#ifndef DUEL6_NETWORKMENU_H
#define DUEL6_NETWORKMENU_H

#include <string>
#include <vector>
#include <functional>

#include "Context.h"
#include "AppService.h"
#include "CanonicalWorldPresenter.h"
#include "FinalSummaryPresentation.h"
#include "client/NetworkSessionRuntime.h"
#include "client/HostDirectory.h"
#include "network/ListeningSelection.h"

namespace Duel6 {
    class NetworkMenu final : public Context {
    public:
        NetworkMenu(AppService &service, GameResources &resources,
                    Texture menuBannerTexture, std::function<void()> renderMenuBackground,
                     std::function<void()> renderMainMenu = {});
        ~NetworkMenu() override;
        void open(std::vector<Client::NetworkLocalPlayer> players,
                  Network::HostComposition::Setup setup,
                  std::vector<std::string> persons,
                  std::vector<std::string> levels,
                  std::function<PlayerAppearance(const std::string &)> resolveAppearance = {});
        void keyEvent(const KeyPressEvent &event) override;
        void textInputEvent(const TextInputEvent &event) override;
        void mouseButtonEvent(const MouseButtonEvent &event) override;
        void mouseMotionEvent(const MouseMotionEvent &event) override {
            pointerX = event.getX(); pointerY = event.getY();
        }
        void mouseWheelEvent(const MouseWheelEvent &event) override;
        void joyDeviceAddedEvent(const JoyDeviceAddedEvent &) override;
        void joyDeviceRemovedEvent(const JoyDeviceRemovedEvent &) override;
        void update(Float32 elapsedTime) override;
        void render() const override;

    private:
        enum class SetupScreen { Entry, Host, Join, Browser };
        enum class Confirmation { None, Leave, End };
        struct LobbySettingsView {
            Network::Replication::Identity session;
            // Activation also checks the context of other lobby controls.
            bool team, retained;
            bool operator==(const LobbySettingsView &other) const {
                return session == other.session && team == other.team && retained == other.retained;
            }
        };
        struct FinalActionView {
            Client::NetworkJourney journey;
            Network::Replication::Identity session, match;
            bool host;
            Confirmation confirmation;
            bool operator==(const FinalActionView &other) const {
                return journey == other.journey && session == other.session && match == other.match
                    && host == other.host && confirmation == other.confirmation;
            }
        };
        struct PolledConfirmPress {
            bool held = false;
            std::optional<FinalActionView> view;
            void collect(bool pressed, const std::optional<FinalActionView> &visibleView) {
                if (!pressed) view.reset();
                else if (!held) view = visibleView;
                held = pressed;
            }
        };
        struct FailurePress {
            bool held = false, seen = false;
            void collect(bool pressed, bool visible) {
                if (!pressed || !visible) seen = false;
                else if (!held) seen = true;
                held = pressed;
            }
            bool take() {
                const bool pressed = seen;
                seen = false;
                return pressed;
            }
        };
        AppService &service;
        Renderer &renderer;
        Font &font;
        PlayerControlsManager &controlsManager;
        CanonicalWorldPresenter worldPresenter;
        Client::NetworkSessionRuntime runtime;
        Texture menuBannerTexture;
        std::function<void()> renderMenuBackground;
        std::function<void()> renderMainMenu;
        bool entryRuntimeAvailable;
        std::vector<Client::NetworkLocalPlayer> localPlayers;
        std::function<PlayerAppearance(const std::string &)> resolveAppearance;
        std::vector<std::string> availablePersons;
        std::vector<std::string> availableLevels;
        Network::HostComposition::Setup hostSetup;
        std::uint8_t preferredTeamCount = 2;
        bool preferredFriendlyFire = false;
        SetupScreen setupScreen = SetupScreen::Entry;
        std::string address = "127.0.0.1";
        std::string playerHostedAddress = "127.0.0.1";
        std::string playerHostedPort = std::to_string(Network::DefaultServerPort);
        std::string hostCompatiblePort = std::to_string(Network::DefaultServerPort);
        std::optional<std::string> suspendedDirectPort;
        std::string sessionName;
        bool sessionNameRejected = false;
        bool hostPortRejected = false;
        std::string password;
        std::string passwordFeedback;
        bool hostPasswordEditorOpen = false;
        SDL_Keycode hostPasswordActivationKey = SDLK_UNKNOWN;
        bool hostPasswordActivationTextPending = false;
        Client::DirectoryBrowser browser;
        bool followInitialBrowserFocus = false;
        std::string selectedListing;
        std::string selectedSessionIdentity;
        std::optional<Client::DirectoryListing> browserSelection;
        bool joinFromBrowser = false;
        int browserScroll = 0;
        int browserDetailScroll = 0, browserRosterScroll = 0, browserRosterColumn = 0;
        bool browserPreviousHeld = false, browserNextHeld = false;
        Network::ListeningSelection listening;
        std::vector<std::string> hostAddresses;
        bool hostAddressSelectorOpen = false;
        Float32 hostAddressRefreshElapsed = 0;
        std::size_t hostAddressHighlight = 0;
        std::size_t hostAddressScroll = 0;
        std::string port = std::to_string(Network::DefaultServerPort);
        int focus = 0;
        int setupScroll = 0;
        int setupPersonsScroll = 0, setupPlayersScroll = 0;
        FinalSummaryPresentation::Scroll finalScroll, retainedScroll;
        Network::Replication::Identity finalSession = 0, finalMatch = 0;
        int rankingScroll = 0;
        Confirmation confirmation = Confirmation::None;
        Confirmation departure = Confirmation::None;
        bool confirmationInputArmed = false;
        bool scoreOverlay = false;
        std::uint32_t consumedKeyboardActions = 0;
        bool previousRoundSummary = false;
        bool controllerConfirm = false, controllerBack = false, controllerUp = false, controllerDown = false;
        bool controllerLeft = false, controllerRight = false;
        bool controllerSessionBack = false;
        bool sampleNavigationOnOpen = false;
        FailurePress failureBackPress, failureSessionBackPress, failureConfirmPress;
        PolledConfirmPress controllerConfirmPress, keyboardConfirmPress;
        Client::NetworkJourney lastJourney = Client::NetworkJourney::Inactive;
        Client::NetworkJourney lastStableJourney = Client::NetworkJourney::Inactive;
        bool previousRetryEligible = false;
        // Presentation only: remember a pointer hold, never defer activation to release.
        bool pointerHeld = false;
        Int32 pointerX = 0, pointerY = 0;
        SetupScreen pointerScreen = SetupScreen::Entry;
        Confirmation pointerConfirmation = Confirmation::None;
        Client::NetworkJourney pointerJourney = Client::NetworkJourney::Inactive;
        mutable Client::NetworkJourney renderingJourney = Client::NetworkJourney::Inactive;
        mutable std::optional<LobbySettingsView> renderedLobbySettings;
        mutable std::optional<Int32> renderedLobbyRetryBottom;
        mutable std::optional<FinalActionView> renderedFinalActions;

        void beforeStart(Context *) override;
        void beforeClose(Context *) override;
        void inputEventsCollected() override;
        std::optional<LobbySettingsView> lobbySettingsView(const Client::NetworkRuntimeSnapshot &snapshot) const;
        std::optional<FinalActionView> finalActionView(const Client::NetworkRuntimeSnapshot &snapshot) const;
        bool actionsWereRendered(const Client::NetworkRuntimeSnapshot &snapshot) const;
        void activate(SDL_Keycode keyboardSource = SDLK_UNKNOWN,
                      const Client::NetworkRuntimeSnapshot *inputSnapshot = nullptr);
        void showConfirmation(Confirmation value);
        void back();
        void exitFailure();
        void moveFocus(int direction);
        void syncLobbyScroll(const Client::NetworkRuntimeSnapshot &snapshot);
        void syncSetupScroll();
        void rescanControls();
        void cycleControl(std::size_t playerIndex, int direction = 1);
        void cyclePerson(std::size_t playerIndex, int direction = 1);
        void reconcileRestoredLocalPlayers();
        bool setupValid(std::string &reason) const;
        bool retryEligible(const Client::NetworkRuntimeSnapshot &snapshot, std::string &reason) const;
        bool startEligible(const Client::NetworkRuntimeSnapshot &snapshot, std::string &reason) const;
        bool localReadyEligible(std::string &reason) const;
        bool endpoint(Network::Endpoint &result) const;
        bool editingEndpoint(const Client::NetworkRuntimeSnapshot &snapshot) const;
        static constexpr int HostSessionNameFocus = -1;
        static constexpr int PasswordFocus = 2, HostPasswordRemoveFocus = 3;
        bool editingSessionName() const {
            return setupScreen == SetupScreen::Host && focus == HostSessionNameFocus;
        }
        bool editingPassword() const {
            return focus == PasswordFocus
                && (setupScreen == SetupScreen::Join || (setupScreen == SetupScreen::Host && hostPasswordEditorOpen));
        }
        int setupFields() const {
            return HostPasswordRemoveFocus + (setupScreen == SetupScreen::Host && hostPasswordEditorOpen ? 1 : 0);
        }
        bool boundSelection() const { return setupScreen == SetupScreen::Join && joinFromBrowser && browserSelection.has_value(); }
        bool boundDedicated() const { return boundSelection() && browserSelection->dedicated(); }
        std::vector<std::string> boundContextLines() const;
        int setupFirstRow() const;
        int setupPanelBottom() const { return setupScreen == SetupScreen::Host ? 158 : 202; }
        int setupVisibleRows() const;
        void clearPassword();
        void clearSessionName();
        void clearConfirmedPassword();
        void clearBrowserBinding();
        void enterDirectSetup();
        void joinEndpoint(const Network::Endpoint &endpoint);
        void enterText(std::string_view text);
        bool refreshHostAddresses(bool initialSelection);
        void moveListeningFocus(int direction);
        void activateListeningChoice();
        std::string listeningSummary() const;
        std::vector<std::string> additionalListenHosts() const;
        std::string serverExecutable() const;
        void drawText(Int32 x, Int32 y, const std::string &text, Color color = Color::BLACK) const;
        void drawClippedText(Int32 x, Int32 y, const std::string &text, std::size_t characters,
                             Color color = Color::BLACK) const;
        void drawWrappedText(Int32 x, Int32 y, const std::string &text,
                             std::size_t charactersPerLine, std::size_t maximumLines,
                             Color color = Color::BLACK) const;
        void drawBevel(Int32 x, Int32 y, Int32 width, Int32 height, bool inset = false) const;
        void drawPanel(Int32 x, Int32 y, Int32 width, Int32 height, const std::string &title) const;
        void drawField(Int32 x, Int32 y, Int32 width, Int32 height, bool selected = false) const;
        void drawButton(Int32 x, Int32 y, Int32 width, Int32 height, const std::string &text,
                        bool selected, bool enabled = true, bool clientSpace = false) const;
        void drawAction(Int32 y, const std::string &text, bool selected, bool enabled = true) const;
        void drawFocusKeyline(Int32 x, Int32 y, Int32 width, Int32 height, bool selected) const;
        void drawMenuCanvas(Int32 width, Int32 height) const;
        void drawPlayers(const Client::NetworkRuntimeSnapshot &snapshot) const;
        struct MatchStatus {
            std::vector<std::string> rows;
            bool rightFits;
        };
        MatchStatus matchStatus(const Client::NetworkRuntimeSnapshot &snapshot, Int32 width,
                                const std::string &connectionState = "Connected",
                                bool showLiveNetworkState = true) const;
        void drawMatch(const Client::NetworkRuntimeSnapshot &snapshot, Int32 width, Int32 height,
                       bool interactive = true, const std::string &connectionState = "Connected",
                       bool showLiveNetworkState = true) const;
        void drawLobby(const Client::NetworkRuntimeSnapshot &snapshot) const;
        void drawSummary(const Client::NetworkRuntimeSnapshot &snapshot) const;
        FinalSummaryPresentation::Plan finalSummaryPlan(const Client::NetworkRuntimeSnapshot &snapshot) const;
        void moveFinalSummary(const Client::NetworkRuntimeSnapshot &snapshot, int rows, int columns);
        FinalSummaryPresentation::Plan retainedResultPlan(const Network::Replication::CanonicalState &state) const;
        void moveRetainedResult(const Network::Replication::CanonicalState &state, int rows, int columns);
        void drawRetainedResult(const Client::NetworkRuntimeSnapshot &snapshot) const;
        void drawRoundSummary(const Client::NetworkRuntimeSnapshot &snapshot,
                               Int32 width, Int32 height, int statusRows) const;
        void drawRetainedContext(const Client::NetworkRuntimeSnapshot &snapshot, Int32 width, Int32 height) const;
        void drawReconnectPanel(const Client::NetworkRuntimeSnapshot &snapshot, Int32 width, Int32 height) const;
        void drawHostEndedPanel(const Client::NetworkRuntimeSnapshot &snapshot, Int32 width, Int32 height) const;
        void drawActiveScore(const Network::Replication::CanonicalState &state) const;
        void drawConfirmation() const;
        void drawBrowser() const;
        const Client::DirectoryListing *selectedBrowserListing() const;
        const std::vector<std::string> *browserRoster(const Client::DirectoryListing *selected) const;
        void setBrowserSelection(const Client::DirectoryListing &row);
        int browserViewportAt(Int32 x, Int32 y) const;
        void scrollBrowserDetail(int target, int rows, int columns);
        void selectBrowserRow(int direction);
        void joinSelected();
        bool browserFocusEnabled(int index) const;
    };
}

#endif
