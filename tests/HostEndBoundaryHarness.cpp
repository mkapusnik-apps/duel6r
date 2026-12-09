#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <set>
#include <thread>
#include <vector>
#include <list>
#include <unordered_map>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "tests/TestHarness.h"
#include "tests/HostEndBoundaryControl.h"
#include "source/client/HostServiceSupervisor.h"
#define private public
#include "source/Application.h"
#include "source/Menu.h"
#include "source/NetworkMenu.h"
#undef private

namespace {
    using namespace Duel6;
    using namespace std::chrono_literals;
    namespace fs = std::filesystem;

    std::uint16_t freePort() {
        const int descriptor = ::socket(AF_INET, SOCK_STREAM, 0);
        D6R_REQUIRE(descriptor >= 0);
        sockaddr_in address{};
        address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        const int bound = ::bind(descriptor, reinterpret_cast<sockaddr *>(&address), sizeof(address));
        socklen_t size = sizeof(address);
        const int queried = ::getsockname(descriptor, reinterpret_cast<sockaddr *>(&address), &size);
        ::close(descriptor);
        D6R_REQUIRE(bound == 0 && queried == 0);
        return ntohs(address.sin_port);
    }

    void key(Application &application, Context &context, SDL_Keycode code) {
        for (const auto type: {SDL_KEYDOWN, SDL_KEYUP}) {
            SDL_Event event{};
            event.type = type; event.key.type = type; event.key.keysym.sym = code;
            D6R_REQUIRE_EQ(1, SDL_PushEvent(&event));
            application.processEvents(context);
        }
    }

    int run(int argc, char **argv) {
        fs::path runDirectory, captures;
        std::string scenario = "host-end", captureState = "both";
        unsigned port = 0, holdSeconds = 0;
        for (int index = 1; index < argc; ++index) {
            const std::string argument = argv[index];
            D6R_REQUIRE(index + 1 < argc);
            const std::string value = argv[++index];
            if (argument == "--run-dir") runDirectory = fs::absolute(value);
            else if (argument == "--scenario") scenario = value;
            else if (argument == "--port") port = std::stoul(value);
            else if (argument == "--hold-seconds") holdSeconds = std::stoul(value);
            else if (argument == "--capture-dir") captures = fs::absolute(value);
            else if (argument == "--capture-state") captureState = value;
            else throw std::runtime_error("Unknown harness argument");
        }
        D6R_REQUIRE(!runDirectory.empty() && (scenario == "host-end" || scenario == "ordinary-close"));
        D6R_REQUIRE(port <= 65535 && holdSeconds <= 300);
        D6R_REQUIRE(captureState == "both" || captureState == "host-ended" || captureState == "entry");
        D6R_REQUIRE(captures.empty() || scenario == "host-end");
        // Each invocation owns new data/session files; never reset shared data.
        D6R_REQUIRE(fs::create_directory(runDirectory));
        fs::copy(D6R_TEST_RESOURCE_DIR, runDirectory, fs::copy_options::recursive);
        fs::copy_file(D6R_RUNTIME_TEST_SERVER, runDirectory / "duel6r");
        fs::current_path(runDirectory);
        const Network::Endpoint endpoint{"127.0.0.1", static_cast<std::uint16_t>(port ? port : freePort())};
        std::cout << "[boundary] scenario=" << scenario << ";endpoint=127.0.0.1:" << endpoint.port << std::endl;

        auto control = std::make_shared<Test::HostEndBoundaryControl>();
        Test::installHostEndBoundaryControl(control);
        char name[] = "duel6r-host-end-boundary-harness";
        char *arguments[] = {name};
        Application application(1, arguments);
        auto k1 = PlayerControls::keyboardControls("K1", application.input,
                SDLK_LEFT, SDLK_RIGHT, SDLK_UP, SDLK_DOWN, SDLK_RCTRL, SDLK_RSHIFT, SDLK_RETURN);
        auto k2 = PlayerControls::keyboardControls("K2", application.input,
                SDLK_a, SDLK_d, SDLK_w, SDLK_s, SDLK_q, SDLK_1, SDLK_2);
        NetworkMenu host(*application.service, application.gameResources, application.menu->menuBannerTexture,
                         [&] { application.menu->renderMenuBackground(); });
        Context::push(*application.menu);
        // Close guest contexts before the host/controls on every failure path.
        struct PopContexts { ~PopContexts() { while (Context::exists()) Context::pop(); } } popContexts;
        auto &guest = *application.menu->networkMenu;
        Network::HostComposition::Setup setup;
        setup.localPlayerNames = {"Boundary host"};
        setup.levelPlan = "Fixed level"; setup.fixedLevel = "levels/duel_01.json";
        setup.quickLiquid = false;
        host.localPlayers = {{"Boundary host", k1.get(), "K1"}};
        host.hostSetup = setup;
        std::vector<std::string> playableCatalog;
        for (Size index = 0; index < application.menu->levelList.getLength(); ++index)
            playableCatalog.push_back(application.menu->levelList.getPath(index));
        const std::set<std::string> localCatalog(playableCatalog.begin(), playableCatalog.end());
        D6R_REQUIRE(localCatalog.count(setup.fixedLevel) == 1);
        guest.open({{"Boundary guest", k2.get(), "K2"}}, setup, {"Boundary guest"}, playableCatalog);

        const auto frame = [&] {
            application.processEvents(Context::getCurrent());
            host.update(0);
            if (guest.isCurrent() && !guest.isClosed()) guest.update(0);
            if (guest.isCurrent() && guest.isClosed()) Context::pop();
            Context::getCurrent().render();
            application.video->screenUpdate(application.console, *application.font);
        };
        const auto pump = [&](auto predicate, std::chrono::milliseconds timeout) {
            const auto deadline = std::chrono::steady_clock::now() + timeout;
            do {
                frame();
                if (predicate()) return true;
                std::this_thread::sleep_for(5ms);
            } while (std::chrono::steady_clock::now() < deadline);
            return predicate();
        };
        // Prepare the real menu asset before any backend deadline starts. Do not
        // force a texture or assume asynchronous preparation finished already.
        D6R_REQUIRE(pump([&] { return application.menu->hasMenuBackground; }, 5s));
        D6R_REQUIRE(host.runtime.startHost(endpoint, D6R_RUNTIME_TEST_SERVER, runDirectory.string(), setup, host.localPlayers));
        D6R_REQUIRE(pump([&] { return host.runtime.snapshot().journey == Client::NetworkJourney::Lobby; }, 10s));
        D6R_REQUIRE(guest.runtime.join(endpoint, runDirectory.string(), guest.localPlayers));
        D6R_REQUIRE(pump([&] { return guest.runtime.snapshot().journey == Client::NetworkJourney::Lobby; }, 10s));
        for (const auto *runtime: {&host.runtime, &guest.runtime}) {
            const auto snapshot = runtime->snapshot();
            D6R_REQUIRE(snapshot.canonical);
            const auto &advertised = snapshot.canonical->settings.levels;
            D6R_REQUIRE(localCatalog == std::set<std::string>(advertised.begin(), advertised.end()));
        }
        const auto arenaReady = [&] {
            const auto snapshot = guest.runtime.snapshot();
            const auto &presenter = guest.worldPresenter;
            return snapshot.canonical && snapshot.canonical->round && presenter.level && presenter.levelRenderData
                    && presenter.loadedLevel == setup.fixedLevel
                    && presenter.loadedLevel == snapshot.canonical->round->level
                    && presenter.loadedSession == snapshot.canonical->sessionId
                    && presenter.loadedMatch == snapshot.canonical->matchId
                    && presenter.loadedRound == snapshot.canonical->round->roundId
                    && presenter.loadedMirror == snapshot.canonical->round->mirrored;
        };
        host.runtime.setReady(true); guest.runtime.setReady(true);
        D6R_REQUIRE(pump([&] {
            const auto snapshot = host.runtime.snapshot();
            return snapshot.canonical && snapshot.canonical->participants.size() == 2
                    && std::all_of(snapshot.canonical->participants.begin(), snapshot.canonical->participants.end(),
                                   [](const auto &participant) { return participant.ready; });
        }, 5s));
        host.runtime.startMatch();
        // A runtime can enter Match after its menu update in frame(). Observe
        // entry in both menus before opening a confirmation that entry clears.
        D6R_REQUIRE(pump([&] { return host.runtime.snapshot().journey == Client::NetworkJourney::Match
                && guest.runtime.snapshot().journey == Client::NetworkJourney::Match
                && host.lastStableJourney == Client::NetworkJourney::Match
                && guest.lastStableJourney == Client::NetworkJourney::Match && arenaReady(); }, 10s));
        D6R_REQUIRE(guest.lastStableJourney == Client::NetworkJourney::Match);
        D6R_REQUIRE(arenaReady());
        control->armed = true;
        if (scenario == "host-end") {
            key(application, host, SDLK_ESCAPE);
            D6R_REQUIRE(host.confirmation == NetworkMenu::Confirmation::End);
            frame(); // Release the opening gesture before confirming, as in normal input.
            D6R_REQUIRE(host.confirmation == NetworkMenu::Confirmation::End);
            D6R_REQUIRE(host.confirmationInputArmed);
            key(application, host, SDLK_RETURN); // Confirm the real host End action.
            D6R_REQUIRE(host.runtime.snapshot().journey == Client::NetworkJourney::Cancelling);
        } else host.runtime.supervisor->applicationExit(); // Ordinary exit is never intentional End.

        const auto expected = scenario == "host-end" ? Client::NetworkJourney::HostEnded : Client::NetworkJourney::Reconnecting;
        if (!pump([&] { return guest.runtime.snapshot().journey == expected; }, 5s)) {
            std::ostringstream detail;
            detail << "host-journey=" << static_cast<unsigned>(host.runtime.snapshot().journey)
                   << ";guest-journey=" << static_cast<unsigned>(guest.runtime.snapshot().journey)
                   << ";confirmation=" << static_cast<unsigned>(host.confirmation)
                   << ";notices=" << control->notices << ";rejected-probes=" << control->rejectedProbes
                   << ";sealed-notices=" << control->sealedNotices << ";eligible=" << control->eligibleReceipt;
            Test::fail("actual close-boundary journey", __FILE__, __LINE__, detail.str());
        }
        D6R_REQUIRE_EQ(1u, control->rejectedProbes.load());
        D6R_REQUIRE_EQ(scenario == "host-end" ? 1u : 0u, control->sealedNotices.load());
        D6R_REQUIRE(scenario != "host-end" || control->eligibleReceipt);
        D6R_REQUIRE(arenaReady());
        D6R_REQUIRE_EQ(1280, application.video->getScreen().getClientWidth());
        D6R_REQUIRE_EQ(900, application.video->getScreen().getClientHeight());
        D6R_REQUIRE(application.menu->hasMenuBackground);
        std::cout << "[boundary] actual-match=true;rejected-probes=" << control->rejectedProbes
                  << ";sealed-notices=" << control->sealedNotices << ";eligible-receipt=" << control->eligibleReceipt
                  << ";guest-journey=" << static_cast<unsigned>(guest.runtime.snapshot().journey)
                  << ";catalog-count=" << localCatalog.size() << ";arena-ready=" << arenaReady()
                  << ";level=" << guest.worldPresenter.loadedLevel
                  << ";native-render=1280x900;renderer=" << application.video->getRenderer().getInfo().renderer << std::endl;

        const auto present = [&](const fs::path &filename, bool capture) {
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(holdSeconds);
            do { frame(); std::this_thread::sleep_for(16ms); } while (std::chrono::steady_clock::now() < until);
            if (capture) {
                fs::create_directories(captures);
                const auto path = captures / filename;
                D6R_REQUIRE(!fs::exists(path));
                Context::getCurrent().render();
                application.video->getRenderer().makeScreenshot().save(path.string());
                D6R_REQUIRE(fs::is_regular_file(path));
            }
        };
        if (scenario == "host-end") {
            D6R_REQUIRE(pump([&] { return host.runtime.snapshot().journey == Client::NetworkJourney::Inactive; }, 3s));
            host.update(0); D6R_REQUIRE(host.isClosed());
            present("host-ended-1280x900.png", !captures.empty() && captureState != "entry");
            key(application, guest, SDLK_RETURN); // Actual Return to main menu.
            D6R_REQUIRE(guest.isClosed()); frame();
            D6R_REQUIRE(Context::getCurrent().is(*application.menu));
            D6R_REQUIRE(guest.runtime.snapshot().journey == Client::NetworkJourney::Inactive);
            if (!captures.empty() && captureState != "host-ended") {
                key(application, *application.menu, SDLK_F2);
                D6R_REQUIRE(guest.isCurrent() && guest.setupScreen == NetworkMenu::SetupScreen::Entry && guest.focus == 0);
                present("NET-01.png", true);
            }
        } else {
            const auto snapshot = guest.runtime.snapshot();
            D6R_REQUIRE(snapshot.reconnectSeconds && *snapshot.reconnectSeconds > 0);
            present({}, false);
        }
        guest.runtime.reset(); host.runtime.reset();
        std::cout << "[boundary] cleanup=complete;return-main-menu=" << (scenario == "host-end") << std::endl;
        return 0;
    }
}

int main(int argc, char **argv) {
    try { return run(argc, argv); }
    catch (const std::exception &error) { std::cerr << "[boundary] failure: " << error.what() << '\n'; return 1; }
    catch (...) { std::cerr << "[boundary] failure: native application exception\n"; return 1; }
}
