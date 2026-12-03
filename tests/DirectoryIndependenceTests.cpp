#include "TestHarness.h"
#include "source/client/HostDirectory.h"
#include "source/client/NetworkSessionRuntime.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <thread>
#include <mutex>
#include <utility>

namespace {
    using namespace Duel6;
    using namespace std::chrono_literals;
    struct Port {
        int socket = ::socket(AF_INET, SOCK_STREAM, 0);
        std::uint16_t number = 0;
        Port() {
            D6R_REQUIRE(socket >= 0);
            sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            D6R_REQUIRE(bind(socket, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
            socklen_t length = sizeof(address);
            D6R_REQUIRE(getsockname(socket, reinterpret_cast<sockaddr *>(&address), &length) == 0);
            number = ntohs(address.sin_port);
        }
        void release() { if (socket >= 0) { close(socket); socket = -1; } }
        ~Port() { release(); }
    };
    struct Environment {
        std::string key;
        std::optional<std::string> previous;
        Environment(const char *name, const std::string &value) : key(name) {
            if (const auto *old = std::getenv(name)) previous = old;
            D6R_REQUIRE(setenv(name, value.c_str(), 1) == 0);
        }
        ~Environment() { if (previous) setenv(key.c_str(), previous->c_str(), 1); else unsetenv(key.c_str()); }
    };
    template<typename Predicate> bool await(Predicate predicate, std::chrono::seconds timeout = 10s) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        do { if (predicate()) return true; std::this_thread::sleep_for(5ms); }
        while (std::chrono::steady_clock::now() < deadline);
        return predicate();
    }
}

D6R_TEST_CASE("NET-DIR publication revalidates concrete coverage updates one listing and removes unavailable coverage") {
    // Synchronized protocol mock, not emulator or hosted backend evidence.
    std::mutex mutex;
    std::optional<std::vector<std::string>> addresses = std::vector<std::string>{"127.0.0.1", "10.0.0.20", "10.0.0.3"};
    std::vector<std::pair<std::string, std::string>> requests;
    const std::string id(32, 'a'), owner(64, 'b');
    const auto session = Client::directorySessionId(99);
    unsigned revision = 0;
    Client::DirectoryPublisherDependencies dependencies;
    dependencies.listeningAddresses = [&] { std::lock_guard<std::mutex> lock(mutex); return addresses; };
    dependencies.request = [&](const auto &method, const auto &path, const auto &body, const auto &token, auto expectedRevision, const auto *) {
        std::lock_guard<std::mutex> lock(mutex);
        requests.emplace_back(method, body);
        if (method != "POST") {
            D6R_REQUIRE_EQ(std::string("/v1/listings/") + id, path);
            D6R_REQUIRE_EQ(owner, token); D6R_REQUIRE_EQ(revision, expectedRevision);
        }
        if (method == "DELETE") return Client::DirectoryResponse{204, {}};
        ++revision;
        const auto address = body.find("1.2.3.4") != std::string::npos ? "1.2.3.4" : "10.0.0.3";
        return Client::DirectoryResponse{method == "POST" ? 201 : 200,
            "{\"id\":\"" + id + "\",\"sessionId\":\"" + session + "\",\"address\":\"" + address
            + "\",\"port\":26660,\"players\":1,\"capacity\":15,\"mode\":\"deathmatch\",\"phase\":\"lobby\","
            "\"passwordRequired\":false,\"expiresAt\":2000000000000,\"revision\":" + std::to_string(revision)
            + ",\"ownerToken\":\"" + owner + "\"}"};
    };
    Client::DirectoryPublisher publisher({"0.0.0.0"}, dependencies);
    Client::DirectoryListing listing;
    listing.sessionId = session; listing.endpoint = {"0.0.0.0", 26660};
    listing.players = 1; listing.capacity = 15; listing.mode = "deathmatch"; listing.phase = "lobby";
    publisher.update(listing);
    D6R_REQUIRE(await([&] { return publisher.available() && !publisher.busy(); }));
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE_EQ(1u, requests.size());
        D6R_REQUIRE(requests.front().second.find("10.0.0.3") != std::string::npos);
        D6R_REQUIRE(requests.front().second.find("0.0.0.0") == std::string::npos);
        addresses->push_back("1.2.3.4");
    }
    publisher.retry();
    D6R_REQUIRE(await([&] { return publisher.available() && !publisher.busy(); }));
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE_EQ(2u, requests.size()); D6R_REQUIRE_EQ(std::string("PUT"), requests.back().first);
        D6R_REQUIRE(requests.back().second.find("1.2.3.4") != std::string::npos);
        addresses.reset();
    }
    publisher.retry();
    D6R_REQUIRE(await([&] { return !publisher.available() && !publisher.busy(); }));
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE_EQ(3u, requests.size()); D6R_REQUIRE_EQ(std::string("DELETE"), requests.back().first);
    }
    publisher.stop();
    Client::DirectoryPublisher loopbackOnly({"127.0.0.1"}, dependencies);
    loopbackOnly.update(listing);
    D6R_REQUIRE(await([&] { return !loopbackOnly.busy(); }));
    D6R_REQUIRE(!loopbackOnly.available()); loopbackOnly.stop();
    { std::lock_guard<std::mutex> lock(mutex); D6R_REQUIRE_EQ(3u, requests.size()); }
}

D6R_TEST_CASE("NET-DIR roster negotiation keeps one owner through a strict metadata-only service") {
    std::mutex mutex;
    const std::string id(32, 'a'), owner(64, 'b');
    const auto session = Client::directorySessionId(14);
    unsigned revision = 0, strictRejects = 0, nextStrictRejects = 0;
    bool oldService = false;
    std::function<void()> coalesceBeforeAck;
    std::vector<std::string> accepted;
    Client::DirectoryPublisherDependencies dependencies;
    dependencies.listeningAddresses = [] { return std::vector<std::string>{"10.0.0.3"}; };
    dependencies.request = [&](const auto &method, const auto &path, const auto &body, const auto &token,
                               unsigned expected, const auto *) {
        std::lock_guard<std::mutex> lock(mutex);
        if (method != "POST") {
            D6R_REQUIRE_EQ(std::string("/v1/listings/") + id, path);
            D6R_REQUIRE_EQ(owner, token);
            D6R_REQUIRE_EQ(revision, expected);
        } else D6R_REQUIRE_EQ(0u, revision); // No duplicate registration.
        if (method == "DELETE") return Client::DirectoryResponse{204, {}};
        if ((oldService || nextStrictRejects) && body.find("connectedPlayers") != std::string::npos) {
            ++strictRejects;
            if (nextStrictRejects) --nextStrictRejects;
            return Client::DirectoryResponse{400, {}};
        }
        accepted.push_back(body);
        if (auto update = std::exchange(coalesceBeforeAck, {})) update();
        return Client::DirectoryResponse{method == "POST" ? 201 : 200,
            "{\"id\":\"" + id + "\",\"sessionId\":\"" + session + "\",\"address\":\"10.0.0.3\","
            "\"port\":26660,\"players\":1,\"capacity\":15,\"mode\":\"deathmatch\",\"phase\":\"lobby\","
            "\"passwordRequired\":false,\"expiresAt\":2000000000000,\"revision\":" + std::to_string(++revision)
            + ",\"ownerToken\":\"" + owner + "\"" + (oldService ? "" : ",\"connectedRosterSupported\":true") + "}"};
    };
    Client::DirectoryPublisher publisher({"0.0.0.0"}, dependencies);
    Client::DirectoryListing row;
    row.sessionId = session; row.endpoint = {"0.0.0.0", 26660}; row.players = 1;
    row.capacity = 15; row.mode = "deathmatch"; row.phase = "lobby";
    row.connectedPlayers = std::vector<std::string>{u8"\"\\é"};
    publisher.update(row);
    const auto current = [&](unsigned target, std::chrono::seconds timeout = 10s) {
        return await([&] {
            std::lock_guard<std::mutex> lock(mutex);
            return revision >= target && publisher.available() && !publisher.busy();
        }, timeout);
    };
    D6R_REQUIRE(current(2));
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE(accepted[0].find("connectedPlayers") == std::string::npos);
        D6R_REQUIRE(accepted[1].find("\"connectedPlayers\":[\"IlzDqQ\"]") != std::string::npos);
        oldService = true;
    }
    row.connectedPlayers = std::vector<std::string>{"Renamed"};
    publisher.update(row);
    D6R_REQUIRE(current(3));
    row.connectedPlayers->clear();
    publisher.update(row);
    D6R_REQUIRE(current(4));
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE_EQ(1u, strictRejects);
        D6R_REQUIRE(accepted[2].find("connectedPlayers") == std::string::npos);
        D6R_REQUIRE(accepted[3].find("connectedPlayers") == std::string::npos);
        oldService = false;
    }
    publisher.retry();
    D6R_REQUIRE(current(6));
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE(accepted[4].find("connectedPlayers") == std::string::npos);
        D6R_REQUIRE(accepted[5].find("\"connectedPlayers\":[]") != std::string::npos);
        // Strict instance rejects the extended PUT, capable instance accepts
        // the core fallback. The listing then needs a prompt named renewal.
        nextStrictRejects = 1;
    }
    row.connectedPlayers = std::vector<std::string>{"A"};
    publisher.update(row);
    D6R_REQUIRE(current(8));
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE_EQ(2u, strictRejects);
        D6R_REQUIRE(accepted[6].find("connectedPlayers") == std::string::npos);
        D6R_REQUIRE(accepted[7].find("\"connectedPlayers\":[\"QQ\"]") != std::string::npos);
        nextStrictRejects = 3;
    }
    row.connectedPlayers = std::vector<std::string>{"B"};
    publisher.update(row);
    D6R_REQUIRE(current(10));
    std::this_thread::sleep_for(1200ms); // More than the prompt writer's one-second coalescing interval.
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE_EQ(10u, revision);
        D6R_REQUIRE_EQ(1u, nextStrictRejects);
        nextStrictRejects = 2;
        auto newest = row;
        newest.connectedPlayers = std::vector<std::string>{"D"};
        // A capable instance acknowledges C's metadata fallback after D has
        // arrived. Strict also rejects D once, so D needs its own prompt repair.
        coalesceBeforeAck = [&publisher, newest] { publisher.update(newest); };
    }
    row.connectedPlayers = std::vector<std::string>{"C"};
    publisher.update(row);
    D6R_REQUIRE(current(13, 5s));
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE_EQ(13u, revision);
        D6R_REQUIRE_EQ(6u, strictRejects);
        D6R_REQUIRE(accepted[10].find("connectedPlayers") == std::string::npos);
        D6R_REQUIRE(accepted[11].find("connectedPlayers") == std::string::npos);
        D6R_REQUIRE(accepted[12].find("\"connectedPlayers\":[\"RA\"]") != std::string::npos);
    }
    publisher.stop();
}

D6R_TEST_CASE("NET-DIR optional session name negotiates and renews on one owned listing") {
    const std::string id(32, 'a'), owner(64, 'b');
    const auto session = Client::directorySessionId(14);
    constexpr auto encoded = "\"sessionName\":\"ICJcw6kg\"";
    unsigned revision = 0, rejected = 0;
    std::mutex mutex;
    bool nameSupported = false;
    std::vector<std::string> writes;
    Client::DirectoryPublisherDependencies dependencies;
    dependencies.listeningAddresses = [] { return std::vector<std::string>{"10.0.0.3"}; };
    dependencies.request = [&](const auto &method, const auto &path, const auto &body, const auto &token,
                               unsigned expected, const auto *) {
        std::lock_guard<std::mutex> lock(mutex);
        if (method == "POST") {
            D6R_REQUIRE_EQ(std::string("/v1/listings"), path);
            D6R_REQUIRE_EQ(0u, revision);
        } else {
            D6R_REQUIRE_EQ(std::string("/v1/listings/") + id, path);
            D6R_REQUIRE_EQ(owner, token); D6R_REQUIRE_EQ(revision, expected);
        }
        if (method == "DELETE") return Client::DirectoryResponse{204, {}};
        if (!nameSupported && body.find("\"sessionName\"") != std::string::npos) {
            ++rejected;
            return Client::DirectoryResponse{400, {}};
        }
        writes.push_back(body);
        const auto phase = body.find("first-round") != std::string::npos ? "first-round" : "lobby";
        return Client::DirectoryResponse{method == "POST" ? 201 : 200,
            "{\"id\":\"" + id + "\",\"ownerToken\":\"" + owner + "\",\"sessionId\":\"" + session
            + "\",\"address\":\"10.0.0.3\",\"port\":26660,\"mode\":\"deathmatch\",\"phase\":\"" + phase
            + "\",\"players\":1,\"capacity\":15,\"passwordRequired\":false,\"expiresAt\":2000000000000,\"revision\":"
            + std::to_string(++revision) + ",\"connectedRosterSupported\":true"
            + (nameSupported ? ",\"sessionNameSupported\":true" : "") + "}"};
    };
    Client::DirectoryPublisher publisher({"0.0.0.0"}, dependencies, u8" \"\\é ");
    Client::DirectoryListing row;
    row.sessionId = session; row.endpoint = {"0.0.0.0", 26660}; row.players = 1;
    row.capacity = 15; row.mode = "deathmatch"; row.phase = "lobby";
    row.connectedPlayers = std::vector<std::string>{"A"};
    const auto waitFor = [&](unsigned target) {
        D6R_REQUIRE(await([&] {
            std::lock_guard<std::mutex> lock(mutex);
            return revision >= target && publisher.available() && !publisher.busy();
        }));
    };
    publisher.update(row); waitFor(2);
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE(writes[1].find("\"sessionName\"") == std::string::npos);
        nameSupported = true;
    }
    row.phase = "first-round"; publisher.update(row); waitFor(4);
    row.phase = "lobby"; publisher.update(row); waitFor(5);
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE(writes[3].find(encoded) != std::string::npos && writes[4].find(encoded) != std::string::npos);
        nameSupported = false;
    }
    publisher.retry(); waitFor(6); publisher.stop();
    {
        std::lock_guard<std::mutex> lock(mutex);
        D6R_REQUIRE_EQ(1u, rejected);
        D6R_REQUIRE(writes.back().find("\"sessionName\"") == std::string::npos
                    && writes.back().find("\"connectedPlayers\":[\"QQ\"]") != std::string::npos);
    }
}

D6R_TEST_CASE("Directory outage does not block actual protected Host direct Join or End") {
    Port offline; // Bound but never listening: a real unavailable loopback origin.
    Environment url("D6R_DIRECTORY_URL", "http://127.0.0.1:" + std::to_string(offline.number));
    Environment http("D6R_DIRECTORY_ALLOW_HTTP", "1");
    Client::DirectoryBrowser browser;
    browser.refresh();
    D6R_REQUIRE(await([&] { browser.update(); return !browser.loading(); }));
    D6R_REQUIRE(!browser.available());
    std::string server = D6R_DIRECTORY_SERVER, resources = D6R_DIRECTORY_RESOURCES;
    if (const char *bundle = std::getenv("D6R_TEST_BUNDLE")) {
        const auto root = std::filesystem::canonical(bundle);
        server = (root / "Contents/MacOS/Duel 6 Reloaded").string();
        resources = (root / "Contents/Resources").string();
    }
    Port available; available.release();
    Network::Endpoint endpoint{"127.0.0.1", available.number};
    Network::HostComposition::Setup setup;
    setup.localPlayerNames = {"Outage host"}; setup.fixedLevel = "levels/duel_01.json";
    setup.password = std::make_shared<Network::SessionPassword>("isolated-outage-fixture");
    Client::NetworkSessionRuntime host, guest;
    const auto pump = [&] { host.update(); guest.update(); };
    const auto awaitStage = [&](const char *stage, auto predicate) {
        if (await(predicate)) return;
        const auto hosted = host.snapshot(), joined = guest.snapshot();
        Test::fail(stage, __FILE__, __LINE__, "host-journey=" + std::to_string(static_cast<unsigned>(hosted.journey))
            + ";guest-journey=" + std::to_string(static_cast<unsigned>(joined.journey))
            + ";host-failure=" + hosted.failure + ";guest-failure=" + joined.failure);
    };
    D6R_REQUIRE(host.startHost(endpoint, server, resources, setup, {{"Outage host", nullptr, {}}}));
    awaitStage("directory outage host readiness", [&] { pump(); return host.snapshot().journey == Client::NetworkJourney::Lobby; });
    D6R_REQUIRE(guest.join(endpoint, resources, {{"Outage guest", nullptr, {}}}, setup.password));
    awaitStage("directory outage protected direct admission", [&] { pump(); return guest.snapshot().journey == Client::NetworkJourney::Lobby; });
    D6R_REQUIRE(!host.snapshot().directoryAvailable);
    D6R_REQUIRE(guest.snapshot().canonical && guest.snapshot().canonical->players.size() == 2);
    host.endSession();
    awaitStage("directory outage intentional End", [&] { pump(); return host.snapshot().journey == Client::NetworkJourney::Inactive
        && guest.snapshot().journey == Client::NetworkJourney::HostEnded; });
}

D6R_TEST_CASE("NET-DIR dedicated publisher uses frontend without interface discovery and rotates owner after lost removal") {
    std::mutex mutex;
    std::vector<std::string> methods;
    unsigned registrations = 0;
    Client::DirectoryPublisherDependencies dependencies;
    dependencies.listeningAddresses = []() -> std::optional<std::vector<std::string>> {
        Test::fail("dedicated must not enumerate backend interfaces", __FILE__, __LINE__); return {};
    };
    dependencies.request = [&](const auto &method, const auto &path, const auto &body, const auto &owner, auto, const auto *) {
        std::lock_guard<std::mutex> lock(mutex);
        methods.push_back(method);
        D6R_REQUIRE(path.rfind("/v2/listings", 0) == 0);
        if (method == "DELETE") return Client::DirectoryResponse{503, {}};
        D6R_REQUIRE_EQ(std::string("POST"), method);
        D6R_REQUIRE(owner.empty());
        ++registrations;
        D6R_REQUIRE(body.find("arena.example.test") != std::string::npos);
        D6R_REQUIRE(body.find("127.0.0.1") == std::string::npos);
        return Client::DirectoryResponse{201, body.substr(0, body.size() - 1)
            + ",\"id\":\"" + std::string(32, registrations == 1 ? 'a' : 'b') + "\",\"ownerToken\":\""
            + std::string(64, registrations == 1 ? 'c' : 'd')
            + "\",\"revision\":1,\"expiresAt\":2000000000000}"};
    };
    Client::DirectoryPublisher publisher({}, dependencies);
    Client::DirectoryListing listing;
    listing.hosting = "dedicated"; listing.protection = "password"; listing.passwordRequired = true; listing.admission = "open";
    listing.endpoint = {"arena.example.test", 26660}; listing.phase = "idle"; listing.mode = "deathmatch";
    listing.capacity = 15; listing.sessionId = Client::directorySessionId(42);
    publisher.update(listing);
    D6R_REQUIRE(await([&] { return publisher.available() && !publisher.busy(); }));
    listing.sessionId = Client::directorySessionId(43);
    publisher.update(listing);
    D6R_REQUIRE(await([&] { std::lock_guard<std::mutex> lock(mutex); return registrations == 2; }));
    publisher.stop();
    std::lock_guard<std::mutex> lock(mutex);
    D6R_REQUIRE(methods == std::vector<std::string>({"POST", "DELETE", "POST", "DELETE"}));
}

D6R_TEST_CASE("NET-DIR publication request failure remains isolated and recoverable") {
    std::atomic<unsigned> attempts{0};
    Client::DirectoryPublisherDependencies dependencies;
    dependencies.request = [&](const auto &method, const auto &, const auto &body, const auto &, auto, const auto *) {
        if (method == "DELETE") return Client::DirectoryResponse{204, {}};
        if (++attempts == 1) throw std::runtime_error("disclosed request failure fixture");
        return Client::DirectoryResponse{201, body.substr(0, body.size() - 1)
            + ",\"id\":\"" + std::string(32, 'a') + "\",\"ownerToken\":\"" + std::string(64, 'b')
            + "\",\"revision\":1,\"expiresAt\":2000000000000}"};
    };
    Client::DirectoryPublisher publisher({}, dependencies);
    Client::DirectoryListing listing;
    listing.hosting = "dedicated"; listing.protection = "none"; listing.passwordRequired = false; listing.admission = "open";
    listing.endpoint = {"arena.example.test", 26660}; listing.phase = "idle"; listing.mode = "deathmatch";
    listing.capacity = 15; listing.sessionId = Client::directorySessionId(42);
    publisher.update(listing);
    D6R_REQUIRE(await([&] { return attempts == 1 && !publisher.busy(); }));
    D6R_REQUIRE(!publisher.available());
    publisher.retry();
    D6R_REQUIRE(await([&] { return publisher.available() && !publisher.busy(); }));
    publisher.stop();
}

D6R_TEST_CASE("R2 directory collision uses validated URL host and effective numeric port without aliases") {
    const Network::Endpoint frontend{"ArEnA.ExAmPlE.TeSt", 443};
    for (const auto *origin: {"https://arena.example.test", "https://arena.example.test:443",
            "https://arena.example.test:0443", "https://ARENA.EXAMPLE.TEST:00443/", "https://arena.example.test:443/directory"})
        D6R_REQUIRE(Client::directoryOriginMatchesFrontend(origin, frontend));
    for (const auto *origin: {"", "not-a-url", "https://arena.example.test:444", "https://other.example.test:443",
            "http://arena.example.test", "https://127.0.0.1:443"})
        D6R_REQUIRE(!Client::directoryOriginMatchesFrontend(origin, frontend));
}
