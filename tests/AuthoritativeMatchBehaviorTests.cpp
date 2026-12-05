#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <tuple>
#include <vector>

// Keep the production access declaration intact: MSVC includes access in member symbols.
#include "source/server/AuthoritativeMatch.h"
// Test-only access permits deterministic version-boundary injection without a
// production diagnostic seam.
#define private public
#include "source/server/AuthoritativeHostedMatchController.h"
#include "source/server/AuthoritativeReplication.h"
#include "source/server/AuthoritativeMatchSerialization.h"
#include "source/server/AuthoritativeMatchValidation.h"
#undef private
// MSVC encodes member access in decorated names. Keep this class's production
// declaration intact; changing its private methods to public breaks linkage.
#include "source/server/CanonicalMatchRuntime.h"
#define private public
#include "source/server/FrozenGameplayConfig.h"
#include "source/server/NetworkMatchResultRetention.h"
#include "source/network/CompatibilityManifest.h"
#include "source/network/StateReplicationProtocol.h"
#include "source/network/SessionLifecycle.h"
#undef private
#include "tests/TestHarness.h"
#include "tests/AppearanceFixtures.h"
#include "tests/CanonicalMotionTrace.h"
#include "source/Player.h"
#include "source/Game.h"
#include "source/Round.h"
#include "tests/HostDiagnosticFixture.h"

namespace {
std::atomic<std::int64_t> allocationFailureCountdown{-1};

bool failThisAllocation() noexcept {
    auto remaining = allocationFailureCountdown.load(std::memory_order_relaxed);
    while (remaining >= 0) {
        if (allocationFailureCountdown.compare_exchange_weak(
                remaining, remaining - 1, std::memory_order_relaxed))
            return remaining == 0;
    }
    return false;
}
}

void *operator new(std::size_t size) {
    if (failThisAllocation()) throw std::bad_alloc();
    if (void *memory = std::malloc(size == 0 ? 1 : size)) return memory;
    throw std::bad_alloc();
}

void *operator new[](std::size_t size) { return ::operator new(size); }
[[gnu::noinline]] void releaseTestMemory(void *memory) noexcept { std::free(memory); }
void operator delete(void *memory) noexcept { releaseTestMemory(memory); }
void operator delete[](void *memory) noexcept { releaseTestMemory(memory); }
void operator delete(void *memory, std::size_t) noexcept { releaseTestMemory(memory); }
void operator delete[](void *memory, std::size_t) noexcept { releaseTestMemory(memory); }

namespace {
using namespace Duel6::Server::Authoritative;
namespace R = Duel6::Network::Replication;

// Explicit instantiation permits forming these private member pointers without
// rewriting the class declaration or changing the production library's ABI.
template<typename Tag, typename Tag::Type Member>
struct CanonicalRuntimeMemberAccess {
    friend typename Tag::Type canonicalRuntimeMember(Tag) { return Member; }
};

struct CanonicalDependenciesMember {
    using Type = MatchRuntimeDependencies (CanonicalMatchRuntime::*)();
    friend Type canonicalRuntimeMember(CanonicalDependenciesMember);
};

struct CanonicalPlayersMember {
    using Type = std::map<Identity, Duel6::Player *> CanonicalMatchRuntime::*;
    friend Type canonicalRuntimeMember(CanonicalPlayersMember);
};

template struct CanonicalRuntimeMemberAccess<CanonicalDependenciesMember, &CanonicalMatchRuntime::dependencies>;
template struct CanonicalRuntimeMemberAccess<CanonicalPlayersMember, &CanonicalMatchRuntime::canonicalPlayersById>;
struct CanonicalGameMember {
    using Type = std::unique_ptr<Duel6::Game> CanonicalMatchRuntime::*;
    friend Type canonicalRuntimeMember(CanonicalGameMember);
};
template struct CanonicalRuntimeMemberAccess<CanonicalGameMember, &CanonicalMatchRuntime::game>;

struct MatchOutcomeMember {
    using Type = void (AuthoritativeMatch::*)(std::vector<Identity>, Team, bool);
    friend Type canonicalRuntimeMember(MatchOutcomeMember);
};
template struct CanonicalRuntimeMemberAccess<MatchOutcomeMember, &AuthoritativeMatch::establishRoundOutcome>;

void establishTestOutcome(AuthoritativeMatch &match, std::vector<Identity> winners, Team team, bool noWinner) {
    (match.*canonicalRuntimeMember(MatchOutcomeMember{}))(std::move(winners), team, noWinner);
}

class ScopedAllocationFailure final {
public:
    explicit ScopedAllocationFailure(std::int64_t offset) noexcept {
        allocationFailureCountdown.store(offset, std::memory_order_relaxed);
    }
    ~ScopedAllocationFailure() {
        allocationFailureCountdown.store(-1, std::memory_order_relaxed);
    }
    ScopedAllocationFailure(const ScopedAllocationFailure &) = delete;
    ScopedAllocationFailure &operator=(const ScopedAllocationFailure &) = delete;
};

struct NoncopyablePreflight {
    std::unique_ptr<int> value = std::make_unique<int>(1);
    int *calls = nullptr;
    LobbyCommitOutcome outcome = LobbyCommitOutcome::Committed;

    explicit NoncopyablePreflight(int &calls,
            LobbyCommitOutcome result = LobbyCommitOutcome::Committed)
            : calls(&calls), outcome(result) {}
    NoncopyablePreflight(const NoncopyablePreflight &) = delete;
    NoncopyablePreflight &operator=(const NoncopyablePreflight &) = delete;
    NoncopyablePreflight(NoncopyablePreflight &&) noexcept = default;
    NoncopyablePreflight &operator=(NoncopyablePreflight &&) noexcept = default;
    LobbyCommitOutcome operator()() {
        ++*calls;
        return outcome;
    }
};

struct ThrowingCopyPreflight {
    ThrowingCopyPreflight() = default;
    ThrowingCopyPreflight(const ThrowingCopyPreflight &) { throw std::bad_alloc(); }
    LobbyCommitOutcome operator()() const {
        const ThrowingCopyPreflight copy(*this);
        (void) copy;
        return LobbyCommitOutcome::Committed;
    }
};

template<typename T>
class SameAddressOwner final {
public:
    ~SameAddressOwner() {
        if (instance) instance->~T();
    }

    template<typename... Arguments>
    T *construct(Arguments &&...arguments) {
        D6R_REQUIRE(instance == nullptr);
        instance = ::new (static_cast<void *>(storage)) T(
                std::forward<Arguments>(arguments)...);
        return instance;
    }

    template<typename... Arguments>
    T *replace(Arguments &&...arguments) {
        D6R_REQUIRE(instance != nullptr);
        instance->~T();
        instance = nullptr;
        return construct(std::forward<Arguments>(arguments)...);
    }

private:
    alignas(T) std::byte storage[sizeof(T)];
    T *instance = nullptr;
};

std::vector<PlayerDefinition> roster(std::size_t count = 4) {
    std::vector<PlayerDefinition> result;
    for (std::size_t i = 0; i < count; ++i)
        result.push_back({i + 1, i + 101, "Player " + std::to_string(i + 1), static_cast<std::uint8_t>(i), Duel6::Test::appearance(i)});
    return result;
}

Duel6::Network::GameplayManifest manifest(std::vector<std::string> levels = {"levels/a.json", "levels/b.json", "levels/c.json"}) {
    Duel6::Network::GameplayManifest result = {{"data/blocks.json", {}}, {"data/config.script", {}}};
    for (auto &level: levels) result.push_back({level, {}});
    std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) { return a.logicalPath < b.logicalPath; });
    return result;
}

MatchConfig config() {
    MatchConfig value;
    value.seed = UINT64_C(0x123456789abcdef0);
    value.hostParticipantId = 1;
    value.levelPlan = LevelPlan::Fixed;
    value.fixedLevel = "levels/a.json";
    value.playableLevels = {"levels/a.json", "levels/b.json", "levels/c.json"};
    value.enabledWeapons = {"pistol", "bazooka"};
    value.roundLimit = 1;
    return value;
}

#ifdef _WIN32
class ScopedDirectoryCleanup {
public:
    explicit ScopedDirectoryCleanup(const std::filesystem::path &directory) noexcept : directory(directory) {}
    ~ScopedDirectoryCleanup() {
        if (owned) {
            std::error_code ignored;
            std::filesystem::remove_all(directory, ignored);
        }
    }

    ScopedDirectoryCleanup(const ScopedDirectoryCleanup &) = delete;
    ScopedDirectoryCleanup &operator=(const ScopedDirectoryCleanup &) = delete;

    void release() noexcept { owned = false; }

private:
    const std::filesystem::path &directory;
    bool owned = true;
};
#endif

class ProductionCanonicalResourceRoot {
public:
    ProductionCanonicalResourceRoot() {
#ifdef _WIN32
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto temporary = std::filesystem::temp_directory_path();
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            const auto candidate = temporary / ("duel6r-authoritative-match-"
                    + std::to_string(stamp) + "-" + std::to_string(attempt));
            std::error_code error;
            if (std::filesystem::create_directory(candidate, error)) {
                ScopedDirectoryCleanup pending(candidate);
                root = std::filesystem::absolute(candidate);
                const auto source = std::filesystem::current_path();
                const auto options = std::filesystem::copy_options::recursive
                        | std::filesystem::copy_options::overwrite_existing;
                std::filesystem::copy(source / "data", root / "data", options);
                std::filesystem::copy(source / "levels", root / "levels", options);
                pending.release();
                return;
            }
            if (error) throw std::filesystem::filesystem_error("Cannot create canonical resource fixture", candidate, error);
        }
        throw std::runtime_error("Cannot create unique canonical resource fixture");
#endif
    }

    ~ProductionCanonicalResourceRoot() { cleanup(); }

    ProductionCanonicalResourceRoot(const ProductionCanonicalResourceRoot &) = delete;
    ProductionCanonicalResourceRoot &operator=(const ProductionCanonicalResourceRoot &) = delete;

    std::string path() const {
#ifdef _WIN32
        return root.string();
#else
        return ".";
#endif
    }

private:
    void cleanup() noexcept {
#ifdef _WIN32
        if (!root.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(root, ignored);
            root.clear();
        }
#endif
    }

    std::filesystem::path root;
};

struct ProductionCanonicalFixture {
    ProductionCanonicalResourceRoot resources;
    MatchConfig requested;
    std::vector<PlayerDefinition> players = roster(2);
    Duel6::Network::ManifestBuildResult content;
    std::shared_ptr<CanonicalMatchRuntime> runtime;
    AuthoritativeHostedMatchController controller;
    std::vector<std::vector<std::uint8_t>> payloads;
    std::uint64_t sequence = 1;
    std::vector<std::uint32_t> previousInputs;
    std::uint8_t observedRound = 0;

    explicit ProductionCanonicalFixture(std::uint8_t rounds, std::size_t playerCount = 2, bool quickLiquid = false,
            const std::string &resourceRoot = {}, Duel6::RandomSource *random = nullptr)
            : requested(canonicalConfig(rounds, resourceRoot.empty() ? resources.path() : resourceRoot, quickLiquid)),
              players(roster(playerCount)),
               content(Duel6::Network::CompatibilityManifestBuilder(resourceRoot.empty() ? resources.path() : resourceRoot, {}).build()),
               runtime(std::make_shared<CanonicalMatchRuntime>(requested, players, content.manifest, content.content)),
               controller(1, runtimeDependencies(runtime, random)),
              previousInputs(players.size(), std::numeric_limits<std::uint32_t>::max()) {
        D6R_REQUIRE(content.valid());
        std::vector<R::ParticipantState> participants;
        for (const auto &player: players)
            participants.push_back({player.participantId, player.participantId == 1,
                    R::ConnectionState::Connected, true, {player.playerId}});
        D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
        D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
            payloads.push_back(std::move(payload));
            return Duel6::Network::SendResult::Accepted;
        }));
        D6R_REQUIRE(controller.markServiceReady());
        D6R_REQUIRE(controller.setParticipantReady(1, true));
        D6R_REQUIRE(controller.setParticipantReady(2, true));
        D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
    }

    static MatchRuntimeDependencies runtimeDependencies(const std::shared_ptr<CanonicalMatchRuntime> &runtime,
                                                        Duel6::RandomSource *random) {
        auto dependencies = (runtime.get()->*canonicalRuntimeMember(CanonicalDependenciesMember{}))();
        if (random) {
            const auto start = dependencies.worldStartWithRandom;
            const auto tick = dependencies.worldTickWithRandom;
            const auto end = dependencies.worldEndWithRandom;
            dependencies.worldStartWithRandom = [start, random](auto &decision, auto &) {
                Duel6::Math::RandomScope scope(*random);
                return start(decision, *random);
            };
            dependencies.worldTickWithRandom = [tick, random](auto time, auto simulate, auto &) {
                Duel6::Math::RandomScope scope(*random);
                return tick(time, simulate, *random);
            };
            dependencies.worldEndWithRandom = [end, random](auto &) { end(*random); };
        }
        return dependencies;
    }

    static MatchConfig canonicalConfig(std::uint8_t rounds, const std::string &resourceRoot, bool quickLiquid = false) {
        const auto built = Duel6::Network::CompatibilityManifestBuilder(resourceRoot, {}).build();
        D6R_REQUIRE(built.valid() && built.content);
        const auto source = built.content->find("data/config.script");
        D6R_REQUIRE(source != built.content->end());
        FrozenGameplayConfig gameplay;
        D6R_REQUIRE(parseFrozenGameplayConfig(std::string_view(
                reinterpret_cast<const char *>(source->second.data()), source->second.size()), gameplay));
        MatchConfig value;
        value.seed = 424242;
        value.hostParticipantId = 1;
        value.levelPlan = LevelPlan::Fixed;
        value.fixedLevel = "levels/duel_01.json";
        for (const auto &entry: built.manifest)
            if (entry.logicalPath.compare(0, 7, "levels/") == 0
                && entry.logicalPath.size() > 5
                && entry.logicalPath.compare(entry.logicalPath.size() - 5, 5, ".json") == 0)
                value.playableLevels.push_back(entry.logicalPath);
        value.enabledWeapons = std::move(gameplay.enabledWeapons);
        value.startingAmmoMinimum = 30;
        value.startingAmmoMaximum = 30;
        value.fixedStartingWeapon = "pistol";
        value.compactSpawnLayout = true;
        value.roundLimit = rounds;
        value.quickLiquid = quickLiquid;
        return value;
    }

    bool driveOneTick() {
        AuthoritativeMatch *match = controller.match();
        D6R_REQUIRE(match != nullptr);
        if (match->phase() == MatchPhase::ActiveRound && match->currentTick() % 5u == 0) {
            if (observedRound != match->roundDecision().roundNumber) {
                observedRound = match->roundDecision().roundNumber;
                std::fill(previousInputs.begin(), previousInputs.end(), std::numeric_limits<std::uint32_t>::max());
            }
            const CanonicalWorldSnapshot *world = match->canonicalWorldSnapshot();
            D6R_REQUIRE(world != nullptr);
            const auto shooter = std::find_if(world->players.begin(), world->players.end(),
                    [](const auto &player) { return player.playerId == 102; });
            const auto target = std::find_if(world->players.begin(), world->players.end(),
                    [](const auto &player) { return player.playerId != 102 && player.alive; });
            if (shooter != world->players.end() && target != world->players.end() && shooter->alive && target->alive) {
                const std::int64_t horizontal = std::llabs(target->positionX - shooter->positionX);
                std::uint32_t input = 0;
                if (match->currentTick() < 5u || horizontal > 3 * 65536)
                    input = target->positionX < shooter->positionX ? MoveLeft : MoveRight;
                if (horizontal < 4 * 65536 && (match->currentTick() / 30u + 1u) % 2u == 0) input |= Shoot;
                if (input != previousInputs[1]) {
                    previousInputs[1] = input;
                    D6R_REQUIRE_EQ(ActionResult::Accepted, match->submit({match->currentTick(), sequence++, 2, 102,
                            ActionKind::PlayerInput, 0, input, 0}));
                }
            }
        }
        D6R_REQUIRE(controller.advanceOneTick());
        return controller.observeMatchOutcome();
    }

    bool driveToRound(std::uint8_t roundNumber) {
        for (std::size_t tick = 0; tick < 20000; ++tick) {
            if (controller.match() && controller.match()->phase() == MatchPhase::ActiveRound
                && controller.match()->roundDecision().roundNumber == roundNumber) return true;
            if (!driveOneTick()) return false;
        }
        return false;
    }

    bool driveToRoundScore(std::uint8_t roundNumber) {
        for (std::size_t tick = 0; tick < 20000; ++tick) {
            const AuthoritativeMatch *match = controller.match();
            if (match && match->phase() == MatchPhase::ActiveRound
                && match->roundDecision().roundNumber == roundNumber) {
                const CanonicalWorldSnapshot *world = match->canonicalWorldSnapshot();
                D6R_REQUIRE(world != nullptr);
                if (std::any_of(world->players.begin(), world->players.end(), [](const auto &player) {
                        return player.statistics.totalPoints() != 0;
                    })) return true;
            }
            if (!driveOneTick()) return false;
        }
        return false;
    }

    bool driveToTerminal() {
        for (std::size_t tick = 0; tick < 60000 && controller.match(); ++tick)
            if (!driveOneTick()) return false;
        if (controller.stage() == HostedMatchStage::FinalSummary)
            D6R_REQUIRE(controller.returnToLobby(1));
        return controller.match() == nullptr && controller.stage() == HostedMatchStage::Lobby;
    }

    bool finishSoloRounds() {
        for (std::size_t tick = 0; tick < 60000 && controller.match(); ++tick) {
            if (controller.match()->phase() == MatchPhase::ActiveRound) {
                const auto &live = runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{});
                for (const auto &[id, player]: live)
                    if (player->isAlive() && !player->isInvulnerable()) player->hit(1000);
            }
            if (!driveOneTick()) return false;
        }
        if (controller.stage() == HostedMatchStage::FinalSummary) D6R_REQUIRE(controller.returnToLobby(1));
        return controller.stage() == HostedMatchStage::Lobby && !controller.match();
    }
};

const PlayerResultRow &resultPlayer(const SessionResult &result, Identity playerId) {
    const auto found = std::find_if(result.players.begin(), result.players.end(),
            [playerId](const auto &row) { return row.playerId == playerId; });
    D6R_REQUIRE(found != result.players.end());
    return *found;
}

const R::ScoreRowState &scorePlayer(const R::CanonicalState &state, Identity playerId) {
    const auto found = std::find_if(state.score.players.begin(), state.score.players.end(),
            [playerId](const auto &row) { return row.playerId == playerId; });
    D6R_REQUIRE(found != state.score.players.end());
    return *found;
}

void requireCumulativeScoreMatchesResult(const R::CanonicalState &state, const SessionResult &result) {
    D6R_REQUIRE_EQ(*serializeSessionResult(result), state.result.serialized);
    for (const auto &row: result.players) {
        const auto &score = scorePlayer(state, row.playerId);
        D6R_REQUIRE_EQ(row.statistics.totalPoints(), score.cumulativePoints);
        D6R_REQUIRE_EQ(row.statistics.shots, score.shots);
        D6R_REQUIRE_EQ(row.statistics.hits, score.hits);
        D6R_REQUIRE_EQ(row.statistics.kills, score.kills);
        D6R_REQUIRE_EQ(row.statistics.deaths, score.deaths);
        D6R_REQUIRE_EQ(row.statistics.assists, score.assists);
        D6R_REQUIRE_EQ(row.statistics.wins, score.wins);
        D6R_REQUIRE_EQ(row.statistics.penalties, score.penalties);
        D6R_REQUIRE_EQ(row.statistics.survivalTicks, score.survivalTicks);
        D6R_REQUIRE_EQ(row.statistics.damage, score.damage);
        D6R_REQUIRE_EQ(row.statistics.assistedDamage, score.assistedDamage);
    }
}

AuthoritativeAction action(const AuthoritativeMatch &match, std::uint64_t sequence, Identity participant,
                           Identity player, ActionKind kind, Identity target = 0, std::int32_t amount = 0,
                           std::uint32_t input = 0) {
    return {match.currentTick(), sequence, participant, player, kind, target, input, amount};
}

void eliminate(AuthoritativeMatch &match, std::uint64_t &sequence, const PlayerDefinition &source,
               const PlayerDefinition &target, int hits = 1) {
    for (int hit = 0; hit < hits; ++hit)
        D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit(action(match, sequence++, source.participantId,
                source.playerId, ActionKind::ShotDamage, target.playerId, MaximumLife)));
}

void finishDelay(AuthoritativeMatch &match) {
    for (std::uint32_t i = 0; i < RoundEndTotalTicks; ++i) match.advanceOneTick();
}

void completeSoloRounds(AuthoritativeMatch &match, std::uint64_t &sequence) {
    D6R_REQUIRE_EQ(OutcomeCode::None, match.outcome().code);
    for (unsigned round = 0; round < 99 && match.outcome().code == OutcomeCode::None; ++round) {
        if (match.phase() == MatchPhase::ActiveRound) {
            for (const auto &player: match.rosterDefinitions())
                if (match.canAcceptPlayerInput(player.participantId, player.playerId))
                    D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit(action(match, sequence++,
                        player.participantId, player.playerId, ActionKind::EnvironmentalDamage, player.playerId, MaximumLife)));
            D6R_REQUIRE(match.currentRoundResult().noWinner);
        }
        finishDelay(match);
    }
    D6R_REQUIRE_EQ(OutcomeCode::Completed, match.outcome().code);
}

std::vector<R::CanonicalState> deliveredStates(const std::vector<std::vector<std::uint8_t>> &payloads) {
    R::ReplicatedState client;
    std::vector<R::CanonicalState> result;
    for (const auto &payload: payloads) {
        const auto frame = R::deserializeReplicationFrame(payload);
        D6R_REQUIRE(frame.has_value());
        R::ApplyResult applied = R::ApplyResult::Invalid;
        if (frame->snapshot) applied = client.apply(*frame->snapshot);
        else if (frame->update) applied = client.apply(*frame->update);
        else continue;
        D6R_REQUIRE(applied == R::ApplyResult::Applied);
        D6R_REQUIRE(client.state() != nullptr);
        result.push_back(*client.state());
    }
    return result;
}

const R::CanonicalState *lastPhase(const std::vector<R::CanonicalState> &states, R::Phase phase) {
    const auto found = std::find_if(states.rbegin(), states.rend(), [phase](const auto &state) {
        return state.phase == phase;
    });
    return found == states.rend() ? nullptr : &*found;
}

void verifyProductionCanonicalSoloRemovalRetainsScore(std::uint8_t completedRounds) {
    ProductionCanonicalFixture fixture(3, 3);
    const std::uint8_t activeRound = static_cast<std::uint8_t>(completedRounds + 1);
    D6R_REQUIRE(fixture.driveToRound(activeRound));
    AuthoritativeMatch *match = fixture.controller.match();
    D6R_REQUIRE(match != nullptr);
    auto completedStatistics = match->playerStatistics();

    D6R_REQUIRE(fixture.driveToRoundScore(activeRound));
    match = fixture.controller.match();
    D6R_REQUIRE(match != nullptr && match->phase() == MatchPhase::ActiveRound);
    const CanonicalWorldSnapshot *scoredWorld = match->canonicalWorldSnapshot();
    D6R_REQUIRE(scoredWorld != nullptr);
    D6R_REQUIRE(std::any_of(scoredWorld->players.begin(), scoredWorld->players.end(), [](const auto &player) {
        return player.statistics.totalPoints() != 0;
    }));

    D6R_REQUIRE_EQ(ActionResult::Accepted, match->submitHostControl(1, ActionKind::RemovePlayer, 102));
    D6R_REQUIRE_EQ(ActionResult::Accepted, match->submitHostControl(1, ActionKind::RemovePlayer, 103));
    D6R_REQUIRE(fixture.controller.observeMatchOutcome());
    D6R_REQUIRE_EQ(OutcomeCode::None, match->outcome().code);
    D6R_REQUIRE(!fixture.controller.currentSessionResult());
    D6R_REQUIRE(match->playerStatistics().at(102).shots >= completedStatistics.at(102).shots);
    D6R_REQUIRE(fixture.finishSoloRounds());
    D6R_REQUIRE(fixture.controller.currentSessionResult().has_value());
    const SessionResult &result = *fixture.controller.currentSessionResult();
    D6R_REQUIRE(result.state == ResultState::Completed && result.finalNoWinner);
    D6R_REQUIRE_EQ(std::uint8_t(3), result.completedRounds);
    D6R_REQUIRE_EQ(std::size_t(3), result.rounds.size());
    for (const auto &row: result.players) {
        D6R_REQUIRE_EQ(std::size_t(3), row.rounds.size());
        D6R_REQUIRE(row.statistics.shots >= completedStatistics.at(row.playerId).shots);
        D6R_REQUIRE(row.statistics.wins >= completedStatistics.at(row.playerId).wins);
    }

    const auto states = deliveredStates(fixture.payloads);
    const auto *following = lastPhase(states, R::Phase::Lobby);
    D6R_REQUIRE(following != nullptr && following->result.available);
    D6R_REQUIRE_EQ(std::string("Completed"), following->result.state);
    requireCumulativeScoreMatchesResult(*following, result);
    D6R_REQUIRE(following->round && following->round->roundNumber == 3);
    D6R_REQUIRE(following->round->rosterOrder == result.rounds.back().rosterOrder);
}

std::string followingLobbyMembershipEvidence(bool interrupted) {
    auto requested = config();
    if (interrupted) requested.roundLimit = 3;
    auto players = roster(2);
    auto participants = std::vector<R::ParticipantState>{
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    AuthoritativeHostedMatchController controller(1);
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> payloads;
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        payloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.restoreReplication(2, [](auto) { return Duel6::Network::SendResult::Accepted; }));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    eliminate(*controller.match(), sequence, players[0], players[1]);
    finishDelay(*controller.match());
    if (interrupted) {
        D6R_REQUIRE_EQ(ActionResult::Accepted, controller.match()->submit(action(
                *controller.match(), sequence++, 1, 0, ActionKind::RemovePlayer, 102)));
        completeSoloRounds(*controller.match(), sequence);
    }
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE(controller.returnToLobby(1));

    const Identity reconnecting = interrupted ? 1 : 2;
    controller.disconnectReplication(reconnecting);
    D6R_REQUIRE(controller.updateReplicationConnection(reconnecting, R::ConnectionState::Reconnecting));
    const bool reconnectKeptFalse = !controller.participantReady(reconnecting);
    D6R_REQUIRE(controller.restoreReplication(reconnecting, [&](auto payload) {
        if (reconnecting == 1) payloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.updateReplicationConnection(reconnecting, R::ConnectionState::Connected));
    const bool connectionKeptFalse = !controller.participantReady(reconnecting);

    participants[0].ready = false;
    participants[1].ready = false;
    if (interrupted) { participants.pop_back(); players.pop_back(); }
    participants.push_back({3, false, R::ConnectionState::Connected, false, {103}});
    players.push_back({3, 103, "Player 3", static_cast<std::uint8_t>(players.size())});
    D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> admittedPayloads;
    D6R_REQUIRE(controller.restoreReplication(3, [&](auto payload) {
        admittedPayloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    const auto admittedStates = deliveredStates(admittedPayloads);
    D6R_REQUIRE(!admittedStates.empty());
    const auto &retained = admittedStates.back();
    const bool readinessFalse = std::all_of(retained.participants.begin(), retained.participants.end(),
            [](const auto &participant) { return !participant.ready; })
            && !controller.participantReady(1) && !controller.participantReady(2)
            && !controller.participantReady(3);
    const bool noAutoStart = controller.stage() == HostedMatchStage::Lobby && controller.match() == nullptr;
    const bool resultRetained = retained.result.available
            && retained.result.state == "Completed";
    std::vector<Identity> scoreRows;
    for (const auto &row: retained.score.players) scoreRows.push_back(row.playerId);
    const bool newcomerExcluded = scoreRows == std::vector<Identity>({101, 102})
            && retained.score.ranking == std::vector<R::Identity>({101, 102});

    for (const auto &participant: participants)
        D6R_REQUIRE(controller.setParticipantReady(participant.participantId, true));
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    const auto freshStates = deliveredStates(payloads);
    const auto *fresh = lastPhase(freshStates, R::Phase::ActiveRound);
    const bool explicitStartReset = fresh && !fresh->result.available && fresh->result.serialized.empty()
            && fresh->matchId != retained.matchId;

    return "reconnect-false=" + std::string(reconnectKeptFalse ? "true" : "false")
            + ";connection-false=" + (connectionKeptFalse ? "true" : "false")
            + ";readiness-false=" + (readinessFalse ? "true" : "false")
            + ";no-autostart=" + (noAutoStart ? "true" : "false")
            + ";result-retained=" + (resultRetained ? "true" : "false")
            + ";newcomer-excluded=" + (newcomerExcluded ? "true" : "false")
            + ";explicit-reset=" + (explicitStartReset ? "true" : "false");
}

std::string followingLobbySettingsEvidence(bool interrupted) {
    auto requested = config();
    if (interrupted) requested.roundLimit = 3;
    auto players = roster(2);
    std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    AuthoritativeHostedMatchController controller(1);
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> payloads;
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        payloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    eliminate(*controller.match(), sequence, players[0], players[1]);
    finishDelay(*controller.match());
    if (interrupted) {
        D6R_REQUIRE_EQ(ActionResult::Accepted, controller.match()->submit(action(
                *controller.match(), sequence++, 1, 0, ActionKind::RemovePlayer, 102)));
        completeSoloRounds(*controller.match(), sequence);
    }
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE(controller.returnToLobby(1));

    if (interrupted) { participants.pop_back(); players.pop_back(); }

    const auto outcomeStates = deliveredStates(payloads);
    const auto *prior = lastPhase(outcomeStates, R::Phase::Lobby);
    D6R_REQUIRE(prior != nullptr && prior->result.available);
    const std::string priorSerialized = prior->result.serialized;
    const std::string priorState = prior->result.state;
    const auto priorRanking = prior->score.ranking;
    const auto priorWinner = prior->score.winner;
    const auto priorRound = prior->round;

    bool everyUpdatePublished = true;
    bool everySettingReplicated = true;
    bool resultAlwaysRetained = true;
    const std::vector<std::pair<Mode, std::uint8_t>> changes = {
            {Mode::TeamDeathmatch, 2},
            {Mode::TeamDeathmatch, 3},
            {Mode::Deathmatch, 0}};
    for (const auto &[mode, teamCount]: changes) {
        requested.mode = mode;
        requested.teamCount = teamCount;
        requested.friendlyFire = false;
        const std::size_t payloadCount = payloads.size();
        const bool published = controller.updateReplicationLobby(participants, players, requested);
        everyUpdatePublished = everyUpdatePublished && published && payloads.size() > payloadCount;
        if (!published || payloads.size() == payloadCount) {
            everySettingReplicated = false;
            resultAlwaysRetained = false;
            continue;
        }
        const auto states = deliveredStates(payloads);
        const auto &updated = states.back();
        everySettingReplicated = everySettingReplicated
                && updated.phase == R::Phase::Lobby
                && updated.settings.mode == modeName(mode)
                && updated.settings.teamCount == teamCount;
        const bool sameRound = updated.round.has_value() == priorRound.has_value()
                && (!priorRound || (updated.round->roundId == priorRound->roundId
                        && updated.round->rosterOrder == priorRound->rosterOrder
                        && updated.round->outcome.winnerPlayerIds == priorRound->outcome.winnerPlayerIds
                        && updated.round->outcome.winningTeam == priorRound->outcome.winningTeam
                        && updated.round->outcome.noWinner == priorRound->outcome.noWinner));
        resultAlwaysRetained = resultAlwaysRetained
                && updated.result.available
                && updated.result.state == priorState
                && updated.result.serialized == priorSerialized
                && updated.score.ranking == priorRanking
                && updated.score.winner.winnerPlayerIds == priorWinner.winnerPlayerIds
                && updated.score.winner.winningTeam == priorWinner.winningTeam
                && updated.score.winner.noWinner == priorWinner.noWinner
                && sameRound;
    }

    const auto beforeStartStates = deliveredStates(payloads);
    const bool retainedUntilStart = !beforeStartStates.empty() && beforeStartStates.back().result.available
            && beforeStartStates.back().result.serialized == priorSerialized;
    D6R_REQUIRE(controller.setParticipantReady(1, true));
    if (!interrupted) D6R_REQUIRE(controller.setParticipantReady(2, true));
    const bool started = controller.start(requested, players, manifest()).code == OutcomeCode::None;
    const auto afterStartStates = deliveredStates(payloads);
    const auto *nextMatch = lastPhase(afterStartStates, R::Phase::ActiveRound);
    const bool onlyStartClears = retainedUntilStart && started && nextMatch
            && !nextMatch->result.available && nextMatch->result.serialized.empty()
            && nextMatch->matchId != prior->matchId;

    return "published=" + std::string(everyUpdatePublished ? "true" : "false")
            + ";settings=" + (everySettingReplicated ? "true" : "false")
            + ";retained=" + (resultAlwaysRetained ? "true" : "false")
            + ";start-only-clear=" + (onlyStartClears ? "true" : "false");
}

D6R_TEST_CASE("NET-SOLO all modes stay playable alone and complete no-winner rounds normally") {
    for (const auto mode: {Mode::Deathmatch, Mode::Predator, Mode::TeamDeathmatch}) {
        auto requested = config(); requested.mode = mode; requested.roundLimit = 2;
        requested.teamCount = mode == Mode::TeamDeathmatch ? 4 : 0;
        AuthoritativeMatch match;
        D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, roster(1), manifest()).code);
        for (int tick = 0; tick < 20; ++tick) D6R_REQUIRE(match.advanceOneTick());
        D6R_REQUIRE_EQ(MatchPhase::ActiveRound, match.phase());
        D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit({match.currentTick(), 1, 1, 101,
            ActionKind::EnvironmentalDamage, 101, 0, MaximumLife}));
        D6R_REQUIRE(match.currentRoundResult().noWinner);
        D6R_REQUIRE(match.currentRoundResult().winnerPlayerIds.empty());
        D6R_REQUIRE(match.admissionOpen());
        for (std::uint32_t tick = 0; tick < RoundEndTotalTicks; ++tick) D6R_REQUIRE(match.advanceOneTick());
        D6R_REQUIRE_EQ(MatchPhase::ActiveRound, match.phase());
        D6R_REQUIRE_EQ(std::uint8_t(2), match.roundDecision().roundNumber);
        D6R_REQUIRE_EQ(std::uint64_t(0), match.playerStatistics().at(101).wins);
    }
}

D6R_TEST_CASE("NET-ADM later admission waits and long-match results retain actual participation") {
    auto requested = config(); requested.roundLimit = 99;
    AuthoritativeMatch match;
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, roster(1), manifest()).code);
    for (int round = 1; round <= 97; ++round) {
        establishTestOutcome(match, {}, Team::None, true);
        for (std::uint32_t tick = 0; tick < RoundEndTotalTicks; ++tick) D6R_REQUIRE(match.advanceOneTick());
    }
    D6R_REQUIRE_EQ(std::uint8_t(98), match.roundDecision().roundNumber);
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.appendPlayers(1, {roster(2)[1]}));
    D6R_REQUIRE(!match.canAcceptPlayerInput(2, 102));
    D6R_REQUIRE_EQ(std::uint64_t(0), match.playerStatistics().at(102).roundsPlayed);
    establishTestOutcome(match, {}, Team::None, true);
    for (std::uint32_t tick = 0; tick < RoundEndTotalTicks; ++tick) D6R_REQUIRE(match.advanceOneTick());
    D6R_REQUIRE(match.canAcceptPlayerInput(2, 102));
    D6R_REQUIRE_EQ(std::uint64_t(1), match.playerStatistics().at(102).roundsPlayed);
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.appendPlayers(1, {roster(3)[2]}));
    D6R_REQUIRE(!match.canAcceptPlayerInput(3, 103));
    establishTestOutcome(match, {}, Team::None, true);
    D6R_REQUIRE(!match.admissionOpen());
    for (std::uint32_t tick = 0; tick < RoundEndTotalTicks; ++tick) D6R_REQUIRE(match.advanceOneTick());
    const auto &result = *match.publishedResult();
    D6R_REQUIRE_EQ(std::size_t(2), result.players.size());
    const auto arrival = std::find_if(result.players.begin(), result.players.end(), [](const auto &row) { return row.playerId == 102; });
    D6R_REQUIRE(arrival != result.players.end());
    D6R_REQUIRE_EQ(std::uint64_t(1), arrival->statistics.roundsPlayed);
    D6R_REQUIRE_EQ(std::size_t(99), arrival->rounds.size());
    for (std::size_t round = 0; round < 98; ++round) D6R_REQUIRE_EQ(std::uint64_t(0), arrival->rounds[round].roundsPlayed);
    D6R_REQUIRE(serializeSessionResult(result).has_value());
}

D6R_TEST_CASE("NET-SOLO removals restore solo but death membership and established outcomes remain") {
    auto requested = config(); requested.roundLimit = 2;
    AuthoritativeMatch match;
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, roster(3), manifest()).code);
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.removePlayersBatch(1, {102, 103}));
    D6R_REQUIRE_EQ(MatchPhase::ActiveRound, match.phase());
    D6R_REQUIRE_EQ(OutcomeCode::None, match.outcome().code);
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.appendPlayers(1, {{4, 104, "Arrival", 3}}));
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit({match.currentTick(), 1, 4, 104,
        ActionKind::EnvironmentalDamage, 104, 0, MaximumLife}));
    D6R_REQUIRE_EQ(std::vector<Identity>({101}), match.currentRoundResult().winnerPlayerIds);
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.removePlayersBatch(1, {104}));
    D6R_REQUIRE_EQ(std::vector<Identity>({101}), match.currentRoundResult().winnerPlayerIds);
}

D6R_TEST_CASE("NET-SOLO production canonical modes do not award automatic solo victories") {
    for (const auto mode: {Mode::Deathmatch, Mode::Predator, Mode::TeamDeathmatch}) {
        ProductionCanonicalResourceRoot resources;
        auto requested = ProductionCanonicalFixture::canonicalConfig(2, resources.path(), true);
        requested.mode = mode; requested.teamCount = mode == Mode::TeamDeathmatch ? 4 : 0;
        auto players = roster(1);
        const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
        D6R_REQUIRE(content.valid());
        AuthoritativeMatch match(CanonicalMatchRuntime::createDependencies(requested, players, content));
        D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, players, content.manifest).code);
        for (int tick = 0; tick < 20; ++tick) D6R_REQUIRE(match.advanceOneTick());
        D6R_REQUIRE_EQ(MatchPhase::ActiveRound, match.phase());
        D6R_REQUIRE_EQ(std::uint64_t(0), match.playerStatistics().at(101).wins);
        establishTestOutcome(match, {}, Team::None, true);
        D6R_REQUIRE_EQ(ActionResult::Accepted, match.appendPlayers(1, {roster(2)[1]}));
        D6R_REQUIRE(match.canonicalWorldSnapshot()->players.back().waiting);
        D6R_REQUIRE(!match.canAcceptPlayerInput(2, 102));
        for (std::uint32_t tick = 0; tick < RoundEndTotalTicks; ++tick) D6R_REQUIRE(match.advanceOneTick());
        D6R_REQUIRE(!match.canonicalWorldSnapshot()->players.back().waiting);
        D6R_REQUIRE_EQ(std::uint64_t(1), match.playerStatistics().at(102).roundsPlayed);
    }
}

D6R_TEST_CASE("NET-ADM production waiting snapshots input reservation cancellation and final ownership") {
    ProductionCanonicalResourceRoot resources;
    auto requested = ProductionCanonicalFixture::canonicalConfig(3, resources.path());
    auto players = roster(1);
    const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
    D6R_REQUIRE(content.valid());
    AuthoritativeHostedMatchController controller(1, CanonicalMatchRuntime::createDependencies(requested, players, content));
    std::vector<R::ParticipantState> participants{{1, true, R::ConnectionState::Connected, true, {101}}};
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
    auto *match = controller.match();
    establishTestOutcome(*match, {}, Team::None, true);
    players.push_back(roster(2)[1]);
    participants.push_back({2, false, R::ConnectionState::Connected, false, {102}});
    D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
    auto snapshot = controller.currentSnapshot();
    D6R_REQUIRE(snapshot && R::validateCanonicalState(snapshot->state));
    D6R_REQUIRE(snapshot->state.players.back().lifeState == R::LifeState::Waiting);
    D6R_REQUIRE(snapshot->state.players.back().appearance == players.back().appearance);
    R::ReplicatedState observer;
    const auto decoded = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(*snapshot));
    D6R_REQUIRE(decoded && observer.apply(*decoded->snapshot) == R::ApplyResult::Applied);
    D6R_REQUIRE(controller.restorePlayerInput(2, [](auto) { return Duel6::Network::SendResult::Accepted; }));
    D6R_REQUIRE(controller.receivePlayerInput(2, {2, 102, 1, match->currentTick(), MoveRight}).category
        == Duel6::Network::Input::OutcomeCategory::Unavailable);
    controller.disconnectPlayerInput(2);
    D6R_REQUIRE(controller.updateReplicationConnection(2, R::ConnectionState::Reconnecting));
    finishDelay(*match);
    D6R_REQUIRE(match->canAcceptPlayerInput(2, 102));
    D6R_REQUIRE_EQ(std::uint32_t(0), match->canonicalWorldSnapshot()->players.back().actionMask);
    D6R_REQUIRE_EQ(std::uint64_t(1), match->playerStatistics().at(102).roundsPlayed);
    D6R_REQUIRE(controller.captureReplication());
    snapshot = controller.currentSnapshot();
    D6R_REQUIRE(snapshot && observer.apply(*snapshot) == R::ApplyResult::Applied);
    D6R_REQUIRE(snapshot->state.players.back().lifeState == R::LifeState::Alive);
    D6R_REQUIRE(snapshot->state.players.back().appearance == players.back().appearance);
    players.push_back(roster(3)[2]);
    participants.push_back({3, false, R::ConnectionState::Connected, false, {103}});
    D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
    D6R_REQUIRE(controller.removeLifecycleParticipants({3}));
    establishTestOutcome(*match, {}, Team::None, true);
    finishDelay(*match);
    D6R_REQUIRE_EQ(std::uint64_t(0), match->playerStatistics().at(103).roundsPlayed);
    players.pop_back(); participants.pop_back();
    players.push_back({4, 104, "Final waiting", 3});
    participants.push_back({4, false, R::ConnectionState::Connected, false, {104}});
    D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
    D6R_REQUIRE(!match->canAcceptPlayerInput(4, 104));
    establishTestOutcome(*match, {}, Team::None, true);
    D6R_REQUIRE(!match->admissionOpen());
    finishDelay(*match);
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE_EQ(std::size_t(2), controller.currentSessionResult()->players.size());
    D6R_REQUIRE(controller.returnToLobby(1));
    snapshot = controller.currentSnapshot();
    D6R_REQUIRE(snapshot && snapshot->state.phase == R::Phase::Lobby);
    D6R_REQUIRE(std::any_of(snapshot->state.players.begin(), snapshot->state.players.end(), [](const auto &player) {
        return player.playerId == 104 && player.ownerParticipantId == 4;
    }));
}

D6R_TEST_CASE("NET-SOLO last living removal completes no-winner despite waiting opposite-team ownership") {
    auto requested = config(); requested.mode = Mode::TeamDeathmatch;
    requested.teamCount = 2; requested.roundLimit = 3;
    AuthoritativeMatch match;
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, roster(3), manifest()).code);
    establishTestOutcome(match, {}, Team::None, true);
    finishDelay(match);
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.removePlayersBatch(1, {102}));
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.appendPlayers(1, {{4, 104, "Waiting Bravo", 3}}));
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit({match.currentTick(), 1, 1, 101,
        ActionKind::EnvironmentalDamage, 101, 0, MaximumLife}));
    D6R_REQUIRE_EQ(MatchPhase::ActiveRound, match.phase());
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.removePlayersBatch(1, {103}));
    D6R_REQUIRE_EQ(MatchPhase::RoundEndActive, match.phase());
    D6R_REQUIRE(match.currentRoundResult().noWinner && match.currentRoundResult().winnerPlayerIds.empty());
    D6R_REQUIRE_EQ(std::uint64_t(0), match.playerStatistics().at(104).roundsPlayed);
    D6R_REQUIRE_EQ(std::uint64_t(0), match.playerStatistics().at(104).survivalTicks);
    D6R_REQUIRE(!match.canAcceptPlayerInput(4, 104));
    finishDelay(match);
    D6R_REQUIRE(match.canAcceptPlayerInput(4, 104));
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit({match.currentTick(), 2, 1, 101,
        ActionKind::EnvironmentalDamage, 101, 0, MaximumLife}));
    D6R_REQUIRE_EQ(std::vector<Identity>({104}), match.currentRoundResult().winnerPlayerIds);
    D6R_REQUIRE_EQ(Team::Bravo, match.currentRoundResult().winningTeam);
}

D6R_TEST_CASE("NET-ADM 99-round production history permits fresh snapshot synchronization after later spawn") {
    ProductionCanonicalResourceRoot resources;
    auto requested = ProductionCanonicalFixture::canonicalConfig(99, resources.path());
    auto players = roster(1);
    const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
    D6R_REQUIRE(content.valid());
    AuthoritativeHostedMatchController controller(1, CanonicalMatchRuntime::createDependencies(requested, players, content));
    std::vector<R::ParticipantState> participants{{1, true, R::ConnectionState::Connected, true, {101}}};
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
    auto *match = controller.match();
    for (unsigned round = 1; round < 98; ++round) {
        establishTestOutcome(*match, {}, Team::None, true); finishDelay(*match);
    }
    players.push_back(roster(2)[1]);
    participants.push_back({2, false, R::ConnectionState::Connected, false, {102}});
    D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
    auto snapshot = controller.currentSnapshot();
    R::ReplicatedState arrival;
    D6R_REQUIRE(snapshot && arrival.apply(*snapshot) == R::ApplyResult::Applied);
    D6R_REQUIRE(snapshot->state.players.back().lifeState == R::LifeState::Waiting);
    establishTestOutcome(*match, {}, Team::None, true); finishDelay(*match);
    D6R_REQUIRE(controller.captureReplication());
    snapshot = controller.currentSnapshot();
    const auto decoded = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(*snapshot));
    D6R_REQUIRE(decoded && arrival.apply(*decoded->snapshot) == R::ApplyResult::Applied);
    D6R_REQUIRE_EQ(std::uint8_t(99), arrival.state()->currentRoundNumber);
    establishTestOutcome(*match, {}, Team::None, true); finishDelay(*match);
    D6R_REQUIRE(controller.observeMatchOutcome());
    snapshot = controller.currentSnapshot();
    const auto terminal = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(*snapshot));
    R::ReplicatedState fresh;
    D6R_REQUIRE(terminal && fresh.apply(*terminal->snapshot) == R::ApplyResult::Applied);
    D6R_REQUIRE(fresh.state()->result.available && fresh.state()->completedRounds == 99);
    D6R_REQUIRE_EQ(std::uint64_t(1), resultPlayer(*controller.currentSessionResult(), 102).statistics.roundsPlayed);
}

D6R_TEST_CASE("NET-ADM forced start at admission clock instant waits for a strictly later start") {
    for (const bool production: {false, true}) {
        ProductionCanonicalResourceRoot resources;
        const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
        D6R_REQUIRE(content.valid());
        auto requested = production ? ProductionCanonicalFixture::canonicalConfig(4, resources.path()) : config();
        requested.roundLimit = 4;
        auto now = std::chrono::steady_clock::time_point{};
        auto dependencies = production ? CanonicalMatchRuntime::createDependencies(requested, roster(1), content)
            : MatchRuntimeDependencies{};
        dependencies.sessionClock = [&] { return now; };
        AuthoritativeMatch match(dependencies);
        D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, roster(1), production ? content.manifest : manifest()).code);
        establishTestOutcome(match, {}, Team::None, true);
        D6R_REQUIRE_EQ(ActionResult::Accepted, match.appendPlayers(1, {roster(2)[1]}));
        D6R_REQUIRE_EQ(ActionResult::Accepted, match.submitHostControl(1, ActionKind::AdvanceRound));
        D6R_REQUIRE_EQ(std::uint8_t(2), match.roundDecision().roundNumber);
        D6R_REQUIRE(!match.canAcceptPlayerInput(2, 102));
        D6R_REQUIRE_EQ(std::uint64_t(0), match.playerStatistics().at(102).roundsPlayed);
        D6R_REQUIRE_EQ(std::vector<Identity>({101}), match.roundDecision().rosterOrder);
        if (production) D6R_REQUIRE(match.canonicalWorldSnapshot()->players.back().waiting);
        now += std::chrono::nanoseconds(1);
        establishTestOutcome(match, {}, Team::None, true);
        D6R_REQUIRE_EQ(ActionResult::Accepted, match.submitHostControl(1, ActionKind::AdvanceRound));
        D6R_REQUIRE_EQ(std::uint8_t(3), match.roundDecision().roundNumber);
        D6R_REQUIRE(match.canAcceptPlayerInput(2, 102));
        D6R_REQUIRE_EQ(std::uint64_t(1), match.playerStatistics().at(102).roundsPlayed);
        if (production) D6R_REQUIRE(!match.canonicalWorldSnapshot()->players.back().waiting);
    }
}

D6R_TEST_CASE("NET-ADM final-summary Leave and expiry remove never-spawned ownership independently of results") {
    namespace L = Duel6::Network::Lifecycle;
    for (const bool expiry: {false, true}) for (const bool mixed: {false, true}) {
        ProductionCanonicalResourceRoot resources;
        auto requested = ProductionCanonicalFixture::canonicalConfig(2, resources.path());
        auto players = roster(mixed ? 2 : 1);
        const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
        D6R_REQUIRE(content.valid());
        AuthoritativeHostedMatchController controller(1, CanonicalMatchRuntime::createDependencies(requested, players, content));
        std::vector<R::ParticipantState> participants;
        for (const auto &player: players) participants.push_back({player.participantId, player.participantId == 1,
            R::ConnectionState::Connected, true, {player.playerId}});
        D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
        D6R_REQUIRE(controller.markServiceReady());
        D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
        establishTestOutcome(*controller.match(), {}, Team::None, true);
        finishDelay(*controller.match()); D6R_REQUIRE(controller.captureReplication());
        for (std::size_t index = players.size(); index < 3; ++index) {
            players.push_back(roster(3)[index]);
            participants.push_back({players.back().participantId, false, R::ConnectionState::Connected, false, {players.back().playerId}});
        }
        D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
        establishTestOutcome(*controller.match(), {}, Team::None, true);
        finishDelay(*controller.match()); D6R_REQUIRE(controller.observeMatchOutcome());
        const auto before = controller.currentSnapshot();
        D6R_REQUIRE(before && before->state.phase == R::Phase::FinalSummary);
        const auto retained = *serializeSessionResult(*controller.currentSessionResult());
        D6R_REQUIRE_EQ(std::size_t(mixed ? 2 : 1), controller.currentSessionResult()->players.size());
        R::ReplicatedState observer;
        D6R_REQUIRE(observer.apply(*before) == R::ApplyResult::Applied);

        L::TimePoint now{};
        L::HostHooks hooks;
        hooks.disconnect = [&](Identity id) { return controller.updateReplicationConnection(id, R::ConnectionState::Reconnecting); };
        hooks.removeBatch = [&](const auto &removed, auto phase) {
            D6R_REQUIRE(phase == L::Phase::FinalSummary);
            return controller.removeLifecycleParticipants(removed);
        };
        L::HostSessionLifecycle lifecycle(9001, 1, 10, {101}, [&] { return now; },
            [](std::uint8_t *target, std::size_t size) { std::fill(target, target + size, std::uint8_t(7)); return true; }, hooks);
        for (const Identity id: {Identity(2), Identity(3)}) {
            D6R_REQUIRE(lifecycle.admitGuest(id, id * 10, {100 + id}, true).has_value());
            if (expiry) D6R_REQUIRE(lifecycle.transportClosed(id, id * 10));
            else D6R_REQUIRE(lifecycle.applyParticipantAction({9001, id, L::ParticipantActionKind::Leave}, id * 10));
        }
        if (expiry) now += L::ReconnectWindow;
        D6R_REQUIRE(lifecycle.processLifecycleBatch(L::Phase::FinalSummary) != L::RemovalOutcome::NothingChanged);
        const auto after = controller.currentSnapshot();
        D6R_REQUIRE(after && observer.apply(*after) == R::ApplyResult::Applied);
        D6R_REQUIRE(std::none_of(after->state.players.begin(), after->state.players.end(), [](const auto &p) { return p.playerId == 103; }));
        D6R_REQUIRE(std::none_of(after->state.participants.begin(), after->state.participants.end(), [](const auto &p) { return p.participantId == 3; }));
        if (!mixed) {
            D6R_REQUIRE_EQ(retained, after->state.result.serialized);
            D6R_REQUIRE_EQ(retained, *serializeSessionResult(*controller.currentSessionResult()));
            D6R_REQUIRE_EQ(std::size_t(1), after->state.players.size());
            D6R_REQUIRE_EQ(std::size_t(1), after->state.participants.size());
        } else D6R_REQUIRE(resultPlayer(*controller.currentSessionResult(), 102).departed);
        D6R_REQUIRE(controller.returnToLobby(1));
        const auto lobby = controller.currentSnapshot();
        D6R_REQUIRE(lobby && observer.apply(*lobby) == R::ApplyResult::Applied);
        D6R_REQUIRE_EQ(std::size_t(1), lobby->state.players.size());
        D6R_REQUIRE_EQ(std::size_t(1), lobby->state.participants.size());
        D6R_REQUIRE_EQ(after->state.result.serialized, lobby->state.result.serialized);
        D6R_REQUIRE(controller.setParticipantReady(1, true));
        D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, roster(1), content.manifest,
            CanonicalMatchRuntime::createDependencies(requested, roster(1), content)).code);
        D6R_REQUIRE(!controller.currentSnapshot()->state.result.available);
    }
}

D6R_TEST_CASE("NET-ADM admission during active and frozen non-final delay stays waiting until spawn") {
    for (const unsigned elapsed: {0u, RoundEndActiveTicks}) {
        ProductionCanonicalResourceRoot resources;
        auto requested = ProductionCanonicalFixture::canonicalConfig(3, resources.path());
        auto players = roster(1);
        const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
        D6R_REQUIRE(content.valid());
        AuthoritativeHostedMatchController controller(1, CanonicalMatchRuntime::createDependencies(requested, players, content));
        std::vector<R::ParticipantState> participants{{1, true, R::ConnectionState::Connected, true, {101}}};
        D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
        D6R_REQUIRE(controller.markServiceReady());
        D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
        establishTestOutcome(*controller.match(), {}, Team::None, true);
        for (unsigned tick = 0; tick < elapsed; ++tick) D6R_REQUIRE(controller.advanceOneTick());
        players.push_back(roster(2)[1]); participants.push_back({2, false, R::ConnectionState::Connected, false, {102}});
        D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
        D6R_REQUIRE(controller.currentSnapshot()->state.phase == R::Phase::RoundSummary);
        D6R_REQUIRE(controller.currentSnapshot()->state.players.back().lifeState == R::LifeState::Waiting);
        D6R_REQUIRE(!controller.match()->canAcceptPlayerInput(2, 102));
        for (unsigned tick = elapsed; tick < RoundEndTotalTicks; ++tick) D6R_REQUIRE(controller.advanceOneTick());
        D6R_REQUIRE(controller.captureReplication());
        D6R_REQUIRE(controller.currentSnapshot()->state.players.back().lifeState == R::LifeState::Alive);
        D6R_REQUIRE_EQ(std::uint64_t(1), controller.match()->playerStatistics().at(102).roundsPlayed);
    }
}

D6R_TEST_CASE("Shared arena headless HUD and reference clock export current age and freeze without events") {
    ProductionCanonicalResourceRoot resources;
    auto requested = ProductionCanonicalFixture::canonicalConfig(2, resources.path());
    const auto players = roster(1);
    const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
    D6R_REQUIRE(content.valid());
    AuthoritativeHostedMatchController controller(1, CanonicalMatchRuntime::createDependencies(requested, players, content));
    D6R_REQUIRE(controller.initializeReplication({{1, true, R::ConnectionState::Connected, true, {101}}}, players, requested));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
    const auto initial = controller.currentSnapshot()->state;
    D6R_REQUIRE_EQ(std::size_t(1), initial.players.size());
    D6R_REQUIRE(initial.players.front().width > 0 && initial.players.front().height > 0);
    D6R_REQUIRE_EQ(INT64_C(4) * 65536, initial.players.front().hudIndicators[4].total);
    D6R_REQUIRE_EQ(INT64_C(4) * 65536, initial.players.front().hudIndicators[5].total);
    for (unsigned tick = 0; tick < 60; ++tick) D6R_REQUIRE(controller.advanceOneTick());
    D6R_REQUIRE(controller.captureReplication());
    const auto advancing = controller.currentSnapshot()->state;
    D6R_REQUIRE_EQ(UINT64_C(90), advancing.round->animation.ticks);
    D6R_REQUIRE_NEAR(65536, advancing.players.front().hudIndicators[4].elapsed, 2);
    D6R_REQUIRE(advancing.players.front().hudIndicators == controller.match()->canonicalWorldSnapshot()->players.front().hudIndicators);
    establishTestOutcome(*controller.match(), {}, Team::None, true);
    for (unsigned tick = 0; tick < RoundEndActiveTicks; ++tick) D6R_REQUIRE(controller.advanceOneTick());
    D6R_REQUIRE(controller.captureReplication());
    const auto frozen = controller.currentSnapshot()->state;
    for (unsigned tick = 0; tick < 10; ++tick) D6R_REQUIRE(controller.advanceOneTick());
    D6R_REQUIRE(controller.captureReplication());
    const auto retained = controller.currentSnapshot()->state;
    D6R_REQUIRE(frozen.round->animation == retained.round->animation);
    D6R_REQUIRE(frozen.players.front().hudIndicators == retained.players.front().hudIndicators);
    D6R_REQUIRE(frozen.players.front().animation == retained.players.front().animation);
    R::ReplicatedState fresh;
    D6R_REQUIRE(fresh.apply(*controller.currentSnapshot()) == R::ApplyResult::Applied);
    D6R_REQUIRE(fresh.takePresentationEvents().empty());
    D6R_REQUIRE(fresh.state()->players.front().hudIndicators == retained.players.front().hudIndicators);
    D6R_REQUIRE(fresh.state()->players.front().animation == retained.players.front().animation);
}

D6R_TEST_CASE("Shared arena authority restores pick firing hit and death cursors without changing gameplay locks") {
    ProductionCanonicalFixture fixture(2);
    auto &controller = fixture.controller;
    auto *player = (fixture.runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{})).at(101);
    const auto tick = [&] {
        D6R_REQUIRE(controller.advanceOneTick());
        D6R_REQUIRE(controller.captureReplication());
        const auto snapshot = *controller.currentSnapshot();
        auto decoded = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(snapshot));
        D6R_REQUIRE(decoded && decoded->snapshot);
        R::ReplicatedState recovered;
        D6R_REQUIRE(recovered.apply(*decoded->snapshot) == R::ApplyResult::Applied);
        D6R_REQUIRE(recovered.takePresentationEvents().empty());
        const auto actual = player->getAnimationState();
        D6R_REQUIRE(actual == snapshot.state.players.front().animation);
        D6R_REQUIRE(actual == recovered.state()->players.front().animation);
        return actual;
    };
    player->pickWeapon(player->getWeapon(), 100, 0);
    auto state = tick();
    D6R_REQUIRE(state.pose == Duel6::PlayerPose::Pick);
    D6R_REQUIRE(!state.weaponVisible);
    for (unsigned i = 1; i < 32; ++i) state = tick();
    D6R_REQUIRE(!player->isPickingGun()); // Existing 0.5-second authority lock, not cosmetic completion.
    D6R_REQUIRE(state.pose == Duel6::PlayerPose::Pick && state.bodyFrame > 0);
    D6R_REQUIRE(!state.weaponVisible);
    for (unsigned i = 0; i < 45; ++i) state = tick();
    D6R_REQUIRE(state.pose != Duel6::PlayerPose::Pick);
    D6R_REQUIRE(state.weaponVisible);
    player->setBonus(Duel6::BonusType::NONE, 0);
    D6R_REQUIRE(!player->hit(1));
    // Crouch supplies a stable hit pose regardless of the arena's spawn height.
    D6R_REQUIRE_EQ(ActionResult::Accepted, controller.match()->submit({controller.match()->currentTick(),
            fixture.sequence++, 1, 101, ActionKind::PlayerInput, 0, Crouch, 0}));
    state = tick();
    D6R_REQUIRE(state.pose == Duel6::PlayerPose::HitDuck);
    for (unsigned i = 0; i < 35; ++i) state = tick();
    D6R_REQUIRE(state.pose == Duel6::PlayerPose::Duck);
    D6R_REQUIRE_EQ(ActionResult::Accepted, controller.match()->submit({controller.match()->currentTick(),
            fixture.sequence++, 1, 101, ActionKind::PlayerInput, 0, Shoot, 0}));
    state = tick();
    D6R_REQUIRE(state.weaponFrame < 12);
    D6R_REQUIRE(player->hit(1000));
    D6R_REQUIRE(!player->isAlive() && !player->isDying()); // Cosmetic death never changes headless flags.
    state = tick();
    D6R_REQUIRE(state.pose == Duel6::PlayerPose::Dying && !state.weaponVisible);
    const auto firstFrame = state.bodyFrame;
    for (unsigned i = 0; i < 12; ++i) state = tick();
    D6R_REQUIRE(state.pose == Duel6::PlayerPose::Dying && state.bodyFrame > firstFrame);
}

D6R_TEST_CASE("NET-ADM inactive waiting versus cancelled membership changes canonical digest without advancing world") {
    ProductionCanonicalResourceRoot resources;
    auto requested = ProductionCanonicalFixture::canonicalConfig(2, resources.path());
    const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
    D6R_REQUIRE(content.valid());
    AuthoritativeMatch match(CanonicalMatchRuntime::createDependencies(requested, roster(1), content));
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, roster(1), content.manifest).code);
    establishTestOutcome(match, {}, Team::None, true);
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.appendPlayers(1, {roster(2)[1]}));
    const auto before = *match.canonicalWorldSnapshot();
    D6R_REQUIRE(before.players.back().waiting && !before.players.back().departed);
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.removePlayersBatch(1, {102}));
    const auto &after = *match.canonicalWorldSnapshot();
    D6R_REQUIRE(!after.players.back().waiting && after.players.back().departed);
    D6R_REQUIRE_EQ(before.worldTick, after.worldTick);
    D6R_REQUIRE_EQ(before.waterLevel, after.waterLevel);
    D6R_REQUIRE(before.stateDigest != after.stateDigest);
}

D6R_TEST_CASE("Shared arena actual splash burn and colored rings preserve current geometry across recovery freeze and expiry") {
    ProductionCanonicalFixture fixture(2);
    auto &game = *(fixture.runtime.get()->*canonicalRuntimeMember(CanonicalGameMember{}));
    auto &world = game.getRound().getWorld();
    auto &player = game.getPlayers().front();
    Duel6::Water::BLUE->onEnter(player, Duel6::Vector(3, 4), world);
    world.getExplosionList().add(Duel6::Vector(4, 5), 0.2f, 0.5f, Duel6::Color::RED);
    D6R_REQUIRE(!world.getFireList().values().empty());
    const auto treePosition = world.getFireList().values().front().getCentre();
    world.getFireList().check(treePosition, 0.1f);
    D6R_REQUIRE(fixture.controller.advanceOneTick());
    const auto snapshot = [&] {
        D6R_REQUIRE(fixture.controller.captureReplication());
        const auto wire = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(*fixture.controller.currentSnapshot()));
        D6R_REQUIRE(wire && wire->snapshot);
        R::ReplicatedState recovered;
        D6R_REQUIRE(recovered.apply(*wire->snapshot) == R::ApplyResult::Applied);
        D6R_REQUIRE(recovered.takePresentationEvents().empty());
        return *recovered.state();
    };
    const auto first = snapshot();
    for (const auto &type: {"water-splash:blue", "tree-burning", "explosion-ring"})
        D6R_REQUIRE(std::any_of(first.effects.begin(), first.effects.end(), [&](const auto &e) { return e.type == type; }));
    for (unsigned tick = 0; tick < 30; ++tick) D6R_REQUIRE(fixture.controller.advanceOneTick());
    const auto later = snapshot();
    for (const auto &sprite: world.getSpriteList().values()) if (!sprite.getEffectType().empty()) {
        const auto effect = std::find_if(later.effects.begin(), later.effects.end(), [&](const auto &e) { return e.type == sprite.getEffectType(); });
        D6R_REQUIRE(effect != later.effects.end());
        D6R_REQUIRE(effect->visual == sprite.visualState());
        D6R_REQUIRE(effect->visual.ageTicks > 0);
    }
    D6R_REQUIRE(std::none_of(later.effects.begin(), later.effects.end(), [](const auto &e) { return e.type == "explosion-ring"; }));
    establishTestOutcome(*fixture.controller.match(), {}, Team::None, true);
    for (unsigned tick = 0; tick < RoundEndActiveTicks; ++tick) D6R_REQUIRE(fixture.controller.advanceOneTick());
    const auto frozen = snapshot();
    D6R_REQUIRE(std::any_of(frozen.effects.begin(), frozen.effects.end(), [](const auto &e) { return e.type == "tree-burning"; }));
    for (unsigned tick = 0; tick < 30; ++tick) D6R_REQUIRE(fixture.controller.advanceOneTick());
    const auto held = snapshot();
    D6R_REQUIRE_EQ(frozen.round->animation.ticks, held.round->animation.ticks);
    // Arrival indicators use the session timer, not the frozen world's cosmetic
    // clock. Compare the actual continuing world effects, including removals.
    const auto worldEffect = [](const auto &effect) { return effect.entityId != 0; };
    D6R_REQUIRE_EQ(std::count_if(frozen.effects.begin(), frozen.effects.end(), worldEffect),
                   std::count_if(held.effects.begin(), held.effects.end(), worldEffect));
    for (const auto &effect: frozen.effects) if (worldEffect(effect)) {
        const auto current = std::find_if(held.effects.begin(), held.effects.end(), [&](const auto &value) {
            return value.effectId == effect.effectId;
        });
        D6R_REQUIRE(current != held.effects.end());
        D6R_REQUIRE_EQ(effect.remaining, current->remaining);
        D6R_REQUIRE(effect.visual == current->visual);
    }
    // Exercise the actual final burn callback independently of the frozen match.
    for (unsigned step = 0; step < 150; ++step) world.getSpriteList().update(1.0f / 90);
    D6R_REQUIRE_EQ(1, world.getFireList().values().front().getSprite()->visualState().frame);
    D6R_REQUIRE(std::none_of(world.getSpriteList().values().begin(), world.getSpriteList().values().end(),
        [](const auto &sprite) { return sprite.getEffectType() == "tree-burning"; }));
}

D6R_TEST_CASE("Shared arena direct explosive kill removes only the body across full delta and recovery") {
    ProductionCanonicalFixture fixture(2);
    auto &game = *(fixture.runtime.get()->*canonicalRuntimeMember(CanonicalGameMember{}));
    auto &world = game.getRound().getWorld();
    auto &attacker = game.getPlayers().front();
    auto &victim = game.getPlayers().back();
    const auto before = fixture.controller.currentSnapshot()->state;
    R::AuthoritativeStateReplicator publisher;
    D6R_REQUIRE(publisher.initialize(before));
    R::ReplicatedState observer;
    D6R_REQUIRE(observer.apply(*publisher.fullSnapshot()) == R::ApplyResult::Applied);
    victim.setBonus(Duel6::BonusType::NONE, 0);
    const auto &weapons = Duel6::Weapon::values();
    const auto bazooka = std::find_if(weapons.begin(), weapons.end(), [](const auto &weapon) {
        return weapon.getName() == "bazooka";
    });
    D6R_REQUIRE(bazooka != weapons.end());
    bazooka->shoot(attacker, Duel6::Orientation::Right, world);
    bool hit = false;
    world.getShotList().forEach([&](Duel6::Shot &shot) {
        hit = victim.hitByShot(1000, shot, true, victim.getCentre(), Duel6::Vector(1, 0));
        return false;
    });
    D6R_REQUIRE(hit && !victim.isAlive() && !victim.isLying());
    D6R_REQUIRE(!world.getExplosionList().values().empty());
    D6R_REQUIRE(fixture.controller.advanceOneTick());
    D6R_REQUIRE(fixture.controller.captureReplication());
    const auto after = fixture.controller.currentSnapshot()->state;
    const auto update = publisher.publish(after);
    D6R_REQUIRE(update);
    const auto wire = R::deserializeReplicationFrame(R::serializeReplicationUpdate(*update));
    D6R_REQUIRE(wire && wire->update && observer.apply(*wire->update) == R::ApplyResult::Applied);
    R::ReplicatedState recovered;
    const auto full = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(*publisher.fullSnapshot()));
    D6R_REQUIRE(full && full->snapshot && recovered.apply(*full->snapshot) == R::ApplyResult::Applied);
    for (const auto *state: {&after, observer.state(), recovered.state()}) {
        D6R_REQUIRE_EQ(before.players.size(), state->players.size());
        const auto target = std::find_if(state->players.begin(), state->players.end(),
            [](const auto &player) { return player.playerId == 102; });
        D6R_REQUIRE(target != state->players.end() && !target->visible);
        D6R_REQUIRE(target->lifeState == R::LifeState::Dead);
        D6R_REQUIRE(std::any_of(state->effects.begin(), state->effects.end(),
            [](const auto &effect) { return effect.type == "explosion-ring"; }));
    }
    D6R_REQUIRE(recovered.takePresentationEvents().empty());
}

D6R_TEST_CASE("Shared arena expired HUD projection preserves local clocks opacity and layout at 60 and 90 Hz") {
    ProductionCanonicalFixture fixture(2);
    auto *player = (fixture.runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{})).at(101);
    const auto dependencies = (fixture.runtime.get()->*canonicalRuntimeMember(CanonicalDependenciesMember{}))();
    const auto opacity = [](const Duel6::Indicator &indicator) {
        return std::clamp(indicator.getAlpha(), 0.0f, 1.0f);
    };
    const auto check = [&](const Duel6::Indicator &local) {
        player->getIndicators().getHealth() = local;
        const auto world = dependencies.worldSnapshot();
        D6R_REQUIRE(world.valid && !world.players.empty());
        const auto timers = world.players.front().hudIndicators[3];
        D6R_REQUIRE(timers.elapsed >= 0 && timers.elapsed <= timers.total);
        Duel6::Indicator projected;
        projected.restore(float(timers.elapsed) / 65536, float(timers.total) / 65536);
        // Visibility controls both bar stacking and name/ammo width allocation;
        // zero opacity must NOT be projected to an inactive (0,0) pair.
        D6R_REQUIRE_EQ(local.isVisible(), projected.isVisible());
        if (local.isVisible()) D6R_REQUIRE_NEAR(opacity(local), opacity(projected), 2.0f / 65536);
        const auto &untouched = player->getIndicators().getHealth();
        D6R_REQUIRE_EQ(local.getElapsed(), untouched.getElapsed());
        D6R_REQUIRE_EQ(local.getTotal(), untouched.getTotal());
        auto state = fixture.controller.currentSnapshot()->state;
        state.players.front().hudIndicators = world.players.front().hudIndicators;
        D6R_REQUIRE(R::validateCanonicalState(state));
    };
    check(Duel6::Indicator{});
    for (const float step: {1.0f / 60, 1.0f / 90}) {
        for (const float requested: {0.0f, 0.03125f, 0.25f, 0.499f, 0.5f, 0.501f, 2.0f, 5.0f}) {
            Duel6::Indicator local;
            local.show(2);
            for (unsigned tick = 0; tick < 200 && local.isVisible(); ++tick) local.update(step);
            D6R_REQUIRE(!local.isVisible());
            D6R_REQUIRE(local.getTotal() < 0); // Retain the original overshoot, not hide(false).
            const float overshoot = -local.getTotal();
            D6R_REQUIRE(overshoot <= step + 1.0f / 65536);
            check(local);
            local.show(requested);
            if (requested >= Duel6::Indicator::FADE_DURATION) {
                D6R_REQUIRE_EQ(-overshoot, local.getElapsed());
                D6R_REQUIRE_EQ(requested - overshoot, local.getTotal());
                D6R_REQUIRE_EQ(0.0f, opacity(local));
            }
            check(local); // Inspect BEFORE any extra update can heal the negative elapsed.
            for (unsigned tick = 0; tick < 500 && local.isVisible(); ++tick) {
                local.update(step);
                check(local);
            }
            D6R_REQUIRE(!local.isVisible());
            check(local);
        }
        // Intentional hide still preserves its existing fade, including short
        // fades, immediate hide and repeated show while fading.
        for (const float age: {0.0f, 0.125f, 0.5f, 1.75f}) {
            Duel6::Indicator local;
            local.show(2).update(age);
            const float fade = local.getAlpha() * Duel6::Indicator::FADE_DURATION;
            local.hide();
            D6R_REQUIRE_EQ(fade, local.getTotal());
            D6R_REQUIRE_EQ(0.0f, local.getElapsed());
            check(local);
            local.update(step);
            check(local);
            local.show();
            check(local);
            local.hide(false);
            D6R_REQUIRE_EQ(0.0f, local.getTotal());
            check(local);
        }
    }
}

D6R_TEST_CASE("Shared arena HUD projection does not repair unrelated malformed producer timers") {
    ProductionCanonicalFixture fixture(2);
    auto *player = (fixture.runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{})).at(101);
    const auto dependencies = (fixture.runtime.get()->*canonicalRuntimeMember(CanonicalDependenciesMember{}))();
    for (const auto &values: {std::pair<float, float>{-1, 2}, {-0.01f, 0.2f}, {3, 2}, {0, 90000},
             {std::numeric_limits<float>::quiet_NaN(), 2}, {0, std::numeric_limits<float>::infinity()}}) {
        player->getIndicators().getHealth().restore(values.first, values.second);
        const auto world = dependencies.worldSnapshot();
        if (!world.valid) continue; // Nonfinite scalars fail at the producer boundary.
        auto state = fixture.controller.currentSnapshot()->state;
        state.players.front().hudIndicators = world.players.front().hudIndicators;
        D6R_REQUIRE(!R::validateCanonicalState(state));
    }
}

namespace {
// A small real map with 49 isolated pickup cells and a separate player pocket.
// Nine opposite-kind pickups leave exactly 40 eligible cells. The next pickup
// survives (9 < 40/4); its occupancy makes the following spawn evict it.
struct TransientPickupResources {
    std::filesystem::path root = std::filesystem::temp_directory_path()
            / ("duel6r-transient-pickup-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TransientPickupResources() {
        std::filesystem::create_directories(root);
        std::filesystem::copy("data", root / "data", std::filesystem::copy_options::recursive);
        std::filesystem::copy("levels", root / "levels", std::filesystem::copy_options::recursive);
        std::ofstream level(root / "levels/duel_01.json", std::ios::trunc);
        level << "{\"width\":112,\"height\":10,\"blocks\":[";
        for (int y = 9; y >= 0; --y) for (int x = 0; x < 112; ++x) {
            if (y != 9 || x != 0) level << ',';
            const bool pocket = y >= 1 && y <= 2 && x >= 1 && x <= 6;
            const bool pickup = y == 6 && x >= 10 && x <= 106 && x % 2 == 0;
            level << (pocket || pickup ? 0 : 1);
        }
        level << "],\"elevators\":[]}";
        D6R_REQUIRE(level.good());
    }
    ~TransientPickupResources() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
};

struct PickupRandom final : Duel6::RandomSource {
    DeterministicRandom fallback{424242};
    bool weapon = true;
    bool spawn = false;
    std::vector<std::uint64_t> positionBounds;
    std::uint64_t next(std::string_view purpose) override { return fallback.next(purpose); }
    std::uint64_t bounded(std::uint64_t bound, std::string_view purpose) override {
        if (purpose == "bonus-spawn-timing") return spawn ? 0 : bound - 1;
        if (purpose == "pickup-kind") return weapon ? 1 : 0;
        if (purpose == "pickup-position") { positionBounds.push_back(bound); return 0; }
        if (purpose == "bonus-type") return 3; // Fast reload: applicable at full health.
        if (purpose == "bonus-reroll") return 1;
        return fallback.bounded(bound, purpose);
    }
};

void transientPickupRegression(bool weapon, bool consume) {
    TransientPickupResources resources;
    PickupRandom random;
    ProductionCanonicalFixture fixture(1, 2, false, resources.root.string(), &random);
    auto &game = *(fixture.runtime.get()->*canonicalRuntimeMember(CanonicalGameMember{}));
    auto &world = game.getRound().getWorld();
    auto &pickups = world.getBonusList();
    game.getPlayers()[0].setHeadlessPosition(1, 1);
    game.getPlayers()[1].setHeadlessPosition(4, 1);
    random.weapon = !weapon;
    for (int i = 0; i < 9; ++i) pickups.addRandomBonus();
    D6R_REQUIRE_EQ(9u, pickups.getWeapons().size() + pickups.getBonuses().size());
    // Synchronize and publish the setup at a real pacing boundary.
    for (int i = 0; i < 3; ++i) D6R_REQUIRE(fixture.controller.advanceOneTick());
    D6R_REQUIRE(fixture.controller.observeMatchOutcome());
    const auto baseline = *fixture.controller.currentSnapshot();
    const auto baselineBytes = R::serializeReplicationSnapshot(baseline);
    const auto baselineTick = fixture.controller.match()->currentTick();
    const auto payloadCount = fixture.payloads.size();
    random.weapon = weapon;
    random.spawn = true;
    D6R_REQUIRE(fixture.controller.advanceOneTick());
    D6R_REQUIRE_EQ(40u, random.positionBounds.back());
    D6R_REQUIRE_EQ(10u, pickups.getWeapons().size() + pickups.getBonuses().size());
    const auto first = weapon ? pickups.getWeapons().front().getStableId() : pickups.getBonuses().front().getStableId();
    const auto stable = (UINT64_C(1) << 48) | ((weapon ? UINT64_C(3) : UINT64_C(2)) << 40) | first;
    const auto *born = fixture.controller.match()->canonicalWorldSnapshot();
    D6R_REQUIRE(std::any_of(born->pickups.begin(), born->pickups.end(), [stable](const auto &e) { return e.stableId == stable; }));
    D6R_REQUIRE(fixture.controller.observeMatchOutcome());
    D6R_REQUIRE_EQ(payloadCount, fixture.payloads.size());
    if (consume) {
        D6R_REQUIRE(!weapon); // Random weapons have a real 0.5s pickup lock: not consumable within three ticks.
        random.spawn = false;
        const auto position = pickups.getBonuses().front().getPosition();
        auto &player = game.getPlayers().front();
        player.setBonus(Duel6::BonusType::NONE, 0);
        player.setHeadlessPosition(static_cast<int>(position.x), static_cast<int>(position.y));
    }
    D6R_REQUIRE(fixture.controller.advanceOneTick());
    if (!consume) D6R_REQUIRE_EQ(39u, random.positionBounds.back());
    const auto *gone = fixture.controller.match()->canonicalWorldSnapshot();
    D6R_REQUIRE(std::none_of(gone->pickups.begin(), gone->pickups.end(), [stable](const auto &e) { return e.stableId == stable; }));
    D6R_REQUIRE(fixture.controller.observeMatchOutcome());
    D6R_REQUIRE_EQ(payloadCount, fixture.payloads.size());
    random.spawn = false;
    D6R_REQUIRE(fixture.controller.advanceOneTick());
    D6R_REQUIRE_EQ(baselineTick + Duel6::Network::Responsiveness::TicksPerCanonicalUpdate, fixture.controller.match()->currentTick());
    const auto &events = fixture.controller.match()->canonicalWorldSnapshot()->events;
    std::vector<std::string> occurrences;
    for (const auto &event: events) if (event.entityId == stable) occurrences.push_back(event.kind);
    D6R_REQUIRE_EQ(consume ? 4u : 3u, occurrences.size());
    D6R_REQUIRE_EQ(std::string(weapon ? "weapon-spawned" : "bonus-spawned"), occurrences.front());
    D6R_REQUIRE_EQ(std::string("entity-spawned"), occurrences[1]);
    D6R_REQUIRE_EQ(std::string("entity-removed"), occurrences.back());
    if (consume) D6R_REQUIRE_EQ(std::string("bonus-picked"), occurrences[2]);
    // Inspect the actual mapping on a copy through the public API: MSVC encodes
    // access in member symbols. No controller state or event list is fabricated.
    auto mapping = fixture.controller.replication;
    D6R_REQUIRE(mapping.capture(*fixture.controller.match()));
    const auto mapped = mapping.fullSnapshot();
    D6R_REQUIRE(mapped && R::validateCanonicalState(mapped->state));
    const bool published = fixture.controller.observeMatchOutcome();
    if (!published) {
        D6R_REQUIRE_EQ(baselineBytes, R::serializeReplicationSnapshot(*fixture.controller.currentSnapshot()));
        D6R_REQUIRE_EQ(payloadCount, fixture.payloads.size());
    }
    D6R_REQUIRE(published);
    D6R_REQUIRE_EQ(payloadCount + 1, fixture.payloads.size());
    const auto delta = R::deserializeReplicationFrame(fixture.payloads.back());
    D6R_REQUIRE(delta && delta->update);
    const auto creation = std::find_if(delta->update->events.begin(), delta->update->events.end(),
            [weapon](const auto &event) { return event.type == (weapon ? "weapon-spawned" : "bonus-spawned"); });
    D6R_REQUIRE(creation != delta->update->events.end());
    const auto absent = [id = creation->entityId](const auto &state) {
        return std::none_of(state.entities.begin(), state.entities.end(),
                [id](const auto &entity) { return entity.entityId == id; });
    };
    D6R_REQUIRE(absent(baseline.state));
    R::ReplicatedState observer;
    D6R_REQUIRE(observer.apply(baseline) == R::ApplyResult::Applied);
    D6R_REQUIRE(observer.apply(*delta->update) == R::ApplyResult::Applied);
    D6R_REQUIRE(absent(*observer.state()));
    D6R_REQUIRE_EQ(delta->update->events.size(), observer.takePresentationEvents().size());
    D6R_REQUIRE(observer.takePresentationEvents().empty());
    const auto full = *fixture.controller.currentSnapshot();
    const auto wire = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(full));
    R::ReplicatedState recovered;
    D6R_REQUIRE(wire && wire->snapshot && recovered.apply(*wire->snapshot) == R::ApplyResult::Applied);
    // Entity/effect collections are identity-keyed; delta application emits them
    // in identity order, whereas the producer groups entities by kind. Preserve
    // all ordered roster/ranking/event fields while comparing complete values.
    const auto normalized = [](R::FullSnapshot snapshot) {
        std::sort(snapshot.state.entities.begin(), snapshot.state.entities.end(),
                [](const auto &a, const auto &b) { return a.entityId < b.entityId; });
        std::sort(snapshot.state.effects.begin(), snapshot.state.effects.end(),
                [](const auto &a, const auto &b) { return a.effectId < b.effectId; });
        return R::serializeReplicationSnapshot(snapshot);
    };
    D6R_REQUIRE_EQ(normalized(full), normalized({observer.version(), *observer.state(), full.authoritativeProducedAt}));
    D6R_REQUIRE_EQ(normalized(full), normalized({recovered.version(), *recovered.state(), full.authoritativeProducedAt}));
    D6R_REQUIRE(recovered.takePresentationEvents().empty());
    D6R_REQUIRE(fixture.controller.observeMatchOutcome());
    D6R_REQUIRE_EQ(payloadCount + 1, fixture.payloads.size());
}
}

D6R_TEST_CASE("Transient pickup real bonus cap eviction between paced publications") { transientPickupRegression(false, false); }
D6R_TEST_CASE("Transient pickup real weapon cap eviction between paced publications") { transientPickupRegression(true, false); }
D6R_TEST_CASE("Transient pickup real bonus consumption between paced publications") { transientPickupRegression(false, true); }

D6R_TEST_CASE("Shared arena world projectile damage publishes expired health HUD in the same tick") {
    ProductionCanonicalFixture fixture(2);
    auto &game = *(fixture.runtime.get()->*canonicalRuntimeMember(CanonicalGameMember{}));
    auto &attacker = game.getPlayers().front();
    auto &victim = game.getPlayers().back();
    victim.setBonus(Duel6::BonusType::NONE, 0);
    // Adjacent players on the fixture's compact spawn row: the real pistol
    // projectile reaches the victim on its first World::update.
    const auto origin = attacker.getPosition();
    victim.setHeadlessPosition(static_cast<int>(origin.x) + 1, static_cast<int>(origin.y));
    auto &health = victim.getIndicators().getHealth();
    health.hide(false).show(2);
    while (health.isVisible()) health.update(1.0f / 60);
    D6R_REQUIRE(health.getTotal() < 0);
    const float overshoot = -health.getTotal();
    // Explicit captures bracket tick 2 here, independently of normal 20 Hz
    // publication over 60 Hz simulation. No tick occurs between hit and inspection.
    auto *match = fixture.controller.match();
    D6R_REQUIRE_EQ(ActionResult::Accepted, match->submit({match->currentTick(), 1, 1, 101,
            ActionKind::PlayerInput, 0, MoveRight, 0}));
    D6R_REQUIRE(fixture.controller.advanceOneTick());
    D6R_REQUIRE(fixture.controller.captureReplication());
    const auto before = fixture.controller.currentSnapshot()->state;
    R::AuthoritativeStateReplicator publisher;
    D6R_REQUIRE(publisher.initialize(before));
    R::ReplicatedState observer;
    D6R_REQUIRE(observer.apply(*publisher.fullSnapshot()) == R::ApplyResult::Applied);
    const float life = victim.getLife();
    const auto damage = attacker.getPerson().getTotalDamage();
    const auto hits = attacker.getPerson().getHits();
    const auto shots = attacker.getPerson().getShots();
    const auto ammo = attacker.getAmmo();
    D6R_REQUIRE_EQ(ActionResult::Accepted, match->submit({match->currentTick(), 2, 1, 101,
            ActionKind::PlayerInput, 0, Shoot, 0}));
    D6R_REQUIRE_EQ(life, victim.getLife()); // No direct shot creation or hitByShot injection.
    D6R_REQUIRE(fixture.controller.advanceOneTick());
    D6R_REQUIRE(victim.isAlive() && victim.getLife() < life);
    D6R_REQUIRE_EQ(30.0f, life - victim.getLife());
    D6R_REQUIRE_EQ(damage + 30, attacker.getPerson().getTotalDamage());
    D6R_REQUIRE_EQ(hits + 1, attacker.getPerson().getHits());
    D6R_REQUIRE_EQ(shots + 1, attacker.getPerson().getShots());
    D6R_REQUIRE_EQ(ammo - 1, attacker.getAmmo());
    D6R_REQUIRE_EQ(-overshoot, health.getElapsed()); // Proves damage followed indicator update.
    D6R_REQUIRE_EQ(2.0f - overshoot, health.getTotal());
    D6R_REQUIRE_EQ(0, match->canonicalWorldSnapshot()->players.back().hudIndicators[3].elapsed);
    D6R_REQUIRE(fixture.controller.captureReplication());
    const auto after = fixture.controller.currentSnapshot()->state;
    const auto update = publisher.publish(after);
    D6R_REQUIRE(update);
    const auto wire = R::deserializeReplicationFrame(R::serializeReplicationUpdate(*update));
    D6R_REQUIRE(wire && wire->update && observer.apply(*wire->update) == R::ApplyResult::Applied);
    R::ReplicatedState recovered;
    const auto full = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(*publisher.fullSnapshot()));
    D6R_REQUIRE(full && full->snapshot && recovered.apply(*full->snapshot) == R::ApplyResult::Applied);
    for (const auto *state: {&after, observer.state(), recovered.state()}) {
        D6R_REQUIRE(R::validateCanonicalState(*state));
        const auto &target = state->players.back();
        D6R_REQUIRE_EQ(102u, target.playerId);
        D6R_REQUIRE_EQ(static_cast<std::int64_t>(victim.getLife()), target.life);
        D6R_REQUIRE_EQ(0, target.hudIndicators[3].elapsed);
        D6R_REQUIRE(target.hudIndicators[3].total > 0);
        Duel6::PlayerIndicators restored;
        restored.restore(target.hudIndicators);
        D6R_REQUIRE_EQ(health.isVisible(), restored.getHealth().isVisible());
        D6R_REQUIRE_EQ(0.0f, restored.getHealth().getAlpha());
    }
    D6R_REQUIRE(recovered.takePresentationEvents().empty());
}

D6R_TEST_CASE("Shared arena canonical validation distinguishes caught allocation failure") {
    ProductionCanonicalFixture fixture(2);
    const auto state = fixture.controller.currentSnapshot()->state;
    R::CanonicalValidationDetail detail{3, -1, 2};
    R::CanonicalValidationOutcome outcome;
    {
        ScopedAllocationFailure failure(0);
        outcome = R::validateCanonicalStateDetailed(state, &detail);
    }
    D6R_REQUIRE(outcome == R::CanonicalValidationOutcome::InternalFailure);
    D6R_REQUIRE_EQ(-1, detail.indicatorIndex);
}

D6R_TEST_CASE("Publisher failure detail retains canonical internal failure and clears on success") {
    ProductionCanonicalFixture fixture(2);
    const auto initial = fixture.controller.currentSnapshot()->state;
    R::AuthoritativeStateReplicator publisher;
    D6R_REQUIRE(publisher.initialize(initial));
    auto attempted = initial;
    R::PublishRejectionDetail detail;
    {
        ScopedAllocationFailure failure(0);
        D6R_REQUIRE(!publisher.publish(std::move(attempted), {}, &detail));
    }
    D6R_REQUIRE(publisher.lastPublishFailedInternally());
    D6R_REQUIRE(detail.reason == R::PublishRejection::CanonicalInternalFailure);
    D6R_REQUIRE(detail.canonicalOutcome == R::CanonicalValidationOutcome::InternalFailure);
    D6R_REQUIRE_EQ(1u, publisher.version());
    attempted = initial; attempted.players.front().hudIndicators[3] = {-1, 1};
    D6R_REQUIRE(!publisher.publish(attempted, {}, &detail));
    D6R_REQUIRE(!publisher.lastPublishFailedInternally());
    D6R_REQUIRE(detail.reason == R::PublishRejection::CanonicalInvalid);
    D6R_REQUIRE_EQ(3, detail.canonical.indicatorIndex);
    D6R_REQUIRE(publisher.publish(initial, {}, &detail));
    D6R_REQUIRE(detail.reason == R::PublishRejection::None);
    D6R_REQUIRE_EQ(-1, detail.canonical.indicatorIndex);
}

#ifdef __linux__
D6R_TEST_CASE("Publisher failure FIFO records first event predicate and context before rollback only") {
    ProductionCanonicalFixture fixture(2);
    Duel6::Test::HostDiagnosticFixture fifo;
    const auto diagnostics = Duel6::Network::HostServiceDiagnostics::open(fifo.fifo.string());
    D6R_REQUIRE(diagnostics);
    auto replication = fixture.controller.replication;
    const auto before = R::serializeReplicationSnapshot(*replication.publisher.fullSnapshot());
    auto *world = const_cast<CanonicalWorldSnapshot *>(fixture.controller.match()->canonicalWorldSnapshot());
    // Diagnostic contract fixture only, not the real-operation pickup regression.
    CanonicalEvent invalid;
    invalid.sequence = world->events.empty() ? 1 : world->events.back().sequence + 1;
    invalid.kind = "entity-spawned"; invalid.entityId = UINT64_C(0xffffffffffff);
    world->events.push_back(invalid);
    D6R_REQUIRE(!replication.capture(*fixture.controller.match(), diagnostics.get()));
    D6R_REQUIRE_EQ(before, R::serializeReplicationSnapshot(*replication.publisher.fullSnapshot()));
    const auto records = fifo.drain();
    D6R_REQUIRE_EQ(3u, records.size());
    using E = Duel6::Network::HostDiagnosticEvent;
    D6R_REQUIRE_EQ(static_cast<int>(E::BackendFailure), records[0].event);
    D6R_REQUIRE_EQ(static_cast<int>(Duel6::Network::HostDiagnosticFailure::PublicationRejected), records[0].a);
    D6R_REQUIRE_EQ(static_cast<int>(R::PublishRejection::EventReference), records[0].b);
    D6R_REQUIRE_EQ(static_cast<int>(R::CanonicalValidationOutcome::Valid) + 1, records[0].c);
    D6R_REQUIRE_EQ(static_cast<int>(E::PublicationContext), records[1].event);
    D6R_REQUIRE_EQ(fixture.controller.match()->currentTick(), static_cast<std::uint64_t>(records[1].a));
    D6R_REQUIRE_EQ(static_cast<int>(R::Phase::ActiveRound) * 9, records[1].b);
    D6R_REQUIRE_EQ(0, records[1].c);
    D6R_REQUIRE_EQ(static_cast<int>(E::PublicationEventRejected), records[2].event);
    D6R_REQUIRE_EQ(0, records[2].a);
    D6R_REQUIRE_EQ(6, records[2].b);
    D6R_REQUIRE_EQ(static_cast<int>(R::EventReferenceRejection::UntypedUnknownEntity), records[2].c);
    for (const auto &record: records) D6R_REQUIRE_EQ(0u, record.dropped);
    D6R_REQUIRE(!replication.capture(*fixture.controller.match()));
    D6R_REQUIRE(fifo.drain().empty());
    world->events.pop_back();
    D6R_REQUIRE(replication.capture(*fixture.controller.match(), diagnostics.get()));
    D6R_REQUIRE(fifo.drain().empty());
}

D6R_TEST_CASE("Shared arena canonical rejection FIFO reports only bounded HUD detail") {
    ProductionCanonicalFixture fixture(2);
    Duel6::Test::HostDiagnosticFixture fifo;
    const auto diagnostics = Duel6::Network::HostServiceDiagnostics::open(fifo.fifo.string());
    D6R_REQUIRE(diagnostics);
    // Inject malformed canonical data at the already-synchronized boundary.
    auto *world = const_cast<CanonicalWorldSnapshot *>(fixture.controller.match()->canonicalWorldSnapshot());
    D6R_REQUIRE(world && !world->players.empty());
    world->players.front().hudIndicators[3] = {INT64_MIN, INT64_MAX};
    auto replication = fixture.controller.replication;
    D6R_REQUIRE(!replication.capture(*fixture.controller.match(), diagnostics.get()));
    const auto records = fifo.drain();
    D6R_REQUIRE_EQ(3u, records.size());
    D6R_REQUIRE_EQ(static_cast<int>(Duel6::Network::HostDiagnosticEvent::BackendFailure), records[0].event);
    D6R_REQUIRE_EQ(static_cast<int>(Duel6::Network::HostDiagnosticFailure::CanonicalValidationRejected), records[0].a);
    D6R_REQUIRE_EQ(2, records[0].b); // Invalid, not InternalFailure.
    D6R_REQUIRE_EQ(4, records[0].c); // Health index + 1, not a player identity.
    D6R_REQUIRE_EQ(static_cast<int>(Duel6::Network::HostDiagnosticEvent::CanonicalIndicatorRejected), records[1].event);
    D6R_REQUIRE_EQ(3, records[1].a);
    D6R_REQUIRE_EQ(-INT64_C(86400) * 65536, records[1].b);
    D6R_REQUIRE_EQ(INT64_C(86400) * 65536, records[1].c);
    D6R_REQUIRE_EQ(static_cast<int>(Duel6::Network::HostDiagnosticFailure::CaptureMappingRejected), records[2].a);
    for (const auto &record: records) D6R_REQUIRE_EQ(0u, record.dropped);
    // Default/no-sink path does not produce diagnostic records.
    D6R_REQUIRE(!replication.capture(*fixture.controller.match()));
    D6R_REQUIRE(fifo.drain().empty());
}
#endif

D6R_TEST_CASE("Shared arena post fade ammo pickup restores authoritative HUD in full delta and recovery") {
    ProductionCanonicalFixture fixture(1);
    auto *player = (fixture.runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{})).at(101);
    for (unsigned tick = 0; tick < 300; ++tick) D6R_REQUIRE(fixture.controller.advanceOneTick());
    D6R_REQUIRE(fixture.controller.captureReplication());
    const auto before = fixture.controller.currentSnapshot()->state;
    D6R_REQUIRE(before.players.front().hudIndicators[5].elapsed >= before.players.front().hudIndicators[5].total);
    R::AuthoritativeStateReplicator publisher;
    D6R_REQUIRE(publisher.initialize(before));
    R::ReplicatedState observer;
    D6R_REQUIRE(observer.apply(*publisher.fullSnapshot()) == R::ApplyResult::Applied);
    player->pickAmmo(17);
    D6R_REQUIRE(fixture.controller.advanceOneTick());
    D6R_REQUIRE(fixture.controller.captureReplication());
    const auto after = fixture.controller.currentSnapshot()->state;
    const auto update = publisher.publish(after);
    D6R_REQUIRE(update);
    const auto wire = R::deserializeReplicationFrame(R::serializeReplicationUpdate(*update));
    D6R_REQUIRE(wire && wire->update && observer.apply(*wire->update) == R::ApplyResult::Applied);
    R::ReplicatedState recovered;
    const auto full = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(*publisher.fullSnapshot()));
    D6R_REQUIRE(full && full->snapshot && recovered.apply(*full->snapshot) == R::ApplyResult::Applied);
    for (const auto *state: {&after, observer.state(), recovered.state()}) {
        const auto &value = state->players.front();
        D6R_REQUIRE_EQ(before.players.front().ammunition + 17, value.ammunition);
        D6R_REQUIRE(value.hudIndicators[5].elapsed < value.hudIndicators[5].total);
        D6R_REQUIRE(value.hudIndicators == after.players.front().hudIndicators);
    }
}

D6R_TEST_CASE("NET-ADM real first-round arrival preserves existing world and mode state") {
    const std::vector<std::tuple<Mode, std::uint8_t, bool>> cases{
        {Mode::Deathmatch, 0, false}, {Mode::Predator, 0, false},
        {Mode::TeamDeathmatch, 2, false}, {Mode::TeamDeathmatch, 2, true},
        {Mode::TeamDeathmatch, 3, false}, {Mode::TeamDeathmatch, 4, true}};
    for (const auto &scenario: cases) {
        const auto mode = std::get<0>(scenario);
        ProductionCanonicalResourceRoot resources;
        auto requested = ProductionCanonicalFixture::canonicalConfig(2, resources.path(), true);
        requested.mode = mode;
        requested.teamCount = std::get<1>(scenario);
        requested.friendlyFire = std::get<2>(scenario);
        auto players = roster(3);
        const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
        D6R_REQUIRE(content.valid());
        auto runtime = std::make_shared<CanonicalMatchRuntime>(requested, players, content.manifest, content.content);
        auto dependencies = (runtime.get()->*canonicalRuntimeMember(CanonicalDependenciesMember{}))();
        AuthoritativeHostedMatchController controller(1, dependencies);
        std::vector<R::ParticipantState> participants;
        for (const auto &player: players) participants.push_back({player.participantId, player.participantId == 1,
            R::ConnectionState::Connected, true, {player.playerId}});
        D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
        D6R_REQUIRE(controller.markServiceReady());
        for (const auto &player: players) D6R_REQUIRE(controller.setParticipantReady(player.participantId, true));
        D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
        for (int tick = 0; tick < 10; ++tick) D6R_REQUIRE(controller.advanceOneTick());
        auto *match = controller.match();
        D6R_REQUIRE(match && match->admissionOpen());
        D6R_REQUIRE(controller.restorePlayerInput(1, [](auto) { return Duel6::Network::SendResult::Accepted; }));
        const Duel6::Network::Input::Command existingInput{1, players[0].playerId, 5, match->currentTick(), Duel6::Network::Input::MoveLeft};
        D6R_REQUIRE(controller.receivePlayerInput(1, existingInput, false).category == Duel6::Network::Input::OutcomeCategory::Pending);
        const auto before = *match->canonicalWorldSnapshot();
        const auto previousPredator = match->roundDecision().predatorPlayerId;
        const auto pointers = runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{});
        const auto all = roster(5);
        for (std::size_t index = 3; index < all.size(); ++index) {
            players.push_back(all[index]);
            participants.push_back({all[index].participantId, false, R::ConnectionState::Connected, false, {all[index].playerId}});
        }
        D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
        const auto &after = *match->canonicalWorldSnapshot();
        D6R_REQUIRE_EQ(before.worldTick, after.worldTick);
        D6R_REQUIRE_EQ(before.waterLevel, after.waterLevel);
        D6R_REQUIRE_EQ(before.suddenDeath, after.suddenDeath);
        D6R_REQUIRE_EQ(previousPredator, match->roundDecision().predatorPlayerId);
        D6R_REQUIRE_EQ(std::size_t(5), after.players.size());
        for (std::size_t index = 0; index < before.players.size(); ++index) {
            const auto &prior = before.players[index], &current = after.players[index];
            D6R_REQUIRE_EQ(prior.playerId, current.playerId);
            D6R_REQUIRE_EQ(prior.life, current.life);
            D6R_REQUIRE_EQ(prior.ammo, current.ammo);
            D6R_REQUIRE_EQ(prior.positionX, current.positionX);
            D6R_REQUIRE_EQ(prior.positionY, current.positionY);
            D6R_REQUIRE_EQ(prior.team, current.team);
            D6R_REQUIRE_EQ(pointers.at(prior.playerId),
                (runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{})).at(prior.playerId));
        }
        for (std::size_t index = 3; index < after.players.size(); ++index) {
            D6R_REQUIRE(after.players[index].alive && after.players[index].invulnerable);
            D6R_REQUIRE_EQ(MaximumLife, after.players[index].life);
            D6R_REQUIRE_EQ(mode == Mode::Predator ? 40 : 30, after.players[index].ammo);
            D6R_REQUIRE_EQ(std::uint64_t(0), match->playerStatistics().at(players[index].playerId).survivalTicks);
        }
        const auto snapshot = controller.currentSnapshot();
        D6R_REQUIRE(snapshot && R::validateCanonicalState(snapshot->state));
        D6R_REQUIRE_EQ(std::size_t(5), snapshot->state.players.size());
        D6R_REQUIRE(controller.receivePlayerInput(1, existingInput, false).category == Duel6::Network::Input::OutcomeCategory::Duplicate);
        D6R_REQUIRE(controller.restorePlayerInput(4, [](auto) { return Duel6::Network::SendResult::Accepted; }));
        const Duel6::Network::Input::Command arrivalInput{4, players[3].playerId, 1, match->currentTick(), Duel6::Network::Input::MoveRight};
        D6R_REQUIRE(controller.receivePlayerInput(4, arrivalInput).category == Duel6::Network::Input::OutcomeCategory::Pending);
        D6R_REQUIRE(controller.advanceOneTick());
        D6R_REQUIRE_EQ(std::uint32_t(Duel6::Network::Input::MoveRight), match->canonicalWorldSnapshot()->players[3].actionMask);
        for (std::size_t index = 3; index < players.size(); ++index)
            D6R_REQUIRE_EQ(std::uint64_t(1), match->playerStatistics().at(players[index].playerId).survivalTicks);
    }
}

D6R_TEST_CASE("NET-VIS cosmetic configurations do not consume gameplay randomness or change canonical simulation") {
    ProductionCanonicalResourceRoot resources;
    const auto requested = ProductionCanonicalFixture::canonicalConfig(2, resources.path());
    auto firstPlayers = roster(2), secondPlayers = firstPlayers;
    for (unsigned index = 0; index < secondPlayers.size(); ++index)
        secondPlayers[index].appearance = Duel6::Test::appearance(index + 17);
    const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
    D6R_REQUIRE(content.valid());
    auto firstDependencies = CanonicalMatchRuntime::createDependencies(requested, firstPlayers, content);
    auto secondDependencies = CanonicalMatchRuntime::createDependencies(requested, secondPlayers, content);
    // Establish the process-wide weapon registry before either world starts;
    // sequential adapter initialization must not change the compared inputs.
    D6R_REQUIRE(firstDependencies.contentPreflight(content.manifest));
    D6R_REQUIRE(secondDependencies.contentPreflight(content.manifest));
    AuthoritativeMatch first(firstDependencies), second(secondDependencies);
    D6R_REQUIRE_EQ(OutcomeCode::None, first.start(requested, firstPlayers, content.manifest).code);
    D6R_REQUIRE_EQ(OutcomeCode::None, second.start(requested, secondPlayers, content.manifest).code);
    for (unsigned tick = 0; tick < 180; ++tick) {
        D6R_REQUIRE_EQ(first.currentStateDigest(), second.currentStateDigest());
        D6R_REQUIRE_EQ(first.randomDecisionCount(), second.randomDecisionCount());
        D6R_REQUIRE_EQ(first.randomDecisionDigest(), second.randomDecisionDigest());
        D6R_REQUIRE(first.advanceOneTick()); D6R_REQUIRE(second.advanceOneTick());
    }
}

D6R_TEST_CASE("NET-ADM reviewed live arrival can ready and start a second match without configuration mutation") {
    ProductionCanonicalResourceRoot resources;
    auto requested = ProductionCanonicalFixture::canonicalConfig(1, resources.path());
    auto players = roster(2);
    for (unsigned index = 0; index < players.size(); ++index) players[index].appearance = Duel6::Test::appearance(index);
    const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
    D6R_REQUIRE(content.valid());
    auto runtime = std::make_shared<CanonicalMatchRuntime>(requested, players, content.manifest, content.content);
    auto dependencies = (runtime.get()->*canonicalRuntimeMember(CanonicalDependenciesMember{}))();
    AuthoritativeHostedMatchController controller(1, dependencies);
    std::vector<R::ParticipantState> participants;
    for (const auto &player: players) participants.push_back({player.participantId, player.participantId == 1,
        R::ConnectionState::Connected, true, {player.playerId}});
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    D6R_REQUIRE(controller.markServiceReady());
    for (const auto &player: players) D6R_REQUIRE(controller.setParticipantReady(player.participantId, true));
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
    const auto firstMatch = controller.currentSnapshot()->state.matchId;
    for (int tick = 0; tick < 125; ++tick) D6R_REQUIRE(controller.advanceOneTick());
    players.push_back(roster(3).back());
    players.back().appearance = Duel6::Test::appearance(2);
    participants.push_back({3, false, R::ConnectionState::Connected, false, {103}});
    D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
    const auto arrival = controller.currentSnapshot()->state;
    const auto spawnCount = std::count_if(arrival.effects.begin(), arrival.effects.end(), [](const auto &effect) {
        return effect.type == "player-arrival";
    });
    D6R_REQUIRE_EQ(1, spawnCount);
    const auto spawn = std::find_if(arrival.effects.begin(), arrival.effects.end(), [](const auto &effect) {
        return effect.type == "player-arrival";
    });
    D6R_REQUIRE_EQ(R::Identity(103), spawn->playerId);
    D6R_REQUIRE_EQ(std::int64_t(120), spawn->remaining);
    for (int tick = 0; tick < 30; ++tick) D6R_REQUIRE(controller.advanceOneTick());
    D6R_REQUIRE(controller.captureReplication());
    std::vector<std::vector<std::uint8_t>> reconnectPayloads;
    D6R_REQUIRE(controller.restoreReplication(3, [&](auto payload) {
        reconnectPayloads.push_back(std::move(payload)); return Duel6::Network::SendResult::Accepted;
    }));
    const auto reconnected = deliveredStates(reconnectPayloads).back();
    for (const auto &player: players) {
        const auto found = std::find_if(reconnected.players.begin(), reconnected.players.end(),
            [&](const auto &value) { return value.playerId == player.playerId; });
        D6R_REQUIRE(found != reconnected.players.end() && found->appearance == player.appearance);
    }
    const auto resumed = std::find_if(reconnected.effects.begin(), reconnected.effects.end(), [](const auto &effect) {
        return effect.type == "player-arrival";
    });
    D6R_REQUIRE(resumed != reconnected.effects.end());
    D6R_REQUIRE_EQ(std::int64_t(90), resumed->remaining);
    establishTestOutcome(*controller.match(), {101}, Team::None, false);
    finishDelay(*controller.match());
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE(controller.returnToLobby(1));
    for (const auto &player: players) {
        D6R_REQUIRE(!controller.participantReady(player.participantId));
        auto ready = controller.prepareParticipantReady(player.participantId, true);
        D6R_REQUIRE(ready.mutation != nullptr);
        D6R_REQUIRE_EQ(LobbyCommitOutcome::Committed,
            controller.commitPreparedLobbyMutation(std::move(*ready.mutation)));
    }
    auto secondRuntime = std::make_shared<CanonicalMatchRuntime>(requested, players, content.manifest, content.content);
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest,
        (secondRuntime.get()->*canonicalRuntimeMember(CanonicalDependenciesMember{}))()).code);
    const auto second = controller.currentSnapshot()->state;
    D6R_REQUIRE(second.matchId != firstMatch);
    D6R_REQUIRE_EQ(std::size_t(3), second.players.size());
    for (std::size_t index = 0; index < players.size(); ++index) {
        D6R_REQUIRE_EQ(players[index].playerId, second.players[index].playerId);
        D6R_REQUIRE_EQ(players[index].participantId, second.players[index].ownerParticipantId);
        D6R_REQUIRE(players[index].appearance == second.players[index].appearance);
    }
}

D6R_TEST_CASE("NET-ADM outcome closes admission before delay and rejects an uncommitted arrival") {
    AuthoritativeMatch match;
    const auto players = roster(2);
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(config(), players, manifest()).code);
    D6R_REQUIRE(match.admissionOpen());
    D6R_REQUIRE_EQ(ActionResult::RejectedAuthority, match.appendPlayers(1, {{1, 999, "Not a new participant", 2}}));
    D6R_REQUIRE_EQ(std::size_t(2), match.rosterDefinitions().size());
    establishTestOutcome(match, {players[0].playerId}, Team::None, false);
    D6R_REQUIRE(!match.admissionOpen());
    D6R_REQUIRE_EQ(MatchPhase::RoundEndActive, match.phase());
    D6R_REQUIRE_EQ(ActionResult::RejectedPhase, match.appendPlayers(1, {roster(3).back()}));
    D6R_REQUIRE_EQ(std::size_t(2), match.rosterDefinitions().size());
}

D6R_TEST_CASE("NET-ADM departures release admission slots without recycling round history or existing players") {
    ProductionCanonicalResourceRoot resources;
    auto requested = ProductionCanonicalFixture::canonicalConfig(2, resources.path());
    auto players = roster(3);
    const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
    D6R_REQUIRE(content.valid());
    auto runtime = std::make_shared<CanonicalMatchRuntime>(requested, players, content.manifest, content.content);
    auto dependencies = (runtime.get()->*canonicalRuntimeMember(CanonicalDependenciesMember{}))();
    AuthoritativeHostedMatchController controller(1, dependencies);
    std::vector<R::ParticipantState> participants;
    for (const auto &player: players) participants.push_back({player.participantId, player.participantId == 1,
        R::ConnectionState::Connected, true, {player.playerId}});
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    D6R_REQUIRE(controller.markServiceReady());
    for (const auto &player: players) D6R_REQUIRE(controller.setParticipantReady(player.participantId, true));
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
    auto *match = controller.match();
    const auto hostPointer = (runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{})).at(players[0].playerId);
    for (unsigned arrival = 4; arrival <= MaxPlayerHistory; ++arrival) {
        D6R_REQUIRE(controller.removeLifecycleParticipants({players.back().participantId}));
        players.pop_back(); participants.pop_back();
        players.push_back({arrival, arrival + 100, "Arrival " + std::to_string(arrival), 2});
        participants.push_back({arrival, false, R::ConnectionState::Connected, false, {arrival + 100}});
        D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
        D6R_REQUIRE_EQ(hostPointer, (runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{})).at(players[0].playerId));
        const auto snapshot = controller.currentSnapshot();
        D6R_REQUIRE(snapshot && R::validateCanonicalState(snapshot->state));
        D6R_REQUIRE_EQ(std::size_t(3), static_cast<std::size_t>(std::count_if(snapshot->state.players.begin(), snapshot->state.players.end(),
            [](const auto &player) { return player.lifeState != R::LifeState::Departed; })));
    }
    D6R_REQUIRE_EQ(std::size_t(3), match->admissionCapacity());
    D6R_REQUIRE_EQ(ActionResult::RejectedLimit, match->appendPlayers(1, {{999, 9999, "Overflow", 32}}));
    D6R_REQUIRE(match->admissionOpen());
    // This case isolates history retention across a completed-round transition.
    // Natural winner evaluation is covered by the mode and production-world cases.
    establishTestOutcome(*match, {}, Team::None, true);
    D6R_REQUIRE_EQ(std::uint64_t(1), match->playerStatistics().at(players.back().playerId).roundsPlayed);
    D6R_REQUIRE_EQ(ActionResult::Accepted, match->submitHostControl(1, ActionKind::AdvanceRound));
    D6R_REQUIRE(match->admissionOpen());
    D6R_REQUIRE_EQ(std::uint64_t(2), match->playerStatistics().at(players.back().playerId).roundsPlayed);
    D6R_REQUIRE_EQ(ActionResult::RejectedLimit, match->appendPlayers(1, {{999, 9999, "History full", 32}}));
}

D6R_TEST_CASE("AHM mode matrix completes with documented winner and team assignment") {
    struct Variant { Mode mode; std::uint8_t teams; bool friendlyFire; };
    const std::vector<Variant> variants = {
        {Mode::Deathmatch, 0, false}, {Mode::Predator, 0, false},
        {Mode::TeamDeathmatch, 2, false}, {Mode::TeamDeathmatch, 2, true},
        {Mode::TeamDeathmatch, 3, false}, {Mode::TeamDeathmatch, 3, true},
        {Mode::TeamDeathmatch, 4, false}, {Mode::TeamDeathmatch, 4, true}};
    for (const auto &variant: variants) {
        MatchConfig requested = config();
        requested.mode = variant.mode; requested.teamCount = variant.teams; requested.friendlyFire = variant.friendlyFire;
        auto players = roster();
        AuthoritativeMatch match;
        D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, players, manifest()).code);
        std::uint64_t sequence = 1;
        if (variant.mode == Mode::Predator) {
            const Identity predator = match.roundDecision().predatorPlayerId;
            auto target = std::find_if(players.begin(), players.end(), [&](const auto &p) { return p.playerId == predator; });
            auto source = std::find_if(players.begin(), players.end(), [&](const auto &p) { return p.playerId != predator; });
            eliminate(match, sequence, *source, *target, 4);
        } else {
            const auto &source = players.front();
            for (const auto &target: players) {
                if (target.playerId == source.playerId) continue;
                if (variant.mode == Mode::TeamDeathmatch && target.rosterOrder % variant.teams == 0) continue;
                eliminate(match, sequence, source, target);
            }
        }
        D6R_REQUIRE_EQ(MatchPhase::RoundEndActive, match.phase());
        finishDelay(match);
        D6R_REQUIRE_EQ(OutcomeCode::Completed, match.outcome().code);
        D6R_REQUIRE(match.publishedResult().has_value());
        const auto &result = *match.publishedResult();
        D6R_REQUIRE_EQ(1u, result.completedRounds);
        D6R_REQUIRE(!result.finalNoWinner);
        if (variant.mode == Mode::TeamDeathmatch) {
            D6R_REQUIRE_EQ(Team::Alpha, result.finalWinningTeam);
            D6R_REQUIRE_EQ(static_cast<std::size_t>(variant.teams), result.teams.size());
            for (const auto &row: result.players)
                D6R_REQUIRE_EQ(static_cast<Team>(row.rosterOrder % variant.teams + 1), row.team);
        }
        D6R_REQUIRE_EQ(OutcomeCode::Completed, match.shutdown().code);
        D6R_REQUIRE(match.resourcesReleased());
    }
}

D6R_TEST_CASE("AHM no-winner penalties assists friendly-fire and points are authoritative") {
    MatchConfig requested = config();
    requested.mode = Mode::TeamDeathmatch; requested.teamCount = 2; requested.friendlyFire = true;
    requested.assistance = true;
    auto players = roster();
    AuthoritativeMatch match;
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit(action(match, sequence++, 3, 103,
            ActionKind::ShotDamage, 102, 41)));
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit(action(match, sequence++, 1, 101,
            ActionKind::ShotDamage, 102, 59)));
    eliminate(match, sequence, players[0], players[2], 1); // Same-team kill: penalty.
    eliminate(match, sequence, players[0], players[3], 1);
    finishDelay(match);
    const auto &result = *match.publishedResult();
    const auto assistant = std::find_if(result.players.begin(), result.players.end(), [](const auto &row) {
        return row.playerId == 103;
    });
    D6R_REQUIRE(assistant != result.players.end());
    D6R_REQUIRE_EQ(1u, assistant->statistics.assists);
    D6R_REQUIRE_EQ(41u, assistant->statistics.assistedDamage);
    const auto teamKiller = std::find_if(result.players.begin(), result.players.end(), [](const auto &row) {
        return row.playerId == 101;
    });
    D6R_REQUIRE(teamKiller != result.players.end());
    D6R_REQUIRE_EQ(1u, teamKiller->statistics.penalties);
    D6R_REQUIRE_EQ(2u, teamKiller->statistics.kills);
    D6R_REQUIRE_EQ(1u, assistant->statistics.deaths);
    D6R_REQUIRE_EQ(0u, assistant->statistics.penalties);
    for (const auto &row: result.players)
        D6R_REQUIRE_EQ(static_cast<std::int64_t>(row.statistics.kills + row.statistics.wins
                + row.statistics.assists) - static_cast<std::int64_t>(row.statistics.penalties),
                row.statistics.totalPoints());
    D6R_REQUIRE_EQ(Team::Alpha, result.teams.front().team);

    MatchConfig noWinnerConfig = config();
    auto two = roster(2);
    CanonicalWorldSnapshot snapshot;
    snapshot.valid = true; snapshot.stateDigest = 1; snapshot.players = {{101, true, 100}, {102, true, 100}};
    MatchRuntimeDependencies dependencies;
    dependencies.worldSnapshot = [&] { return snapshot; };
    dependencies.worldTick = [&](Tick, bool) {
        snapshot.players[0].alive = false; snapshot.players[0].life = 0;
        snapshot.players[1].alive = false; snapshot.players[1].life = 0;
        snapshot.roundOver = true; ++snapshot.stateDigest;
        return true;
    };
    AuthoritativeMatch noWinner(dependencies);
    D6R_REQUIRE_EQ(OutcomeCode::None, noWinner.start(noWinnerConfig, two, manifest()).code);
    noWinner.advanceOneTick();
    finishDelay(noWinner);
    D6R_REQUIRE(noWinner.publishedResult()->finalNoWinner);
    D6R_REQUIRE(noWinner.publishedResult()->finalWinnerPlayerIds.empty());
}

D6R_TEST_CASE("AHM opponent environmental self and team deaths apply only their qualifying penalties") {
    const auto players = roster(2);
    auto complete = [&](ActionKind kind, Identity participant, Identity source, Identity target) {
        AuthoritativeMatch match;
        D6R_REQUIRE_EQ(OutcomeCode::None, match.start(config(), players, manifest()).code);
        D6R_REQUIRE_EQ(ActionResult::Accepted,
                match.submit({0, 1, participant, source, kind, target, 0, MaximumLife}));
        finishDelay(match);
        D6R_REQUIRE(match.publishedResult());
        return *match.publishedResult();
    };

    const auto opponent = complete(ActionKind::ShotDamage, 1, 101, 102);
    const auto opponentKiller = std::find_if(opponent.players.begin(), opponent.players.end(),
            [](const auto &row) { return row.playerId == 101; });
    const auto opponentVictim = std::find_if(opponent.players.begin(), opponent.players.end(),
            [](const auto &row) { return row.playerId == 102; });
    D6R_REQUIRE(opponentKiller != opponent.players.end());
    D6R_REQUIRE(opponentVictim != opponent.players.end());
    D6R_REQUIRE_EQ(1u, opponentKiller->statistics.kills);
    D6R_REQUIRE_EQ(0u, opponentKiller->statistics.penalties);
    D6R_REQUIRE_EQ(1u, opponentVictim->statistics.deaths);
    D6R_REQUIRE_EQ(0u, opponentVictim->statistics.penalties);

    const auto environmental = complete(ActionKind::EnvironmentalDamage, 2, 102, 102);
    const auto environmentalVictim = std::find_if(environmental.players.begin(), environmental.players.end(),
            [](const auto &row) { return row.playerId == 102; });
    D6R_REQUIRE(environmentalVictim != environmental.players.end());
    D6R_REQUIRE_EQ(1u, environmentalVictim->statistics.deaths);
    D6R_REQUIRE_EQ(1u, environmentalVictim->statistics.penalties);

    const auto suicide = complete(ActionKind::ShotDamage, 2, 102, 102);
    const auto selfVictim = std::find_if(suicide.players.begin(), suicide.players.end(),
            [](const auto &row) { return row.playerId == 102; });
    D6R_REQUIRE(selfVictim != suicide.players.end());
    D6R_REQUIRE_EQ(1u, selfVictim->statistics.deaths);
    D6R_REQUIRE_EQ(1u, selfVictim->statistics.penalties);
    D6R_REQUIRE_EQ(0u, selfVictim->statistics.kills);
}

D6R_TEST_CASE("AHM validates settings roster levels weapons scripts and round bounds before content") {
    const auto players = roster(2);
    MatchConfig requested = config();
    for (const std::uint8_t accepted: {std::uint8_t{1}, std::uint8_t{99}}) {
        requested.roundLimit = accepted;
        D6R_REQUIRE(validateMatchConfig(requested, players).valid);
    }
    for (const std::uint8_t rejected: {std::uint8_t{0}, std::uint8_t{100}}) {
        requested.roundLimit = rejected;
        D6R_REQUIRE(!validateMatchConfig(requested, players).valid);
    }
    requested = config(); requested.optionalScriptsEnabled = true;
    D6R_REQUIRE_EQ(std::string("optional-scripts"), validateMatchConfig(requested, players).diagnostic);
    requested = config(); requested.mode = Mode::TeamDeathmatch; requested.teamCount = 4;
    D6R_REQUIRE(validateMatchConfig(requested, players).valid); // Empty configured teams are allowed.
    auto duplicate = players; duplicate[1].playerId = duplicate[0].playerId;
    D6R_REQUIRE(!validateMatchConfig(config(), duplicate).valid);
    auto missingLevel = config(); missingLevel.fixedLevel = "levels/missing.json";
    D6R_REQUIRE_EQ(std::string("fixed-level-unavailable"), validateFrozenContent(missingLevel, manifest()).diagnostic);
    auto noWeapons = config(); noWeapons.enabledWeapons.clear();
    D6R_REQUIRE_EQ(std::string("weapons-unavailable"), validateFrozenContent(noWeapons, manifest()).diagnostic);
    auto scripted = manifest(); scripted.push_back({"profiles/p/script.lua", {}});
    std::sort(scripted.begin(), scripted.end(), [](const auto &a, const auto &b) { return a.logicalPath < b.logicalPath; });
    D6R_REQUIRE_EQ(std::string("script-content"), validateFrozenContent(config(), scripted).diagnostic);

    AuthoritativeMatch precedence;
    auto invalid = config(); invalid.roundLimit = 0; invalid.enabledWeapons.clear();
    D6R_REQUIRE_EQ(OutcomeCode::SettingsInvalid, precedence.start(invalid, players, {}).code);
    D6R_REQUIRE(!precedence.publishedResult());
}

D6R_TEST_CASE("AHM fixed shuffle random plans and every round decision replay deterministically") {
    auto run = [](LevelPlan plan) {
        MatchConfig requested = config(); requested.levelPlan = plan; requested.roundLimit = 6;
        if (plan != LevelPlan::Fixed) requested.fixedLevel.clear();
        AuthoritativeMatch match;
        auto players = roster(2);
        D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, players, manifest()).code);
        std::uint64_t sequence = 1;
        while (match.outcome().code == OutcomeCode::None) {
            if (match.phase() == MatchPhase::ActiveRound) eliminate(match, sequence, players[0], players[1]);
            else match.advanceOneTick();
        }
        D6R_REQUIRE(match.publishedResult());
        return *match.publishedResult();
    };
    for (LevelPlan plan: {LevelPlan::Fixed, LevelPlan::ShuffleAll, LevelPlan::Random}) {
        const auto first = run(plan), second = run(plan);
        D6R_REQUIRE_EQ(*serializeSessionResult(first), *serializeSessionResult(second));
        for (const auto &round: first.rounds)
            D6R_REQUIRE(std::find(first.config.playableLevels.begin(), first.config.playableLevels.end(), round.level)
                        != first.config.playableLevels.end());
    }
    const auto fixed = run(LevelPlan::Fixed);
    for (const auto &round: fixed.rounds) D6R_REQUIRE_EQ(std::string("levels/a.json"), round.level);
    const auto shuffled = run(LevelPlan::ShuffleAll);
    D6R_REQUIRE_EQ(shuffled.rounds[0].level, shuffled.rounds[3].level);
    D6R_REQUIRE_EQ(shuffled.rounds[1].level, shuffled.rounds[4].level);
    D6R_REQUIRE_EQ(shuffled.rounds[2].level, shuffled.rounds[5].level);
    D6R_REQUIRE(shuffled.rounds[0].level != shuffled.rounds[1].level);
    D6R_REQUIRE(shuffled.rounds[0].level != shuffled.rounds[2].level);
    D6R_REQUIRE(shuffled.rounds[1].level != shuffled.rounds[2].level);

    for (const LevelPlan plan: {LevelPlan::Fixed, LevelPlan::ShuffleAll, LevelPlan::Random}) {
        MatchConfig subset = config();
        subset.levelPlan = plan;
        subset.playableLevels = {"levels/a.json", "levels/b.json"};
        if (plan != LevelPlan::Fixed) subset.fixedLevel.clear();
        D6R_REQUIRE_EQ(std::string("playable-level-set"), validateFrozenContent(subset, manifest()).diagnostic);
    }
}

D6R_TEST_CASE("AHM departure preserves roster-derived team identity across rounds") {
    MatchConfig requested = config();
    requested.mode = Mode::TeamDeathmatch;
    requested.teamCount = 2;
    requested.roundLimit = 2;
    auto players = roster();
    AuthoritativeMatch match;
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;

    eliminate(match, sequence, players[0], players[1]);
    eliminate(match, sequence, players[0], players[3]);
    finishDelay(match);
    D6R_REQUIRE_EQ(MatchPhase::ActiveRound, match.phase());
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit(action(match, sequence++, 1, 0,
            ActionKind::RemovePlayer, players[1].playerId)));
    eliminate(match, sequence, players[0], players[3]);
    finishDelay(match);

    D6R_REQUIRE(match.publishedResult());
    const auto &result = *match.publishedResult();
    D6R_REQUIRE_EQ(2u, result.completedRounds);
    D6R_REQUIRE_EQ(2u, result.rounds.size());
    for (const auto &round: result.rounds)
        D6R_REQUIRE_EQ(std::vector<Identity>({101, 102, 103, 104}), round.rosterOrder);
    const auto departed = std::find_if(result.players.begin(), result.players.end(), [](const auto &row) {
        return row.playerId == 102;
    });
    D6R_REQUIRE(departed != result.players.end());
    D6R_REQUIRE(departed->departed);
    D6R_REQUIRE_EQ(Team::Bravo, departed->team);
    D6R_REQUIRE_EQ(1u, departed->rosterOrder);
    D6R_REQUIRE_EQ(2u, departed->rounds.size());
    D6R_REQUIRE_EQ(2u, result.teams.size());
}

D6R_TEST_CASE("AHM strict tick ordering ownership values bounds and advancement authority") {
    AuthoritativeMatch match;
    auto players = roster(2);
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(config(), players, manifest()).code);
    D6R_REQUIRE_EQ(ActionResult::RejectedOrder, match.submit({1, 1, 1, 101, ActionKind::PlayerInput, 0, MoveLeft, 0}));
    D6R_REQUIRE_EQ(ActionResult::RejectedOrder, match.submit({0, 0, 1, 101, ActionKind::PlayerInput, 0, MoveLeft, 0}));
    D6R_REQUIRE_EQ(ActionResult::RejectedAuthority, match.submit({0, 1, 2, 101, ActionKind::PlayerInput, 0, MoveLeft, 0}));
    D6R_REQUIRE_EQ(ActionResult::RejectedValue, match.submit({0, 1, 1, 101, ActionKind::PlayerInput, 0, 1u << 20u, 0}));
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit({0, 1, 1, 101, ActionKind::PlayerInput, 0, MoveLeft, 0}));
    D6R_REQUIRE_EQ(ActionResult::RejectedOrder, match.submit({0, 1, 1, 101, ActionKind::PlayerInput, 0, MoveRight, 0}));
    D6R_REQUIRE_EQ(ActionResult::RejectedValue, match.submit({0, 2, 1, 101, ActionKind::PlayerInput, 0, MoveRight, 0}));
    D6R_REQUIRE_EQ(ActionResult::RejectedAuthority, match.submit({0, 2, 2, 0, ActionKind::AdvanceRound, 0, 0, 0}));
    D6R_REQUIRE_EQ(ActionResult::RejectedPhase, match.submit({0, 2, 1, 0, ActionKind::AdvanceRound, 0, 0, 0}));
}

D6R_TEST_CASE("AHM unauthorized and malformed floods cannot progress fail or count as accepted") {
    AuthoritativeMatch match;
    const auto players = roster(2);
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(config(), players, manifest()).code);
    const Tick initialTick = match.currentTick();
    const MatchPhase initialPhase = match.phase();

    for (std::uint64_t sequence = 1; sequence <= 65; ++sequence)
        D6R_REQUIRE_EQ(ActionResult::RejectedAuthority,
                match.submit({initialTick, sequence, 2, 0, ActionKind::AdvanceRound, 0, 0, 0}));
    for (std::uint64_t sequence = 1; sequence <= 65; ++sequence)
        D6R_REQUIRE_EQ(ActionResult::RejectedValue,
                match.submit({initialTick, sequence, 2, 102, ActionKind::PlayerInput, 0, 1u << 20u, 0}));

    D6R_REQUIRE_EQ(initialTick, match.currentTick());
    D6R_REQUIRE_EQ(initialPhase, match.phase());
    D6R_REQUIRE_EQ(OutcomeCode::None, match.outcome().code);
    D6R_REQUIRE(!match.publishedResult());
    D6R_REQUIRE_EQ(UINT64_C(0), match.acceptedActionCount());
    D6R_REQUIRE_EQ(UINT64_C(130), match.rejectedActionCount());
    D6R_REQUIRE_EQ(ActionResult::Accepted,
            match.submit({initialTick, 1, 2, 102, ActionKind::PlayerInput, 0, MoveLeft, 0}));
    D6R_REQUIRE_EQ(UINT64_C(1), match.acceptedActionCount());
}

D6R_TEST_CASE("AHM sequence maxima remain per owner and cannot block host End") {
    AuthoritativeMatch match;
    const auto players = roster(2);
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(config(), players, manifest()).code);
    const auto maximum = std::numeric_limits<std::uint64_t>::max();

    D6R_REQUIRE_EQ(ActionResult::Accepted,
            match.submit({0, maximum, 2, 102, ActionKind::PlayerInput, 0, MoveLeft, 0}));
    D6R_REQUIRE_EQ(ActionResult::Accepted,
            match.submit({0, 1, 1, 101, ActionKind::PlayerInput, 0, MoveRight, 0}));
    D6R_REQUIRE_EQ(ActionResult::RejectedOrder,
            match.submit({0, 1, 2, 102, ActionKind::PlayerInput, 0, MoveRight, 0}));
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.submitHostControl(1, ActionKind::EndSession));

    D6R_REQUIRE_EQ(OutcomeCode::EndedIntentionally, match.outcome().code);
    D6R_REQUIRE_EQ(UINT64_C(3), match.acceptedActionCount());
    D6R_REQUIRE_EQ(UINT64_C(1), match.rejectedActionCount());
    D6R_REQUIRE(!match.publishedResult());
}

D6R_TEST_CASE("AHM round-end boundaries update exactly one second then freeze five seconds") {
    std::vector<bool> simulated;
    MatchRuntimeDependencies dependencies;
    dependencies.worldTick = [&](Tick, bool simulate) { simulated.push_back(simulate); return true; };
    AuthoritativeMatch match(dependencies);
    auto players = roster(2);
    MatchConfig requested = config(); requested.roundLimit = 3;
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    eliminate(match, sequence, players[0], players[1]);
    for (std::uint32_t i = 0; i < RoundEndActiveTicks - 1; ++i) {
        match.advanceOneTick(); D6R_REQUIRE_EQ(MatchPhase::RoundEndActive, match.phase());
    }
    match.advanceOneTick();
    D6R_REQUIRE_EQ(MatchPhase::RoundEndFrozen, match.phase());
    D6R_REQUIRE_EQ(static_cast<std::size_t>(RoundEndActiveTicks), simulated.size());
    for (std::uint32_t i = RoundEndActiveTicks; i < RoundEndTotalTicks - 1; ++i) match.advanceOneTick();
    D6R_REQUIRE_EQ(MatchPhase::RoundEndFrozen, match.phase());
    match.advanceOneTick();
    D6R_REQUIRE_EQ(MatchPhase::ActiveRound, match.phase());

    eliminate(match, sequence, players[0], players[1]);
    D6R_REQUIRE_EQ(ActionResult::RejectedAuthority, match.submit(action(match, sequence++, 2, 0, ActionKind::AdvanceRound)));
    D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit(action(match, sequence++, 1, 0, ActionKind::AdvanceRound)));
    D6R_REQUIRE_EQ(MatchPhase::ActiveRound, match.phase());

    eliminate(match, sequence, players[0], players[1]);
    D6R_REQUIRE_EQ(MatchPhase::RoundEndActive, match.phase());
    D6R_REQUIRE_EQ(ActionResult::RejectedPhase, match.submitHostControl(1, ActionKind::AdvanceRound));
    for (unsigned i = 0; i < RoundEndActiveTicks; ++i) D6R_REQUIRE(match.advanceOneTick());
    D6R_REQUIRE_EQ(MatchPhase::RoundEndFrozen, match.phase());
    D6R_REQUIRE_EQ(ActionResult::RejectedPhase, match.submitHostControl(1, ActionKind::AdvanceRound));
    for (unsigned i = RoundEndActiveTicks; i < RoundEndTotalTicks - 1; ++i) D6R_REQUIRE(match.advanceOneTick());
    D6R_REQUIRE_EQ(MatchPhase::RoundEndFrozen, match.phase());
    D6R_REQUIRE(!match.publishedResult());
    D6R_REQUIRE(match.advanceOneTick());
    D6R_REQUIRE_EQ(MatchPhase::Completed, match.phase());
    D6R_REQUIRE(match.publishedResult() && match.publishedResult()->completedRounds == 3);
}

D6R_TEST_CASE(Duel6::Test::ProjectileFrameProducer) {
    // Temporary frozen content gives a long unobstructed shot path. No pose,
    // projectile, animation frame or outcome is injected into production.
    const auto root = std::filesystem::temp_directory_path() / ("duel6r-projectile-frames-"
            + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    D6R_REQUIRE(std::filesystem::create_directory(root));
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
    } cleanup{root};
    std::filesystem::create_directory(root / "data");
    std::filesystem::create_directory(root / "levels");
    std::filesystem::copy_file("data/blocks.json", root / "data/blocks.json");
    {
        std::ofstream configFile(root / "data/config.script");
        for (unsigned index = 0; index < 17; ++index)
            configFile << "gun " << index << ' ' << (index == 7 ? "true" : "false") << '\n';
        configFile << "start_ammo_range 30 30\n";
        std::ofstream level(root / "levels/projectile-frames.json");
        level << "{\"width\":120,\"height\":16,\"blocks\":[";
        for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 120; ++x) {
            if (x || y) level << ',';
            level << ((x == 0 || x == 119 || y == 0 || y == 15) ? 1 : 0);
        }
        level << "],\"elevators\":[]}";
        D6R_REQUIRE(configFile.good() && level.good());
    }
    const auto content = Duel6::Network::CompatibilityManifestBuilder(root.string(), {}).build();
    D6R_REQUIRE(content.valid());
    std::vector<Duel6::Test::CanonicalMotionSample> samples;
    for (const Tick creationDelay : {Tick{17}, Tick{137}}) {
        MatchConfig requested;
        requested.seed = 424242; requested.hostParticipantId = 1; requested.roundLimit = 1;
        requested.levelPlan = LevelPlan::Fixed;
        requested.fixedLevel = "levels/projectile-frames.json";
        requested.playableLevels = {requested.fixedLevel};
        requested.enabledWeapons = {"triton"}; requested.fixedStartingWeapon = "triton";
        requested.startingAmmoMinimum = 30; requested.startingAmmoMaximum = 30;
        requested.compactSpawnLayout = true; requested.quickLiquid = false;
        const auto players = roster(2);
        AuthoritativeHostedMatchController controller(1,
                CanonicalMatchRuntime::createDependencies(requested, players, content));
        D6R_REQUIRE(controller.initializeReplication({{1, true, R::ConnectionState::Connected, true, {101}},
                {2, false, R::ConnectionState::Connected, true, {102}}}, players, requested));
        D6R_REQUIRE(controller.markServiceReady());
        D6R_REQUIRE(controller.setParticipantReady(1, true));
        D6R_REQUIRE(controller.setParticipantReady(2, true));
        D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
        for (Tick tick = 0; tick < creationDelay; ++tick) D6R_REQUIRE(controller.advanceOneTick());
        auto &match = *controller.match();
        const auto &poses = match.canonicalWorldSnapshot()->players;
        const auto shooter = *std::max_element(poses.begin(), poses.end(),
                [](const auto &left, const auto &right) { return left.positionX < right.positionX; });
        const auto owner = std::find_if(players.begin(), players.end(), [&](const auto &player) {
            return player.playerId == shooter.playerId;
        });
        D6R_REQUIRE(owner != players.end());
        std::uint64_t sequence = 1;
        const auto input = [&](std::uint32_t mask) {
            D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit({match.currentTick(), sequence++,
                    owner->participantId, shooter.playerId, ActionKind::PlayerInput, 0, mask, 0}));
        };
        input(MoveRight); D6R_REQUIRE(controller.advanceOneTick());
        input(Shoot); D6R_REQUIRE(controller.advanceOneTick());
        const auto selectedWeapon = std::find_if(Duel6::Weapon::values().begin(), Duel6::Weapon::values().end(),
                [](const auto &value) { return value.getName() == "triton"; });
        D6R_REQUIRE(selectedWeapon != Duel6::Weapon::values().end());
        const auto &weapon = *selectedWeapon;
        Duel6::Sprite reference(weapon.getNetworkProjectileVisual().animation, Duel6::Texture{});
        reference.update(1.0f / 60.0f); // World updates a new shot's sprite on its creation tick.
        unsigned elapsed = 1;
        input(0);
        for (const unsigned age : {1u, 8u, 16u, 64u}) {
            while (elapsed < age) {
                D6R_REQUIRE(controller.advanceOneTick());
                reference.update(1.0f / 60.0f);
                ++elapsed;
            }
            const auto &projectiles = match.canonicalWorldSnapshot()->projectiles;
            D6R_REQUIRE_EQ(1u, projectiles.size());
            D6R_REQUIRE_EQ(static_cast<std::int64_t>(reference.getFrame()), projectiles.front().primaryValue);
            D6R_REQUIRE(controller.captureReplication());
            const auto full = controller.currentSnapshot();
            D6R_REQUIRE(full);
            const auto shot = std::find_if(full->state.entities.begin(), full->state.entities.end(),
                    [](const auto &entity) { return entity.kind == R::EntityKind::Projectile; });
            D6R_REQUIRE(shot != full->state.entities.end());
            D6R_REQUIRE_EQ(projectiles.front().primaryValue, shot->primaryValue);
            D6R_REQUIRE_EQ(age == 8 ? 2 : age == 16 ? 4 : 0, shot->primaryValue);
            samples.push_back({std::to_string(creationDelay) + "-" + std::to_string(age), *full});
        }
    }
    for (unsigned index = 0; index < 4; ++index) {
        D6R_REQUIRE(samples[index].snapshot.state.phaseTime != samples[index + 4].snapshot.state.phaseTime);
        const auto frame = [](const auto &sample) {
            const auto found = std::find_if(sample.snapshot.state.entities.begin(), sample.snapshot.state.entities.end(),
                    [](const auto &entity) { return entity.kind == R::EntityKind::Projectile; });
            D6R_REQUIRE(found != sample.snapshot.state.entities.end());
            return found->primaryValue;
        };
        D6R_REQUIRE_EQ(frame(samples[index]), frame(samples[index + 4]));
    }
    if (const char *path = std::getenv("D6R_PROJECTILE_FRAME_TRACE"))
        Duel6::Test::writeCanonicalMotionTrace(path, samples);
}

D6R_TEST_CASE(Duel6::Test::CanonicalMotionProducer) {
    // Seeded, shipped-resource fixture; no positions, velocities, water heights,
    // timers, or snapshots are injected. Only real player inputs and ticks drive it.
    ProductionCanonicalFixture fixture(1, 2, true);
    auto &match = *fixture.controller.match();
    std::vector<Duel6::Test::CanonicalMotionSample> samples;
    const auto snapshot = [&] {
        D6R_REQUIRE(fixture.controller.captureReplication());
        const auto full = fixture.controller.currentSnapshot();
        D6R_REQUIRE(full.has_value());
        D6R_REQUIRE(full->state.phase == R::Phase::ActiveRound);
        return *full;
    };
    const auto player = [](const R::FullSnapshot &full) -> const R::PlayerState & {
        const auto found = std::find_if(full.state.players.begin(), full.state.players.end(),
                [](const auto &value) { return value.playerId == 101; });
        D6R_REQUIRE(found != full.state.players.end());
        D6R_REQUIRE(found->lifeState == R::LifeState::Alive);
        return *found;
    };
    const auto waterHeight = [](const R::FullSnapshot &full) {
        const auto found = std::find_if(full.state.entities.begin(), full.state.entities.end(),
                [](const auto &value) { return value.kind == R::EntityKind::Water; });
        D6R_REQUIRE(found != full.state.entities.end());
        return found->primaryValue;
    };
    const auto input = [&](std::uint32_t mask) {
        D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit({match.currentTick(), fixture.sequence++,
                1, 101, ActionKind::PlayerInput, 0, mask, 0}));
    };
    const auto tick = [&] {
        D6R_REQUIRE(fixture.controller.advanceOneTick());
        return snapshot();
    };
    const auto initial = snapshot();
    auto before = tick();
    input(MoveRight);
    auto after = tick();
    for (unsigned i = 0; i < 20 && player(after).positionX <= player(before).positionX; ++i) after = tick();
    D6R_REQUIRE(player(after).positionX > player(before).positionX);
    D6R_REQUIRE_EQ(std::uint32_t(MoveRight), player(after).actionMask);
    samples.push_back({"right-before", before});
    samples.push_back({"right-after", after});

    input(0);
    before = tick();
    for (unsigned i = 0; i < 90 && player(before).velocityY != 0; ++i) before = tick();
    D6R_REQUIRE_EQ(0, player(before).velocityY);
    input(Jump);
    after = tick();
    for (unsigned i = 0; i < 10 && player(after).positionY <= player(before).positionY; ++i) after = tick();
    D6R_REQUIRE(player(after).positionY > player(before).positionY);
    D6R_REQUIRE(player(after).velocityY > 0);
    D6R_REQUIRE_EQ(std::uint32_t(Jump), player(after).actionMask);
    samples.push_back({"jump-before", before});
    samples.push_back({"jump-after", after});

    input(0); // Release, then let gravity (not an injected pose) produce descent.
    bool fell = false;
    for (unsigned i = 0; i < 120; ++i) {
        before = after;
        after = tick();
        if (player(after).positionY < player(before).positionY && player(after).velocityY < 0) {
            fell = true;
            break;
        }
    }
    D6R_REQUIRE(fell);
    D6R_REQUIRE_EQ(0u, player(after).actionMask);
    samples.push_back({"fall-before", before});
    samples.push_back({"fall-after", after});

    // Quick Liquid starts sudden death through the normal ruleset. Advance the
    // production timer until its first raise, preserving the adjacent snapshots.
    D6R_REQUIRE_EQ(waterHeight(initial), waterHeight(after));
    bool rose = false;
    for (unsigned i = 0; i < 600; ++i) {
        before = after;
        after = tick();
        if (waterHeight(after) > waterHeight(before)) { rose = true; break; }
    }
    D6R_REQUIRE(rose);
    D6R_REQUIRE_EQ(waterHeight(before) + 1, waterHeight(after));
    D6R_REQUIRE(after.state.phaseTime > before.state.phaseTime);
    samples.push_back({"water-before", before});
    samples.push_back({"water-after", after});
    if (const auto *path = std::getenv("D6R_CANONICAL_MOTION_TRACE"))
        Duel6::Test::writeCanonicalMotionTrace(path, samples);
}

D6R_TEST_CASE("PR83 real canonical round-end active world consumes survivor press and release before freeze") {
    ProductionCanonicalFixture fixture(1);
    for (unsigned tick = 0; tick < 20000
            && fixture.controller.match()->phase() == MatchPhase::ActiveRound; ++tick)
        D6R_REQUIRE(fixture.driveOneTick());
    auto *match = fixture.controller.match();
    D6R_REQUIRE(match && match->phase() == MatchPhase::RoundEndActive);
    const auto *world = match->canonicalWorldSnapshot();
    D6R_REQUIRE(world != nullptr);
    const auto survivor = std::find_if(world->players.begin(), world->players.end(),
            [](const auto &player) { return player.alive; });
    D6R_REQUIRE(survivor != world->players.end());
    const auto id = survivor->playerId;
    const auto owner = std::find_if(fixture.players.begin(), fixture.players.end(),
            [id](const auto &player) { return player.playerId == id; });
    D6R_REQUIRE(owner != fixture.players.end());
    for (const std::uint32_t mask : {std::uint32_t(MoveRight | Shoot), std::uint32_t(0), std::uint32_t(MoveLeft)}) {
        D6R_REQUIRE_EQ(ActionResult::Accepted, match->submit({match->currentTick(), fixture.sequence++,
                owner->participantId, id, ActionKind::PlayerInput, 0, mask, 0}));
        D6R_REQUIRE(fixture.controller.advanceOneTick());
        world = match->canonicalWorldSnapshot();
        D6R_REQUIRE(world != nullptr);
        const auto current = std::find_if(world->players.begin(), world->players.end(),
                [id](const auto &player) { return player.playerId == id; });
        D6R_REQUIRE(current != world->players.end());
        D6R_REQUIRE_EQ(mask, current->actionMask);
        D6R_REQUIRE(match->phase() == MatchPhase::RoundEndActive);
    }
    for (unsigned ticks = 0; ticks < RoundEndActiveTicks && match->phase() == MatchPhase::RoundEndActive; ++ticks)
        D6R_REQUIRE(fixture.controller.advanceOneTick());
    D6R_REQUIRE(match->phase() == MatchPhase::RoundEndFrozen);
    D6R_REQUIRE_EQ(ActionResult::RejectedPhase, match->submit({match->currentTick(), fixture.sequence++,
            owner->participantId, id, ActionKind::PlayerInput, 0, Shoot, 0}));
}

D6R_TEST_CASE("PR83 capture real Invisibility producer stays drawable and restores normal or Predator alpha on expiry") {
    for (const Mode mode : {Mode::Deathmatch, Mode::Predator}) {
        ProductionCanonicalResourceRoot resources;
        auto requested = ProductionCanonicalFixture::canonicalConfig(1, resources.path());
        requested.mode = mode;
        const auto players = roster(3);
        const auto content = Duel6::Network::CompatibilityManifestBuilder(resources.path(), {}).build();
        D6R_REQUIRE(content.valid());
        auto runtime = std::make_shared<CanonicalMatchRuntime>(requested, players, content.manifest, content.content);
        const auto dependencies = (runtime.get()->*canonicalRuntimeMember(CanonicalDependenciesMember{}))();
        AuthoritativeMatch match(dependencies);
        D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, players, content.manifest).code);
        AuthoritativeReplication replication(91);
        D6R_REQUIRE(replication.setLobby(1, {{1, true, R::ConnectionState::Connected, true, {101}},
                {2, false, R::ConnectionState::Connected, true, {102}},
                {3, false, R::ConnectionState::Connected, true, {103}}}, players, requested));
        D6R_REQUIRE(replication.beginMatch(match));
        R::ReplicatedState liveClient;
        D6R_REQUIRE(liveClient.apply(*replication.fullSnapshot()) == R::ApplyResult::Applied);
        const auto publish = [&] {
            const auto update = replication.capture(match);
            D6R_REQUIRE(update.has_value());
            const auto decoded = R::deserializeReplicationFrame(R::serializeReplicationUpdate(*update));
            D6R_REQUIRE(decoded && decoded->update);
            D6R_REQUIRE(liveClient.apply(*decoded->update) == R::ApplyResult::Applied);
        };
        const Identity selected = mode == Mode::Predator ? match.roundDecision().predatorPlayerId : 101;
        const std::uint8_t ordinaryAlpha = mode == Mode::Predator ? 25 : 255;
        const auto verify = [&](std::uint8_t alpha, bool bonus) {
            const auto source = dependencies.worldSnapshot();
            D6R_REQUIRE(source.valid);
            const auto produced = std::find_if(source.players.begin(), source.players.end(),
                    [selected](const auto &player) { return player.playerId == selected; });
            D6R_REQUIRE(produced != source.players.end());
            D6R_REQUIRE(produced->visible);
            D6R_REQUIRE_EQ(alpha, produced->presentationAlpha);
            D6R_REQUIRE_EQ(bonus, produced->timedBonus == "invisibility" && produced->bonusRemaining > 0);
            const auto full = replication.fullSnapshot();
            D6R_REQUIRE(full.has_value());
            const auto decoded = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(*full));
            D6R_REQUIRE(decoded && decoded->snapshot);
            R::ReplicatedState client;
            D6R_REQUIRE(client.apply(*decoded->snapshot) == R::ApplyResult::Applied);
            const auto &remote = client.state()->players;
            const auto restored = std::find_if(remote.begin(), remote.end(),
                    [selected](const auto &player) { return player.playerId == selected; });
            D6R_REQUIRE(restored != remote.end() && restored->visible);
            D6R_REQUIRE_EQ(alpha, restored->presentationAlpha);
            D6R_REQUIRE_EQ(bonus, restored->activeBonus == "invisibility" && restored->bonusRemaining > 0);
            const auto &live = liveClient.state()->players;
            const auto updated = std::find_if(live.begin(), live.end(),
                    [selected](const auto &player) { return player.playerId == selected; });
            D6R_REQUIRE(updated != live.end() && updated->visible);
            D6R_REQUIRE_EQ(alpha, updated->presentationAlpha);
            D6R_REQUIRE_EQ(bonus, updated->activeBonus == "invisibility" && updated->bonusRemaining > 0);
        };
        verify(ordinaryAlpha, false);
        // Inject only the pickup award using the real Player bonus API. Expiry,
        // production snapshot construction, replication and decoding are real.
        (runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{})).at(selected)->setBonus(
                Duel6::BonusType::INVISIBILITY, 1);
        match.advanceOneTick(); publish();
        verify(51, true);
        for (unsigned tick = 0; tick < 70; ++tick) match.advanceOneTick();
        publish();
        verify(ordinaryAlpha, false);
    }
}

D6R_TEST_CASE("AHM terminal results are atomic and cleanup controls exit meaning") {
    auto players = roster(2);
    AuthoritativeMatch interrupted;
    D6R_REQUIRE_EQ(OutcomeCode::None, interrupted.start(config(), players, manifest()).code);
    D6R_REQUIRE_EQ(ActionResult::Accepted, interrupted.submit({0, 1, 1, 0, ActionKind::RemovePlayer, 102, 0, 0}));
    D6R_REQUIRE_EQ(OutcomeCode::None, interrupted.outcome().code);
    std::uint64_t sequence = 2;
    completeSoloRounds(interrupted, sequence);
    D6R_REQUIRE_EQ(OutcomeCode::Completed, interrupted.outcome().code);
    D6R_REQUIRE_EQ(0, interrupted.outcome().exitStatus);
    D6R_REQUIRE(interrupted.publishedResult()->finalNoWinner);
    D6R_REQUIRE_EQ(1u, interrupted.publishedResult()->completedRounds);

    AuthoritativeMatch ended;
    D6R_REQUIRE_EQ(OutcomeCode::None, ended.start(config(), players, manifest()).code);
    D6R_REQUIRE_EQ(ActionResult::RejectedAuthority, ended.submit({0, 1, 2, 0, ActionKind::EndSession, 0, 0, 0}));
    D6R_REQUIRE_EQ(ActionResult::Accepted, ended.submit({0, 1, 1, 0, ActionKind::EndSession, 0, 0, 0}));
    D6R_REQUIRE(!ended.publishedResult());
    D6R_REQUIRE_EQ(0, ended.shutdown().exitStatus);

    MatchRuntimeDependencies badCleanup; badCleanup.cleanup = [] { return false; };
    AuthoritativeMatch cleanup(badCleanup);
    D6R_REQUIRE_EQ(OutcomeCode::None, cleanup.start(config(), players, manifest()).code);
    D6R_REQUIRE_EQ(ActionResult::Accepted, cleanup.submit({0, 1, 1, 0, ActionKind::EndSession, 0, 0, 0}));
    D6R_REQUIRE_EQ(OutcomeCode::ShutdownFailed, cleanup.shutdown().code);
    D6R_REQUIRE_EQ(4, cleanup.outcome().exitStatus);
    D6R_REQUIRE(!cleanup.resourcesReleased());
    D6R_REQUIRE(!cleanup.publishedResult());

    AuthoritativeMatch failed;
    D6R_REQUIRE_EQ(OutcomeCode::None, failed.start(config(), players, manifest()).code);
    D6R_REQUIRE_EQ(ActionResult::RuntimeFailed, failed.submit({0, 1, 1, 0, ActionKind::RuntimeFailure, 0, 0, 0}));
    D6R_REQUIRE_EQ(3, failed.outcome().exitStatus);
    D6R_REQUIRE(!failed.publishedResult());
}

D6R_TEST_CASE("REP-017 NET-AC-018 completed hosted match publishes final summary then cleared-readiness lobby and clears result on new match") {
    auto requested = config();
    const auto players = roster(2);
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    AuthoritativeHostedMatchController controller(1);
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> payloads;
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        payloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    eliminate(*controller.match(), sequence, players[0], players[1]);
    finishDelay(*controller.match());
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE(controller.returnToLobby(1));
    D6R_REQUIRE(controller.currentSessionResult().has_value());
    D6R_REQUIRE(controller.currentSessionResult()->state == ResultState::Completed);

    const auto resultStates = deliveredStates(payloads);
    const auto *finalSummary = lastPhase(resultStates, R::Phase::FinalSummary);
    const auto *followingLobby = lastPhase(resultStates, R::Phase::Lobby);
    const bool finalRetained = finalSummary && finalSummary->result.available
                               && finalSummary->result.state == "Completed"
                               && finalSummary->score.winner.winnerPlayerIds == std::vector<R::Identity>{101};
    const bool lobbyRetained = followingLobby && followingLobby->result.available
                               && followingLobby->result.state == "Completed"
                               && followingLobby->score.winner.winnerPlayerIds == std::vector<R::Identity>{101};
    const std::string lifecycle = "final=" + std::string(finalRetained ? "true" : "false")
            + ";lobby=" + (lobbyRetained ? "true" : "false")
            + ";stage-lobby=" + (controller.stage() == HostedMatchStage::Lobby ? "true" : "false")
            + ";ready-cleared=" + (!controller.participantReady(1) && !controller.participantReady(2)
                                      ? "true" : "false");
    D6R_REQUIRE_EQ(std::string("final=true;lobby=true;stage-lobby=true;ready-cleared=true"), lifecycle);

    D6R_REQUIRE(controller.setParticipantReady(1, true));
    D6R_REQUIRE_EQ(OutcomeCode::SettingsInvalid, controller.start(requested, players, manifest()).code);
    D6R_REQUIRE(controller.currentSessionResult().has_value());
    D6R_REQUIRE(controller.retainsCompletedResult());
    std::vector<std::vector<std::uint8_t>> rejectedStartPayloads;
    D6R_REQUIRE(controller.restoreReplication(2, [&](auto payload) {
        rejectedStartPayloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    const auto rejectedStartStates = deliveredStates(rejectedStartPayloads);
    D6R_REQUIRE(!rejectedStartStates.empty());
    D6R_REQUIRE(rejectedStartStates.back().result.available);
    D6R_REQUIRE_EQ(std::string("Completed"), rejectedStartStates.back().result.state);

    D6R_REQUIRE(controller.setParticipantReady(1, true));
    D6R_REQUIRE(controller.setParticipantReady(2, true));
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    const auto newMatchStates = deliveredStates(payloads);
    const auto *newMatch = lastPhase(newMatchStates, R::Phase::ActiveRound);
    D6R_REQUIRE(newMatch != nullptr);
    D6R_REQUIRE(!newMatch->result.available);
    D6R_REQUIRE(newMatch->result.serialized.empty());
    D6R_REQUIRE(newMatch->matchId != finalSummary->matchId);
    D6R_REQUIRE(!controller.currentSessionResult().has_value());
}

D6R_TEST_CASE("NET-SOLO removal to one completes normal rounds before cleared-readiness following lobby") {
    auto requested = config();
    requested.roundLimit = 3;
    const auto players = roster(2);
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    AuthoritativeHostedMatchController controller(1);
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> payloads;
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        payloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    eliminate(*controller.match(), sequence, players[0], players[1]);
    finishDelay(*controller.match());
    D6R_REQUIRE_EQ(ActionResult::Accepted,
            controller.match()->submit(action(*controller.match(), sequence++, 1, 0,
                                               ActionKind::RemovePlayer, 102)));
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.match()->outcome().code);
    completeSoloRounds(*controller.match(), sequence);
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE(controller.returnToLobby(1));
    D6R_REQUIRE(controller.currentSessionResult().has_value());
    D6R_REQUIRE(controller.currentSessionResult()->state == ResultState::Completed);
    D6R_REQUIRE(controller.currentSessionResult()->finalNoWinner);

    const auto states = deliveredStates(payloads);
    const auto *followingLobby = lastPhase(states, R::Phase::Lobby);
    D6R_REQUIRE(followingLobby != nullptr);
    const bool retained = followingLobby->result.available
                           && followingLobby->result.state == "Completed"
                           && followingLobby->score.winner.noWinner
                           && followingLobby->completedRounds == 3
                           && followingLobby->round
                           && followingLobby->round->outcome.noWinner;
    const bool replicatedReadinessCleared = std::all_of(
            followingLobby->participants.begin(), followingLobby->participants.end(),
            [](const auto &participant) { return !participant.ready; });
    const std::string lifecycle = "retained=" + std::string(retained ? "true" : "false")
            + ";stage-lobby=" + (controller.stage() == HostedMatchStage::Lobby ? "true" : "false")
            + ";controller-ready-cleared="
            + (!controller.participantReady(1) && !controller.participantReady(2) ? "true" : "false")
            + ";replicated-ready-cleared=" + (replicatedReadinessCleared ? "true" : "false");
    D6R_REQUIRE_EQ(std::string(
            "retained=true;stage-lobby=true;controller-ready-cleared=true;replicated-ready-cleared=true"), lifecycle);
}

D6R_TEST_CASE("REP-017 NET-AC-018 completed following lobby permits reconnect and admission while retaining result then resets a fresh match") {
    auto requested = config();
    auto players = roster(2);
    auto participants = std::vector<R::ParticipantState>{
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    AuthoritativeHostedMatchController controller(1);
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> hostPayloads;
    std::vector<std::vector<std::uint8_t>> guestPayloads;
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        hostPayloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.restoreReplication(2, [&](auto payload) {
        guestPayloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    eliminate(*controller.match(), sequence, players[0], players[1]);
    finishDelay(*controller.match());
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE(controller.returnToLobby(1));
    D6R_REQUIRE_EQ(HostedMatchStage::Lobby, controller.stage());

    controller.disconnectReplication(2);
    D6R_REQUIRE(controller.updateReplicationConnection(2, R::ConnectionState::Reconnecting));
    D6R_REQUIRE(controller.restoreReplication(2, [&](auto payload) {
        guestPayloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.updateReplicationConnection(2, R::ConnectionState::Connected));

    participants[0].ready = false;
    participants[1].ready = false;
    participants.push_back({3, false, R::ConnectionState::Connected, false, {103}});
    players.push_back({3, 103, "Player 3", 2});
    D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> admittedPayloads;
    D6R_REQUIRE(controller.restoreReplication(3, [&](auto payload) {
        admittedPayloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));

    const auto retainedStates = deliveredStates(admittedPayloads);
    D6R_REQUIRE(!retainedStates.empty());
    const auto &retained = retainedStates.back();
    D6R_REQUIRE(retained.phase == R::Phase::Lobby);
    D6R_REQUIRE(retained.result.available && retained.result.state == "Completed");
    D6R_REQUIRE_EQ(3u, retained.participants.size());
    D6R_REQUIRE(std::all_of(retained.participants.begin(), retained.participants.end(),
                            [](const auto &participant) { return !participant.ready; }));

    for (const Identity participant: {Identity{1}, Identity{2}, Identity{3}})
        D6R_REQUIRE(controller.setParticipantReady(participant, true));
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    const auto nextStates = deliveredStates(hostPayloads);
    const auto *fresh = lastPhase(nextStates, R::Phase::ActiveRound);
    D6R_REQUIRE(fresh != nullptr);
    D6R_REQUIRE(!fresh->result.available && fresh->result.serialized.empty());
    D6R_REQUIRE(fresh->matchId != retained.matchId);
}

D6R_TEST_CASE("NET-SOLO completed solo-continuation lobby permits reconnect and admission then resets a fresh match") {
    auto requested = config();
    requested.roundLimit = 3;
    auto players = roster(2);
    auto participants = std::vector<R::ParticipantState>{
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    AuthoritativeHostedMatchController controller(1);
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> payloads;
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        payloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.restoreReplication(2, [](auto) { return Duel6::Network::SendResult::Accepted; }));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    eliminate(*controller.match(), sequence, players[0], players[1]);
    finishDelay(*controller.match());
    D6R_REQUIRE_EQ(ActionResult::Accepted, controller.match()->submit(action(
            *controller.match(), sequence++, 1, 0, ActionKind::RemovePlayer, 102)));
    completeSoloRounds(*controller.match(), sequence);
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE(controller.returnToLobby(1));
    D6R_REQUIRE_EQ(HostedMatchStage::Lobby, controller.stage());

    D6R_REQUIRE(!controller.updateReplicationConnection(2, R::ConnectionState::Reconnecting));
    controller.disconnectReplication(1);
    D6R_REQUIRE(controller.updateReplicationConnection(1, R::ConnectionState::Reconnecting));
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        payloads.push_back(std::move(payload)); return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.updateReplicationConnection(1, R::ConnectionState::Connected));

    participants[0].ready = false;
    participants.pop_back(); players.pop_back();
    participants.push_back({3, false, R::ConnectionState::Connected, false, {103}});
    players.push_back({3, 103, "Player 3", 1});
    D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
    const auto retainedStates = deliveredStates(payloads);
    D6R_REQUIRE(!retainedStates.empty());
    const auto &retained = retainedStates.back();
    D6R_REQUIRE(retained.result.available && retained.result.state == "Completed");
    D6R_REQUIRE(retained.completedRounds == 3 && retained.score.winner.noWinner);
    D6R_REQUIRE(std::all_of(retained.participants.begin(), retained.participants.end(),
                            [](const auto &participant) { return !participant.ready; }));

    for (const auto &participant: participants)
        D6R_REQUIRE(controller.setParticipantReady(participant.participantId, true));
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    const auto freshStates = deliveredStates(payloads);
    const auto *fresh = lastPhase(freshStates, R::Phase::ActiveRound);
    D6R_REQUIRE(fresh != nullptr);
    D6R_REQUIRE(!fresh->result.available && fresh->result.serialized.empty());
    D6R_REQUIRE(fresh->matchId != retained.matchId);
}

D6R_TEST_CASE("AHM-AC-029 REP-013 REP-017 completed following lobby keeps connection separate from readiness and prior ranking") {
    D6R_REQUIRE_EQ(std::string(
            "reconnect-false=true;connection-false=true;readiness-false=true;no-autostart=true;"
            "result-retained=true;newcomer-excluded=true;explicit-reset=true"),
            followingLobbyMembershipEvidence(false));
}

D6R_TEST_CASE("NET-SOLO following lobby keeps connection separate from readiness and prior ranking after solo continuation") {
    D6R_REQUIRE_EQ(std::string(
            "reconnect-false=true;connection-false=true;readiness-false=true;no-autostart=true;"
            "result-retained=true;newcomer-excluded=true;explicit-reset=true"),
            followingLobbyMembershipEvidence(true));
}

D6R_TEST_CASE("REP-017 completed following lobby publishes mode and team-count changes without clearing prior result") {
    D6R_REQUIRE_EQ(std::string("published=true;settings=true;retained=true;start-only-clear=true"),
            followingLobbySettingsEvidence(false));
}

D6R_TEST_CASE("NET-SOLO following lobby publishes settings without clearing completed solo-continuation result") {
    D6R_REQUIRE_EQ(std::string("published=true;settings=true;retained=true;start-only-clear=true"),
            followingLobbySettingsEvidence(true));
}

D6R_TEST_CASE("AHM-AC-020 REP-017 REP-025 cumulative tie-break order survives final lobby incrementals and reconnect") {
    const auto players = roster(4);
    auto requested = config();
    CanonicalWorldSnapshot snapshot;
    snapshot.valid = true;
    snapshot.stateDigest = 1;
    for (const auto &definition: players) {
        CanonicalPlayerSnapshot player;
        player.playerId = definition.playerId;
        player.rosterSlot = definition.rosterOrder;
        player.alive = true;
        player.life = MaximumLife;
        snapshot.players.push_back(player);
    }
    snapshot.players[0].statistics.kills = 1;
    snapshot.players[0].statistics.damage = 100;
    snapshot.players[1].statistics.wins = 1;
    snapshot.players[2].statistics.kills = 1;
    snapshot.players[2].statistics.damage = 200;
    snapshot.players[3].statistics.kills = 1;
    snapshot.players[3].statistics.damage = 200;
    for (const auto &player: snapshot.players) D6R_REQUIRE_EQ(1, player.statistics.totalPoints());

    MatchRuntimeDependencies dependencies;
    dependencies.worldSnapshot = [&] { return snapshot; };
    dependencies.worldTick = [&](Tick, bool) {
        for (auto &player: snapshot.players) { player.alive = false; player.life = 0; }
        snapshot.roundOver = true;
        ++snapshot.worldTick;
        ++snapshot.stateDigest;
        return true;
    };
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}},
            {3, false, R::ConnectionState::Connected, true, {103}},
            {4, false, R::ConnectionState::Connected, true, {104}}};
    AuthoritativeHostedMatchController controller(1, dependencies);
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> incrementalPayloads;
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        incrementalPayloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    D6R_REQUIRE(controller.match()->advanceOneTick());
    finishDelay(*controller.match());
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE(controller.returnToLobby(1));

    const auto incrementalStates = deliveredStates(incrementalPayloads);
    const auto *finalSummary = lastPhase(incrementalStates, R::Phase::FinalSummary);
    const auto *followingLobby = lastPhase(incrementalStates, R::Phase::Lobby);
    std::vector<std::vector<std::uint8_t>> reconnectPayloads;
    D6R_REQUIRE(controller.restoreReplication(2, [&](auto payload) {
        reconnectPayloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    const auto reconnectStates = deliveredStates(reconnectPayloads);
    D6R_REQUIRE(!reconnectStates.empty());
    const std::vector<R::Identity> expected{102, 103, 104, 101};
    const auto rows = [](const R::CanonicalState *state) {
        std::vector<R::Identity> result;
        if (state) for (const auto &row: state->score.players) result.push_back(row.playerId);
        return result;
    };
    const bool finalCorrect = finalSummary && finalSummary->score.ranking == expected
            && rows(finalSummary) == expected;
    const bool lobbyCorrect = followingLobby && followingLobby->score.ranking == expected
            && rows(followingLobby) == expected;
    const bool reconnectCorrect = reconnectStates.back().score.ranking == expected
            && rows(&reconnectStates.back()) == expected;
    const std::string evidence = "final=" + std::string(finalCorrect ? "true" : "false")
            + ";lobby=" + (lobbyCorrect ? "true" : "false")
            + ";incremental=" + (finalSummary && followingLobby ? "true" : "false")
            + ";reconnect=" + (reconnectCorrect ? "true" : "false");
    D6R_REQUIRE_EQ(std::string("final=true;lobby=true;incremental=true;reconnect=true"), evidence);
}

D6R_TEST_CASE("AHM REP-017 completed hosted cleanup failure is status 4 and publishes no retained result") {
    auto players = roster(2);
    auto requested = config();
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    MatchRuntimeDependencies dependencies;
    dependencies.cleanup = [] { return false; };
    AuthoritativeHostedMatchController controller(1, dependencies);
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> payloads;
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        payloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    eliminate(*controller.match(), sequence, players[0], players[1]);
    finishDelay(*controller.match());
    const bool observed = controller.observeMatchOutcome();
    const auto states = deliveredStates(payloads);
    const bool resultReplicated = std::any_of(states.begin(), states.end(),
            [](const auto &state) { return state.result.available; });
    D6R_REQUIRE(controller.match() != nullptr);
    const std::string evidence = "observed=" + std::string(observed ? "true" : "false")
            + ";unexpected=" + (controller.stage() == HostedMatchStage::UnexpectedStop ? "true" : "false")
            + ";status=" + std::to_string(controller.match()->outcome().exitStatus)
            + ";released=" + (controller.match()->resourcesReleased() ? "true" : "false")
            + ";retained=" + (controller.match()->publishedResult() ? "true" : "false")
            + ";replicated=" + (resultReplicated ? "true" : "false")
            + ";intentional=" + (controller.match()->outcome().code == OutcomeCode::EndedIntentionally
                                   ? "true" : "false");
    D6R_REQUIRE_EQ(std::string(
            "observed=false;unexpected=true;status=4;released=false;retained=false;replicated=false;intentional=false"),
            evidence);
    D6R_REQUIRE(!controller.currentSessionResult().has_value());
}

D6R_TEST_CASE("NET-SOLO completed solo-continuation cleanup failure is status 4 without retained result") {
    auto players = roster(2);
    auto requested = config();
    requested.roundLimit = 3;
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    MatchRuntimeDependencies dependencies;
    dependencies.cleanup = [] { return false; };
    AuthoritativeHostedMatchController controller(1, dependencies);
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> payloads;
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        payloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    eliminate(*controller.match(), sequence, players[0], players[1]);
    finishDelay(*controller.match());
    D6R_REQUIRE_EQ(ActionResult::Accepted, controller.match()->submit(action(
            *controller.match(), sequence++, 1, 0, ActionKind::RemovePlayer, 102)));
    completeSoloRounds(*controller.match(), sequence);
    const bool observed = controller.observeMatchOutcome();
    const auto states = deliveredStates(payloads);
    const bool resultReplicated = std::any_of(states.begin(), states.end(),
            [](const auto &state) { return state.result.available; });
    D6R_REQUIRE(controller.match() != nullptr);
    const std::string evidence = "observed=" + std::string(observed ? "true" : "false")
            + ";unexpected=" + (controller.stage() == HostedMatchStage::UnexpectedStop ? "true" : "false")
            + ";status=" + std::to_string(controller.match()->outcome().exitStatus)
            + ";released=" + (controller.match()->resourcesReleased() ? "true" : "false")
            + ";retained=" + (controller.match()->publishedResult() ? "true" : "false")
            + ";replicated=" + (resultReplicated ? "true" : "false")
            + ";intentional=" + (controller.match()->outcome().code == OutcomeCode::EndedIntentionally
                                   ? "true" : "false");
    D6R_REQUIRE_EQ(std::string(
            "observed=false;unexpected=true;status=4;released=false;retained=false;replicated=false;intentional=false"),
            evidence);
    D6R_REQUIRE(!controller.currentSessionResult().has_value());
}

D6R_TEST_CASE("AHM hosted End authorization is bound only to the frozen host identity") {
    const auto players = roster(2);
    AuthoritativeHostedMatchController controller(1);
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE(controller.setParticipantReady(1, true));
    D6R_REQUIRE(controller.setParticipantReady(2, true));
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(config(), players, manifest()).code);
    D6R_REQUIRE_EQ(HostedMatchStage::MatchActive, controller.stage());
    D6R_REQUIRE_EQ(OutcomeCode::SettingsInvalid, controller.end(2).code);
    D6R_REQUIRE_EQ(HostedMatchStage::MatchActive, controller.stage());
    D6R_REQUIRE_EQ(OutcomeCode::EndedIntentionally, controller.end(1).code);
    D6R_REQUIRE_EQ(HostedMatchStage::Ended, controller.stage());
    D6R_REQUIRE(!controller.currentSessionResult().has_value());
}

D6R_TEST_CASE("REP-017 final-summary and following-lobby departures preserve completion and mark result rows") {
    const auto departedResultRow = [](const std::string &serialized, Identity participantId) {
        const auto start = serialized.find("\"participantId\":" + std::to_string(participantId));
        if (start == std::string::npos) return false;
        const auto end = serialized.find('}', start);
        const auto departed = serialized.find("\"departed\":true", start);
        return departed != std::string::npos && (end == std::string::npos || departed < end);
    };
    auto requested = config();
    const auto players = roster(3);
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}},
            {3, false, R::ConnectionState::Connected, true, {103}}};
    AuthoritativeMatch match;
    D6R_REQUIRE_EQ(OutcomeCode::None, match.start(requested, players, manifest()).code);
    AuthoritativeReplication replication(9001);
    D6R_REQUIRE(replication.setLobby(1, participants, players, requested));
    D6R_REQUIRE(replication.beginMatch(match).has_value());
    std::uint64_t sequence = 1;
    eliminate(match, sequence, players[0], players[1]);
    eliminate(match, sequence, players[0], players[2]);
    finishDelay(match);
    D6R_REQUIRE(match.publishedResult().has_value());
    D6R_REQUIRE(match.publishedResult()->state == ResultState::Completed);
    const auto originalGuest = std::find_if(match.publishedResult()->players.begin(),
            match.publishedResult()->players.end(), [](const auto &row) { return row.participantId == 2; });
    D6R_REQUIRE(originalGuest != match.publishedResult()->players.end());
    D6R_REQUIRE(!originalGuest->departed);
    D6R_REQUIRE(replication.capture(match).has_value());
    D6R_REQUIRE(replication.retainsCompletedResult());

    R::ReplicatedState client;
    D6R_REQUIRE(client.apply(*replication.fullSnapshot()) == R::ApplyResult::Applied);
    const auto finalDeparture = replication.markResultParticipantsDeparted({2});
    D6R_REQUIRE(finalDeparture.has_value());
    D6R_REQUIRE(client.apply(*finalDeparture) == R::ApplyResult::Applied);
    D6R_REQUIRE(client.state()->phase == R::Phase::FinalSummary);
    D6R_REQUIRE(client.state()->result.state == "Completed");
    D6R_REQUIRE(departedResultRow(client.state()->result.serialized, 2));
    const auto departedFinal = std::find_if(client.state()->players.begin(), client.state()->players.end(),
            [](const auto &player) { return player.ownerParticipantId == 2; });
    D6R_REQUIRE(departedFinal != client.state()->players.end());
    D6R_REQUIRE(departedFinal->lifeState == R::LifeState::Departed);

    const auto followingLobby = replication.enterFollowingLobby();
    D6R_REQUIRE(followingLobby.has_value());
    D6R_REQUIRE(client.apply(*followingLobby) == R::ApplyResult::Applied);
    const auto lobbyDeparture = replication.markResultParticipantsDeparted({3});
    D6R_REQUIRE(lobbyDeparture.has_value());
    D6R_REQUIRE(client.apply(*lobbyDeparture) == R::ApplyResult::Applied);
    D6R_REQUIRE(client.state()->phase == R::Phase::Lobby);
    D6R_REQUIRE(client.state()->result.state == "Completed");
    D6R_REQUIRE(departedResultRow(client.state()->result.serialized, 2));
    D6R_REQUIRE(departedResultRow(client.state()->result.serialized, 3));
    const auto departedLobby = std::find_if(client.state()->players.begin(), client.state()->players.end(),
            [](const auto &player) { return player.ownerParticipantId == 3; });
    D6R_REQUIRE(departedLobby != client.state()->players.end());
    D6R_REQUIRE(departedLobby->lifeState == R::LifeState::Departed);
}

D6R_TEST_CASE("REP-013 following-lobby removal clears all lifecycle and replicated readiness") {
    auto requested = config();
    const auto players = roster(3);
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}},
            {3, false, R::ConnectionState::Connected, true, {103}}};
    AuthoritativeHostedMatchController controller(1);
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    std::vector<std::vector<std::uint8_t>> payloads;
    D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
        payloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
    std::uint64_t sequence = 1;
    eliminate(*controller.match(), sequence, players[0], players[1]);
    eliminate(*controller.match(), sequence, players[0], players[2]);
    finishDelay(*controller.match());
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE(controller.returnToLobby(1));
    D6R_REQUIRE(controller.stage() == HostedMatchStage::Lobby);
    D6R_REQUIRE(controller.retainsCompletedResult());
    D6R_REQUIRE(controller.setParticipantReady(1, true));
    D6R_REQUIRE(controller.setParticipantReady(2, true));
    D6R_REQUIRE(controller.setParticipantReady(3, true));
    payloads.clear();

    D6R_REQUIRE(controller.removeLifecycleParticipants({2}));
    D6R_REQUIRE(!controller.participantReady(1));
    D6R_REQUIRE(!controller.participantReady(2));
    D6R_REQUIRE(!controller.participantReady(3));
    const auto states = deliveredStates(payloads);
    D6R_REQUIRE(!states.empty());
    D6R_REQUIRE(std::all_of(states.back().participants.begin(), states.back().participants.end(),
            [](const auto &participant) { return !participant.ready; }));
    D6R_REQUIRE_EQ(std::string("Completed"), states.back().result.state);
}

D6R_TEST_CASE("REP-013 REP-017 post-result newcomer Leave and expiry preserve result and continue session") {
    const auto verify = [](bool expire) {
        auto requested = config();
        auto players = roster(2);
        std::vector<R::ParticipantState> participants = {
                {1, true, R::ConnectionState::Connected, true, {101}},
                {2, false, R::ConnectionState::Connected, true, {102}}};
        AuthoritativeHostedMatchController controller(1);
        D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
        std::vector<std::vector<std::uint8_t>> payloads;
        D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
            payloads.push_back(std::move(payload));
            return Duel6::Network::SendResult::Accepted;
        }));
        D6R_REQUIRE(controller.markServiceReady());
        D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
        std::uint64_t sequence = 1;
        eliminate(*controller.match(), sequence, players[0], players[1]);
        finishDelay(*controller.match());
        D6R_REQUIRE(controller.observeMatchOutcome());
        D6R_REQUIRE(controller.returnToLobby(1));
        D6R_REQUIRE(controller.stage() == HostedMatchStage::Lobby);
        D6R_REQUIRE(controller.retainsCompletedResult());

        participants.push_back({4, false, R::ConnectionState::Connected, false, {104}});
        players.push_back({4, 104, "Newcomer", 2});
        D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
        D6R_REQUIRE(controller.setParticipantReady(1, true));
        D6R_REQUIRE(controller.setParticipantReady(2, true));
        D6R_REQUIRE(controller.setParticipantReady(4, true));
        auto states = deliveredStates(payloads);
        D6R_REQUIRE(!states.empty());
        const std::string retainedResult = states.back().result.serialized;
        D6R_REQUIRE(retainedResult.find("\"participantId\":4") == std::string::npos);

        Duel6::Network::Lifecycle::TimePoint now{};
        std::uint8_t credentialSeed = 1;
        Duel6::Network::Lifecycle::HostHooks hooks;
        hooks.disconnect = [](auto) { return true; };
        hooks.removeBatch = [&](const std::vector<std::uint64_t> &removed,
                                Duel6::Network::Lifecycle::Phase phase) {
            D6R_REQUIRE_EQ((std::vector<std::uint64_t>{4}), removed);
            D6R_REQUIRE(phase == Duel6::Network::Lifecycle::Phase::FinalSummary);
            return controller.removeLifecycleParticipants(removed);
        };
        Duel6::Network::Lifecycle::HostSessionLifecycle lifecycle(
                9001, 1, 10, {101}, [&] { return now; },
                [&](std::uint8_t *target, std::size_t size) {
                    for (std::size_t index = 0; index < size; ++index)
                        target[index] = static_cast<std::uint8_t>(credentialSeed + index);
                    ++credentialSeed;
                    return true;
                }, hooks);
        D6R_REQUIRE(lifecycle.admitGuest(2, 20, {102}, false).has_value());
        D6R_REQUIRE(lifecycle.admitGuest(4, 40, {104}, false).has_value());
        D6R_REQUIRE(lifecycle.setReady(1, 10, true));
        D6R_REQUIRE(lifecycle.setReady(2, 20, true));
        D6R_REQUIRE(lifecycle.setReady(4, 40, true));
        if (expire) {
            D6R_REQUIRE(lifecycle.transportClosed(4, 40));
            now += std::chrono::seconds(30);
        } else {
            D6R_REQUIRE(lifecycle.queueIntentionalLeave(4, 40));
        }
        D6R_REQUIRE(lifecycle.processLifecycleBatch(Duel6::Network::Lifecycle::Phase::FinalSummary)
                    == Duel6::Network::Lifecycle::RemovalOutcome::FinalSummaryRetained);
        D6R_REQUIRE(!lifecycle.ended());
        D6R_REQUIRE_EQ(2u, lifecycle.retainedPlayerCount());
        D6R_REQUIRE(!lifecycle.ready(1) && !lifecycle.ready(2) && !lifecycle.ready(4));
        D6R_REQUIRE(controller.stage() == HostedMatchStage::Lobby);
        D6R_REQUIRE(controller.retainsCompletedResult());
        D6R_REQUIRE(!controller.participantReady(1));
        D6R_REQUIRE(!controller.participantReady(2));
        D6R_REQUIRE(!controller.participantReady(4));
        states = deliveredStates(payloads);
        D6R_REQUIRE_EQ(retainedResult, states.back().result.serialized);
        D6R_REQUIRE(std::all_of(states.back().participants.begin(), states.back().participants.end(),
                [](const auto &participant) { return !participant.ready; }));
    };

    verify(false);
    verify(true);
}

D6R_TEST_CASE("AHM malformed first and later frozen levels block before rounds clear readiness and permit End") {
    struct Case { LevelPlan plan; std::string malformedLevel; };
    for (const Case &test: {Case{LevelPlan::Fixed, "levels/a.json"},
                            Case{LevelPlan::ShuffleAll, "levels/b.json"}}) {
        int preflightCalls = 0;
        int worldStarts = 0;
        MatchRuntimeDependencies dependencies;
        dependencies.contentPreflight = [&](const Duel6::Network::GameplayManifest &frozen) {
            ++preflightCalls;
            return std::none_of(frozen.begin(), frozen.end(), [&](const auto &entry) {
                return entry.logicalPath == test.malformedLevel;
            });
        };
        dependencies.worldStart = [&](RoundStartDecision &) { ++worldStarts; return true; };
        AuthoritativeHostedMatchController controller(1, dependencies);
        const auto players = roster(2);
        MatchConfig requested = config(); requested.levelPlan = test.plan; requested.roundLimit = 3;
        if (test.plan != LevelPlan::Fixed) requested.fixedLevel.clear();

        D6R_REQUIRE(controller.markServiceReady());
        D6R_REQUIRE(controller.setParticipantReady(1, true));
        D6R_REQUIRE(controller.setParticipantReady(2, true));
        D6R_REQUIRE_EQ(OutcomeCode::ContentUnavailable, controller.start(requested, players, manifest()).code);
        D6R_REQUIRE_EQ(HostedMatchStage::ContentBlocked, controller.stage());
        D6R_REQUIRE(controller.contentStartBlocked());
        D6R_REQUIRE(!controller.participantReady(1));
        D6R_REQUIRE(!controller.participantReady(2));
        D6R_REQUIRE(controller.match() == nullptr);
        D6R_REQUIRE_EQ(1, preflightCalls);
        D6R_REQUIRE_EQ(0, worldStarts);

        D6R_REQUIRE(!controller.setParticipantReady(1, true));
        D6R_REQUIRE_EQ(OutcomeCode::ContentUnavailable, controller.start(requested, players, manifest()).code);
        D6R_REQUIRE_EQ(1, preflightCalls);
        D6R_REQUIRE_EQ(0, worldStarts);
        D6R_REQUIRE_EQ(OutcomeCode::EndedIntentionally, controller.end(1).code);
        D6R_REQUIRE_EQ(HostedMatchStage::Ended, controller.stage());
    }
}

D6R_TEST_CASE("AHM canonical JSON is stable escaped bounded and excludes persistence and secrets") {
    SessionResult result;
    result.config = config(); result.completedRounds = 1;
    result.rounds.push_back({1, "levels/a.json", true, {101}, Team::None, false, {101, 102}});
    PlayerResultRow player; player.playerId = 101; player.participantId = 1;
    player.displayName = "quote\" slash\\ line\n"; player.rounds.push_back({});
    result.players.push_back(player); result.finalWinnerPlayerIds = {101};
    const auto first = serializeSessionResult(result);
    const auto second = serializeSessionResult(result);
    D6R_REQUIRE(first && second); D6R_REQUIRE_EQ(*first, *second);
    D6R_REQUIRE(first->find("quote\\\" slash\\\\ line\\n") != std::string::npos);
    for (const std::string forbidden: {"credential", "endpoint", "password", "elo", "history", "personRecord"})
        D6R_REQUIRE(first->find(forbidden) == std::string::npos);
    result.rounds.resize(100);
    result.completedRounds = 100;
    D6R_REQUIRE(!serializeSessionResult(result));
}

D6R_TEST_CASE("NET-AC-018 result retention accepts one exact terminal result per match and rejects replay") {
    NetworkMatchResultRetention retention;
    D6R_REQUIRE(!NetworkMatchResultRetention::persistenceEligible());
    D6R_REQUIRE(!retention.current().has_value());

    const auto firstGeneration = retention.beginMatch();
    D6R_REQUIRE(firstGeneration.has_value());
    SessionResult completed;
    completed.config = config();
    completed.completedRounds = 1;
    completed.rounds.push_back({1, "levels/a.json", false, {101}, Team::None, false, {101, 102}});
    PlayerResultRow winner;
    winner.playerId = 101;
    winner.participantId = 1;
    winner.displayName = "Winner";
    winner.rosterOrder = 0;
    winner.statistics.wins = 1;
    winner.rounds.push_back(winner.statistics);
    completed.players.push_back(winner);
    completed.finalWinnerPlayerIds = {101};

    D6R_REQUIRE(retention.retain(*firstGeneration, completed) == ResultRetentionStatus::Retained);
    D6R_REQUIRE(retention.current().has_value());
    D6R_REQUIRE_EQ(std::string("Winner"), retention.current()->players.front().displayName);
    D6R_REQUIRE(retention.retain(*firstGeneration, completed) == ResultRetentionStatus::Duplicate);

    SessionResult conflicting = completed;
    conflicting.players.front().displayName = "Forged replacement";
    D6R_REQUIRE(retention.retain(*firstGeneration, conflicting) == ResultRetentionStatus::Rejected);
    D6R_REQUIRE_EQ(std::string("Winner"), retention.current()->players.front().displayName);
    D6R_REQUIRE(retention.retain(0, completed) == ResultRetentionStatus::Rejected);

    const auto secondGeneration = retention.beginMatch();
    D6R_REQUIRE(secondGeneration.has_value());
    D6R_REQUIRE(*secondGeneration != *firstGeneration);
    D6R_REQUIRE(!retention.current().has_value());
    D6R_REQUIRE(retention.retain(*firstGeneration, completed) == ResultRetentionStatus::Rejected);
    D6R_REQUIRE(retention.retain(*secondGeneration, completed) == ResultRetentionStatus::Retained);

    retention.discard();
    retention.discard();
    D6R_REQUIRE(!retention.current().has_value());
    D6R_REQUIRE(retention.retain(*secondGeneration, completed) == ResultRetentionStatus::Rejected);
}

D6R_TEST_CASE("AHM-AC-015 AHM-AC-023 completed hosted result is session-only until host End discards it") {
    const auto players = roster(2);
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    AuthoritativeHostedMatchController controller(1);
    D6R_REQUIRE(!controller.resultsPersistenceEligible());
    D6R_REQUIRE(controller.initializeReplication(participants, players, config()));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(config(), players, manifest()).code);

    std::uint64_t sequence = 1;
    eliminate(*controller.match(), sequence, players[0], players[1]);
    finishDelay(*controller.match());
    D6R_REQUIRE(controller.observeMatchOutcome());
    D6R_REQUIRE(controller.currentSessionResult().has_value());
    D6R_REQUIRE(controller.currentSessionResult()->state == ResultState::Completed);
    D6R_REQUIRE_EQ(std::string("Session only"), controller.currentSessionResult()->label);
    D6R_REQUIRE_EQ(1u, controller.currentSessionResult()->completedRounds);

    D6R_REQUIRE_EQ(OutcomeCode::EndedIntentionally, controller.end(1).code);
    D6R_REQUIRE(controller.stage() == HostedMatchStage::Ended);
    D6R_REQUIRE(!controller.currentSessionResult().has_value());
    D6R_REQUIRE(!controller.retainsCompletedResult());
    std::vector<std::vector<std::uint8_t>> payloads;
    D6R_REQUIRE(!controller.restoreReplication(3, [&](auto payload) {
        payloads.push_back(std::move(payload));
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(payloads.empty());
}

D6R_TEST_CASE("NET-AC-013 NET-AC-018 ordinary and solo-continuation lobby departures synchronize results") {
    const auto verify = [](bool interrupted) {
        auto requested = config();
        if (interrupted) requested.roundLimit = 3;
        auto players = roster(interrupted ? 2 : 3);
        std::vector<R::ParticipantState> participants = {
                {1, true, R::ConnectionState::Connected, true, {101}},
                {2, false, R::ConnectionState::Connected, true, {102}}};
        if (!interrupted)
            participants.push_back({3, false, R::ConnectionState::Connected, true, {103}});
        AuthoritativeHostedMatchController controller(1);
        D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
        std::vector<std::vector<std::uint8_t>> payloads;
        D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
            payloads.push_back(std::move(payload));
            return Duel6::Network::SendResult::Accepted;
        }));
        D6R_REQUIRE(controller.markServiceReady());
        D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
        std::uint64_t sequence = 1;
        eliminate(*controller.match(), sequence, players[0], players[1]);
        if (!interrupted) eliminate(*controller.match(), sequence, players[0], players[2]);
        finishDelay(*controller.match());
        if (interrupted) {
            D6R_REQUIRE_EQ(ActionResult::Accepted, controller.match()->submit(action(
                    *controller.match(), sequence++, 1, 0, ActionKind::RemovePlayer, 102)));
            completeSoloRounds(*controller.match(), sequence);
        }
        D6R_REQUIRE(controller.observeMatchOutcome());
        D6R_REQUIRE(controller.returnToLobby(1));
        D6R_REQUIRE(controller.currentSessionResult().has_value());
        D6R_REQUIRE(controller.currentSessionResult()->state == ResultState::Completed);

        const Identity departure = interrupted ? 3 : 2;
        const auto beforeDeparture = serializeSessionResult(*controller.currentSessionResult());
        D6R_REQUIRE(beforeDeparture.has_value());
        if (interrupted) {
            participants[0].ready = false;
            participants.pop_back(); players.pop_back();
            participants.push_back({3, false, R::ConnectionState::Connected, false, {103}});
            players.push_back({3, 103, "Newcomer", 1});
            D6R_REQUIRE(controller.updateReplicationLobby(participants, players, requested));
            for (const auto &participant: participants)
                D6R_REQUIRE(controller.setParticipantReady(participant.participantId, true));
        }
        payloads.clear();
        D6R_REQUIRE(controller.removeLifecycleParticipants({departure}));
        D6R_REQUIRE(controller.currentSessionResult().has_value());
        const auto retainedRow = std::find_if(controller.currentSessionResult()->players.begin(),
                controller.currentSessionResult()->players.end(), [departure](const auto &row) {
                    return row.participantId == departure;
                });
        if (interrupted) {
            D6R_REQUIRE(retainedRow == controller.currentSessionResult()->players.end());
            D6R_REQUIRE_EQ(*beforeDeparture, *serializeSessionResult(*controller.currentSessionResult()));
        } else {
            D6R_REQUIRE(retainedRow != controller.currentSessionResult()->players.end());
            D6R_REQUIRE(retainedRow->departed);
        }

        const auto states = deliveredStates(payloads);
        D6R_REQUIRE(!states.empty());
        const auto &replicated = states.back();
        D6R_REQUIRE(replicated.phase == R::Phase::Lobby);
        D6R_REQUIRE(replicated.result.available);
        D6R_REQUIRE_EQ(std::string("Completed"), replicated.result.state);
        if (interrupted) {
            D6R_REQUIRE_EQ(*beforeDeparture, replicated.result.serialized);
            D6R_REQUIRE(std::all_of(replicated.participants.begin(), replicated.participants.end(),
                    [](const auto &participant) { return !participant.ready; }));
            return;
        }
        const auto serializedDeparture = replicated.result.serialized.find(
                "\"participantId\":" + std::to_string(departure));
        D6R_REQUIRE(serializedDeparture != std::string::npos);
        const auto serializedRowEnd = replicated.result.serialized.find('}', serializedDeparture);
        const auto departed = replicated.result.serialized.find("\"departed\":true", serializedDeparture);
        D6R_REQUIRE(departed != std::string::npos
                    && (serializedRowEnd == std::string::npos || departed < serializedRowEnd));
    };

    verify(false);
    verify(true);
}

void verifySoloRetainedResultLifecycleDeparture(bool authoritativeExpiry) {
        auto requested = config();
        requested.roundLimit = 3;
        const auto players = roster(2);
        const std::vector<R::ParticipantState> participants = {
                {1, true, R::ConnectionState::Connected, true, {101}},
                {2, false, R::ConnectionState::Connected, true, {102}}};
        AuthoritativeHostedMatchController controller(1);
        D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
        std::vector<std::vector<std::uint8_t>> incrementals;
        D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
            incrementals.push_back(std::move(payload));
            return Duel6::Network::SendResult::Accepted;
        }));
        D6R_REQUIRE(controller.markServiceReady());
        D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, manifest()).code);
        std::uint64_t sequence = 1;
        eliminate(*controller.match(), sequence, players[0], players[1]);
        finishDelay(*controller.match());
        D6R_REQUIRE(controller.stage() == HostedMatchStage::MatchActive);

        Duel6::Network::Lifecycle::TimePoint now{};
        std::uint8_t credentialSeed = 1;
        unsigned removalCalls = 0;
        Duel6::Network::Lifecycle::HostHooks hooks;
        hooks.disconnect = [&](Identity participantId) {
            return controller.updateReplicationConnection(participantId, R::ConnectionState::Reconnecting);
        };
        hooks.removeBatch = [&](const std::vector<std::uint64_t> &removed,
                                Duel6::Network::Lifecycle::Phase phase) {
            ++removalCalls;
            D6R_REQUIRE_EQ((std::vector<std::uint64_t>{2}), removed);
            D6R_REQUIRE(phase == Duel6::Network::Lifecycle::Phase::ActiveRound);
            return controller.removeLifecycleParticipants(removed);
        };
        Duel6::Network::Lifecycle::HostSessionLifecycle lifecycle(
                9001, 1, 10, {101}, [&] { return now; },
                [&](std::uint8_t *target, std::size_t size) {
                    for (std::size_t index = 0; index < size; ++index)
                        target[index] = static_cast<std::uint8_t>(credentialSeed + index);
                    ++credentialSeed;
                    return true;
                }, hooks);
        D6R_REQUIRE(lifecycle.admitGuest(2, 20, {102}, true).has_value());
        if (!authoritativeExpiry) {
            D6R_REQUIRE(lifecycle.applyParticipantAction(
                    {9001, 2, Duel6::Network::Lifecycle::ParticipantActionKind::Leave}, 20));
        } else {
            D6R_REQUIRE(lifecycle.transportClosed(2, 20));
            now += Duel6::Network::Lifecycle::ReconnectWindow;
        }
        const auto lifecycleOutcome = lifecycle.processLifecycleBatch(
                Duel6::Network::Lifecycle::Phase::ActiveRound);
        const std::string transitionEvidence = "outcome="
                + std::to_string(static_cast<unsigned>(lifecycleOutcome))
                + ";removals=" + std::to_string(removalCalls)
                + ";lifecycle-ended=" + (lifecycle.ended() ? "true" : "false")
                + ";stage-lobby=" + (controller.stage() == HostedMatchStage::Lobby ? "true" : "false")
                + ";retained=" + (controller.currentSessionResult() ? "true" : "false")
                + ";state=" + (controller.currentSessionResult()
                                ? (controller.currentSessionResult()->state == ResultState::Interrupted
                                   ? "Interrupted" : "Completed") : "None");
        D6R_REQUIRE_EQ(std::string(
                "outcome=3;removals=1;lifecycle-ended=false;stage-lobby=false;retained=false;state=None"),
                transitionEvidence);

        D6R_REQUIRE(controller.stage() == HostedMatchStage::MatchActive);
        D6R_REQUIRE(controller.match()->phase() == MatchPhase::ActiveRound);
        D6R_REQUIRE(!controller.match()->currentRoundResult().noWinner);
        completeSoloRounds(*controller.match(), sequence);
        D6R_REQUIRE(controller.observeMatchOutcome());
        D6R_REQUIRE(controller.returnToLobby(1));

        D6R_REQUIRE_EQ(1u, removalCalls);
        D6R_REQUIRE(!lifecycle.ended());
        D6R_REQUIRE_EQ(1u, lifecycle.retainedPlayerCount());
        D6R_REQUIRE(controller.stage() == HostedMatchStage::Lobby);
        D6R_REQUIRE(controller.currentSessionResult().has_value());
        D6R_REQUIRE(controller.currentSessionResult()->state == ResultState::Completed);
        D6R_REQUIRE(controller.currentSessionResult()->finalNoWinner);
        const auto hostResult = std::find_if(controller.currentSessionResult()->players.begin(),
                controller.currentSessionResult()->players.end(), [](const auto &row) {
                    return row.participantId == 1;
                });
        const auto guestResult = std::find_if(controller.currentSessionResult()->players.begin(),
                controller.currentSessionResult()->players.end(), [](const auto &row) {
                    return row.participantId == 2;
                });
        D6R_REQUIRE(hostResult != controller.currentSessionResult()->players.end());
        D6R_REQUIRE(guestResult != controller.currentSessionResult()->players.end());
        D6R_REQUIRE(!hostResult->departed);
        D6R_REQUIRE(guestResult->departed);
        const auto retained = serializeSessionResult(*controller.currentSessionResult());
        D6R_REQUIRE(retained.has_value());

        const auto incrementalStates = deliveredStates(incrementals);
        D6R_REQUIRE(!incrementalStates.empty());
        const auto &incremental = incrementalStates.back();
        D6R_REQUIRE(incremental.phase == R::Phase::Lobby);
        D6R_REQUIRE(incremental.result.available);
        D6R_REQUIRE_EQ(std::string("Completed"), incremental.result.state);
        D6R_REQUIRE_EQ(*retained, incremental.result.serialized);
        const auto hostCanonical = std::find_if(incremental.players.begin(), incremental.players.end(),
                [](const auto &player) { return player.ownerParticipantId == 1; });
        const auto guestCanonical = std::find_if(incremental.players.begin(), incremental.players.end(),
                [](const auto &player) { return player.ownerParticipantId == 2; });
        D6R_REQUIRE(hostCanonical != incremental.players.end());
        D6R_REQUIRE(guestCanonical == incremental.players.end());
        D6R_REQUIRE(hostCanonical->lifeState != R::LifeState::Departed);

        std::vector<std::vector<std::uint8_t>> fullPayloads;
        D6R_REQUIRE(controller.restoreReplication(1, [&](auto payload) {
            fullPayloads.push_back(std::move(payload));
            return Duel6::Network::SendResult::Accepted;
        }));
        const auto fullStates = deliveredStates(fullPayloads);
        D6R_REQUIRE_EQ(1u, fullStates.size());
        D6R_REQUIRE(fullStates.back().phase == R::Phase::Lobby);
        D6R_REQUIRE_EQ(std::string("Completed"), fullStates.back().result.state);
        D6R_REQUIRE_EQ(*retained, fullStates.back().result.serialized);

        const std::size_t payloadCount = incrementals.size();
        D6R_REQUIRE(controller.removeLifecycleParticipants({2}));
        D6R_REQUIRE_EQ(payloadCount, incrementals.size());
        D6R_REQUIRE_EQ(1u, removalCalls);
        D6R_REQUIRE(lifecycle.processLifecycleBatch(Duel6::Network::Lifecycle::Phase::FinalSummary)
                    == Duel6::Network::Lifecycle::RemovalOutcome::NothingChanged);
        D6R_REQUIRE(controller.stage() == HostedMatchStage::Lobby);
        D6R_REQUIRE(controller.currentSessionResult().has_value());
        D6R_REQUIRE(controller.currentSessionResult()->state == ResultState::Completed);
        D6R_REQUIRE_EQ(*retained, *serializeSessionResult(*controller.currentSessionResult()));
}

D6R_TEST_CASE("NET-SOLO intentional Leave continues solo then retains completed result") {
    verifySoloRetainedResultLifecycleDeparture(false);
}

D6R_TEST_CASE("NET-SOLO authoritative expiry continues solo then retains completed result") {
    verifySoloRetainedResultLifecycleDeparture(true);
}

D6R_TEST_CASE("NET-AC-014 NET-AC-018 shutdown and runtime failure discard all retained result representations") {
    const auto verifyDiscard = [](bool runtimeFailure) {
        const auto players = roster(2);
        const std::vector<R::ParticipantState> participants = {
                {1, true, R::ConnectionState::Connected, true, {101}},
                {2, false, R::ConnectionState::Connected, true, {102}}};
        AuthoritativeHostedMatchController controller(1);
        D6R_REQUIRE(controller.initializeReplication(participants, players, config()));
        D6R_REQUIRE(controller.markServiceReady());
        D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(config(), players, manifest()).code);
        std::uint64_t sequence = 1;
        eliminate(*controller.match(), sequence, players[0], players[1]);
        finishDelay(*controller.match());
        D6R_REQUIRE(controller.observeMatchOutcome());
        D6R_REQUIRE(controller.currentSessionResult().has_value());
        D6R_REQUIRE(controller.retainsCompletedResult());

        if (runtimeFailure) {
            D6R_REQUIRE(controller.returnToLobby(1));
            D6R_REQUIRE(controller.setParticipantReady(1, true));
            D6R_REQUIRE(controller.setParticipantReady(2, true));
            MatchRuntimeDependencies failure;
            failure.contentPreflight = [](const auto &) { return true; };
            failure.worldStart = [](RoundStartDecision &) { return false; };
            D6R_REQUIRE_EQ(OutcomeCode::RuntimeFailed,
                    controller.start(config(), players, manifest(), std::move(failure)).code);
            D6R_REQUIRE(controller.stage() == HostedMatchStage::UnexpectedStop);
        } else {
            controller.discardSessionResults();
        }

        D6R_REQUIRE(!controller.currentSessionResult().has_value());
        D6R_REQUIRE(!controller.retainsCompletedResult());
        std::vector<std::vector<std::uint8_t>> payloads;
        D6R_REQUIRE(!controller.restoreReplication(3, [&](auto payload) {
            payloads.push_back(std::move(payload));
            return Duel6::Network::SendResult::Accepted;
        }));
        D6R_REQUIRE(payloads.empty());
    };

    verifyDiscard(false);
    verifyDiscard(true);
}

namespace {
struct PredatorLiquidCompletionResources {
    std::filesystem::path root = std::filesystem::temp_directory_path()
            / ("duel6r-predator-completion-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    PredatorLiquidCompletionResources(const std::string &source) {
        std::filesystem::create_directories(root / "levels");
        std::filesystem::copy(std::filesystem::path(source) / "data", root / "data",
                std::filesystem::copy_options::recursive);
        std::ofstream level(root / "levels/controlled_predator_liquid.json");
        // Fifteen isolated pockets, each with exactly one dry starting ledge and
        // deep water immediately to its right. Normal shuffled spawning chooses
        // the pockets; the test neither selects the Predator nor places players.
        // Pickups cannot spawn in water or within two cells of a player. The
        // Predator leaves its ledge immediately and never returns to dry cells.
        level << "{\"width\":60,\"height\":8,\"blocks\":[";
        for (int y = 7; y >= 0; --y) for (int x = 0; x < 60; ++x) {
            if (y != 7 || x != 0) level << ',';
            const bool dry = (x % 4 == 1 && y >= 5 && y <= 6) || (x % 4 == 2 && y == 6);
            const bool water = x % 4 == 2 && y >= 1 && y <= 5;
            level << (dry ? 0 : water ? 4 : 1);
        }
        level << "],\"elevators\":[]}";
        D6R_REQUIRE(level.good());
    }
    ~PredatorLiquidCompletionResources() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
};

void verifyCapturedPredatorConfiguration(bool controlledCompletion) {
    // These are separate configuration-class checks, not a replay of the lost
    // FS-G world. Duel16 covers sustained publication; the labeled controlled
    // map covers natural completion using only ordinary movement and liquid.
    ProductionCanonicalResourceRoot resources;
    const auto controlled = controlledCompletion
            ? std::make_unique<PredatorLiquidCompletionResources>(resources.path()) : nullptr;
    const auto content = Duel6::Network::CompatibilityManifestBuilder(
            controlled ? controlled->root.string() : resources.path(), {}).build();
    D6R_REQUIRE(content.valid() && content.content);
    const auto &script = content.content->at("data/config.script");
    FrozenGameplayConfig gameplay;
    D6R_REQUIRE(parseFrozenGameplayConfig(std::string_view(
            reinterpret_cast<const char *>(script.data()), script.size()), gameplay));
    MatchConfig requested;
    requested.seed = 424242;
    requested.hostParticipantId = 1;
    requested.mode = Mode::Predator;
    requested.levelPlan = LevelPlan::Fixed;
    requested.fixedLevel = controlledCompletion ? "levels/controlled_predator_liquid.json" : "levels/duel_16.json";
    requested.roundLimit = 1;
    requested.quickLiquid = false;
    requested.assistance = true;
    requested.burnableTrees = true;
    requested.enabledWeapons = gameplay.enabledWeapons;
    requested.startingAmmoMinimum = gameplay.startingAmmoMinimum;
    requested.startingAmmoMaximum = gameplay.startingAmmoMaximum;
    for (const auto &entry: content.manifest)
        if (entry.logicalPath.compare(0, 7, "levels/") == 0
            && entry.logicalPath.size() > 5
            && entry.logicalPath.compare(entry.logicalPath.size() - 5, 5, ".json") == 0)
            requested.playableLevels.push_back(entry.logicalPath);
    auto players = roster(15);
    std::vector<R::ParticipantState> participants{
        {1, true, R::ConnectionState::Connected, true, {}},
        {2, false, R::ConnectionState::Connected, true, {}},
        {3, false, R::ConnectionState::Connected, true, {}}};
    for (std::size_t index = 0; index < players.size(); ++index) {
        auto &player = players[index];
        player.participantId = index == 0 ? 1 : index == 14 ? 3 : 2;
        if (player.participantId == 2) {
            player.displayName = "Guest " + std::to_string(index) + " ";
            player.displayName.append(MaxDisplayNameBytes - player.displayName.size(), 'x');
            D6R_REQUIRE_EQ(64u, player.displayName.size());
        }
        participants[player.participantId - 1].ownedPlayerIds.push_back(player.playerId);
    }
    D6R_REQUIRE_EQ(1u, participants[0].ownedPlayerIds.size());
    D6R_REQUIRE_EQ(13u, participants[1].ownedPlayerIds.size());
    D6R_REQUIRE_EQ(1u, participants[2].ownedPlayerIds.size());
    const auto runtime = std::make_shared<CanonicalMatchRuntime>(requested, players, content.manifest, content.content);
    AuthoritativeHostedMatchController controller(1,
            (runtime.get()->*canonicalRuntimeMember(CanonicalDependenciesMember{}))());
    D6R_REQUIRE(controller.initializeReplication(participants, players, requested));
    R::ReplicatedState client;
    bool deliveryValid = true;
    std::size_t frames = 0, events = 0, pickupCreations = 0, maxPayload = 0;
    // Apply and drain each frame immediately: never retain the entire long match.
    D6R_REQUIRE(controller.restoreReplication(2, [&](auto payload) {
        ++frames;
        maxPayload = std::max(maxPayload, payload.size());
        const auto frame = R::deserializeReplicationFrame(payload);
        if (!frame || (!frame->snapshot && !frame->update)) deliveryValid = false;
        else {
            const auto applied = frame->snapshot ? client.apply(*frame->snapshot) : client.apply(*frame->update);
            deliveryValid &= applied == R::ApplyResult::Applied;
            const auto occurrences = client.takePresentationEvents();
            events += occurrences.size();
            for (const auto &event: occurrences)
                if (event.type == "bonus-spawned" || event.type == "weapon-spawned") ++pickupCreations;
        }
        return Duel6::Network::SendResult::Accepted;
    }));
    D6R_REQUIRE(controller.markServiceReady());
    for (const auto &participant: participants)
        D6R_REQUIRE(controller.setParticipantReady(participant.participantId, true));
    D6R_REQUIRE_EQ(OutcomeCode::None, controller.start(requested, players, content.manifest).code);
    D6R_REQUIRE(deliveryValid);
    D6R_REQUIRE_EQ(60u, FixedTickRate);
    D6R_REQUIRE_EQ(20u, Duel6::Network::Responsiveness::CanonicalUpdatesPerSecond);
    D6R_REQUIRE_EQ(3u, Duel6::Network::Responsiveness::TicksPerCanonicalUpdate);
    std::shared_ptr<Duel6::Network::HostServiceDiagnostics> diagnostics;
#ifdef __linux__
    Duel6::Test::HostDiagnosticFixture fifo;
    diagnostics = Duel6::Network::HostServiceDiagnostics::open(fifo.fifo.string());
    D6R_REQUIRE(diagnostics);
#endif
    constexpr Tick ObservationTicks = FixedTickRate * 181u; // Beyond the captured ~180.319s boundary.
    const Tick maximumTicks = controlledCompletion ? FixedTickRate * 60u : ObservationTicks;
    Tick ticks = 0, lastPublicationTick = 0, activeTicks = 0;
    std::size_t pacedPublications = 0;
    const Identity predator = controller.match()->roundDecision().predatorPlayerId;
    const auto selected = std::find_if(players.begin(), players.end(), [&](const auto &player) {
        return player.playerId == predator;
    });
    D6R_REQUIRE(selected != players.end());
    bool movementSubmitted = false, observedSubmerged = false, observedPredatorDeath = false;
    while (controller.match() && ticks < maximumTicks) {
        auto &match = *controller.match();
        const auto beforePhase = match.phase();
        const auto beforeVersion = client.version();
        if (controlledCompletion) {
            if (beforePhase == MatchPhase::ActiveRound && !movementSubmitted) {
                D6R_REQUIRE_EQ(ActionResult::Accepted, match.submit({match.currentTick(), 1,
                        selected->participantId, predator, ActionKind::PlayerInput, 0, MoveRight, 0}));
                movementSubmitted = true;
            }
            // Read-only observations: no health, role, timer, score or outcome assignments.
            const auto &live = runtime.get()->*canonicalRuntimeMember(CanonicalPlayersMember{});
            for (const auto &[id, player]: live) {
                if (id == predator) {
                    D6R_REQUIRE(!player->hasSnorkel());
                    observedSubmerged |= player->isUnderWater();
                    observedPredatorDeath |= !player->isAlive();
                } else {
                    D6R_REQUIRE(player->isAlive());
                    D6R_REQUIRE(!player->isUnderWater());
                }
            }
        }
        D6R_REQUIRE(controller.advanceOneTick());
        ticks = match.currentTick();
        if (beforePhase == MatchPhase::ActiveRound) ++activeTicks;
        if (!controller.observeMatchOutcome(diagnostics.get())) {
            std::string detail = "tick=" + std::to_string(ticks)
                    + ";before-phase=" + std::to_string(static_cast<int>(beforePhase));
#ifdef __linux__
            for (const auto &record: fifo.drain())
                detail += ";event=" + std::to_string(record.event) + ",a=" + std::to_string(record.a)
                        + ",b=" + std::to_string(record.b) + ",c=" + std::to_string(record.c)
                        + ",dropped=" + std::to_string(record.dropped);
#endif
            Duel6::Test::fail("captured configuration publication", __FILE__, __LINE__,
                    "level=" + requested.fixedLevel + ";" + detail);
        }
        D6R_REQUIRE(deliveryValid);
        if (ticks % (60u * FixedTickRate) == 0)
            std::cout << "Captured configuration progress: tick=" << ticks << ";frames=" << frames
                      << ";events=" << events << ";pickup-creations=" << pickupCreations << '\n';
        if (client.version() != beforeVersion) {
            if (controller.match() && beforePhase == MatchPhase::ActiveRound
                && controller.match()->phase() == beforePhase) {
                D6R_REQUIRE_EQ(Tick(3), ticks - lastPublicationTick);
                ++pacedPublications;
            }
            lastPublicationTick = ticks;
        }
    }
    std::cout << "Captured configuration: level=" << requested.fixedLevel << ";ticks=" << ticks
              << ";active-ticks=" << activeTicks << ";paced-publications=" << pacedPublications
              << ";frames=" << frames << ";events=" << events << ";pickup-creations=" << pickupCreations
              << ";max-payload-bytes=" << maxPayload << '\n';
    if (!controlledCompletion) {
        D6R_REQUIRE(activeTicks >= ObservationTicks);
        D6R_REQUIRE(pacedPublications >= ObservationTicks / 3);
        D6R_REQUIRE(pickupCreations > 0);
        D6R_REQUIRE(controller.stage() == HostedMatchStage::MatchActive);
        return;
    }
    if (controller.stage() != HostedMatchStage::FinalSummary) {
        std::string detail = "tick=" + std::to_string(ticks) + ";predator=" + std::to_string(predator)
                + ";submerged=" + std::to_string(observedSubmerged)
                + ";death=" + std::to_string(observedPredatorDeath);
        if (controller.match()) {
            detail += ";phase=" + std::to_string(static_cast<int>(controller.match()->phase()));
            for (const auto &player: controller.match()->canonicalWorldSnapshot()->players)
                detail += ";player=" + std::to_string(player.playerId) + ",alive=" + std::to_string(player.alive)
                        + ",x=" + std::to_string(player.positionX) + ",y=" + std::to_string(player.positionY);
        }
        Duel6::Test::fail("controlled liquid natural FinalSummary", __FILE__, __LINE__, detail);
    }
    D6R_REQUIRE(movementSubmitted && observedSubmerged && observedPredatorDeath);
    D6R_REQUIRE(controller.currentSessionResult());
    const auto &result = *controller.currentSessionResult();
    D6R_REQUIRE(result.state == ResultState::Completed);
    D6R_REQUIRE_EQ(1u, result.completedRounds);
    D6R_REQUIRE_EQ(15u, result.players.size());
    D6R_REQUIRE_EQ(14u, result.finalWinnerPlayerIds.size());
    D6R_REQUIRE(!result.finalNoWinner);
    D6R_REQUIRE(client.state() && client.state()->phase == R::Phase::FinalSummary);
    requireCumulativeScoreMatchesResult(*client.state(), result);
    for (const auto &player: players) {
        D6R_REQUIRE_EQ(player.displayName, resultPlayer(result, player.playerId).displayName);
        const bool winner = std::find(result.finalWinnerPlayerIds.begin(), result.finalWinnerPlayerIds.end(),
                player.playerId) != result.finalWinnerPlayerIds.end();
        D6R_REQUIRE_EQ(player.playerId != predator, winner);
        D6R_REQUIRE_EQ(player.playerId == predator ? 1 : 0, resultPlayer(result, player.playerId).statistics.deaths);
    }
    R::ReplicatedState recovered;
    const auto full = R::deserializeReplicationFrame(R::serializeReplicationSnapshot(*controller.currentSnapshot()));
    D6R_REQUIRE(full && full->snapshot && recovered.apply(*full->snapshot) == R::ApplyResult::Applied);
    D6R_REQUIRE(recovered.takePresentationEvents().empty());
    D6R_REQUIRE(recovered.state()->phase == R::Phase::FinalSummary);
    requireCumulativeScoreMatchesResult(*recovered.state(), result);
    const auto retained = *serializeSessionResult(result);
    D6R_REQUIRE(controller.returnToLobby(1));
    D6R_REQUIRE(deliveryValid && client.state()->phase == R::Phase::Lobby && client.state()->result.available);
    D6R_REQUIRE(controller.currentSessionResult() && controller.retainsCompletedResult());
    D6R_REQUIRE_EQ(retained, *serializeSessionResult(*controller.currentSessionResult()));
    requireCumulativeScoreMatchesResult(*client.state(), result);
    std::cout << "Controlled liquid completion: predator=" << predator
              << ";completed-rounds=1;winners=14;rows=15;fresh-recovery-events=0;following-lobby-retained=true\n";
}
}

D6R_TEST_CASE("Captured configuration Duel16 publishes fifteen-player maximum-name Predator for 181 seconds") {
    verifyCapturedPredatorConfiguration(false);
}

D6R_TEST_CASE("Captured configuration controlled liquid completes fifteen-player maximum-name Predator naturally") {
    verifyCapturedPredatorConfiguration(true);
}

D6R_TEST_CASE("REP-017 REP-025 production canonical one-round survival publishes FinalSummary and retained FollowingMatch result") {
    ProductionCanonicalFixture fixture(1);
    D6R_REQUIRE(fixture.driveToTerminal());
    D6R_REQUIRE(fixture.controller.currentSessionResult().has_value());
    const SessionResult &result = *fixture.controller.currentSessionResult();
    D6R_REQUIRE(result.state == ResultState::Completed);
    D6R_REQUIRE_EQ(1, result.completedRounds);
    D6R_REQUIRE(resultPlayer(result, 102).statistics.survivalTicks > 0);
    D6R_REQUIRE(result.rounds[0].rosterOrder == std::vector<Identity>({101, 102}));

    const auto states = deliveredStates(fixture.payloads);
    const auto *summary = lastPhase(states, R::Phase::FinalSummary);
    const auto *following = lastPhase(states, R::Phase::Lobby);
    D6R_REQUIRE(summary != nullptr);
    D6R_REQUIRE(following != nullptr && following->result.available);
    D6R_REQUIRE_EQ(std::string("Completed"), following->result.state);
    requireCumulativeScoreMatchesResult(*summary, result);
    requireCumulativeScoreMatchesResult(*following, result);
}

D6R_TEST_CASE("REP-017 REP-025 production canonical three-round result publishes cumulative score and preserves roster history matrices") {
    ProductionCanonicalFixture fixture(3);
    D6R_REQUIRE(fixture.driveToTerminal());
    D6R_REQUIRE(fixture.controller.currentSessionResult().has_value());
    const SessionResult &result = *fixture.controller.currentSessionResult();
    D6R_REQUIRE(result.state == ResultState::Completed);
    D6R_REQUIRE_EQ(3, result.completedRounds);
    D6R_REQUIRE_EQ(std::size_t{3}, result.rounds.size());
    for (const auto &round: result.rounds)
        D6R_REQUIRE(round.rosterOrder == std::vector<Identity>({101, 102}));
    for (const auto &row: result.players) {
        D6R_REQUIRE_EQ(std::size_t{3}, row.rounds.size());
        D6R_REQUIRE_EQ(1, row.rounds[0].roundsPlayed);
        D6R_REQUIRE_EQ(1, row.rounds[1].roundsPlayed);
        D6R_REQUIRE_EQ(1, row.rounds[2].roundsPlayed);
    }

    const auto states = deliveredStates(fixture.payloads);
    const auto *summary = lastPhase(states, R::Phase::FinalSummary);
    const auto *following = lastPhase(states, R::Phase::Lobby);
    D6R_REQUIRE(summary != nullptr);
    D6R_REQUIRE(following != nullptr && following->result.available);
    requireCumulativeScoreMatchesResult(*summary, result);
    requireCumulativeScoreMatchesResult(*following, result);
    bool exposesDistinctRoundAndCumulativeScore = false;
    for (const auto &row: result.players) {
        const auto &score = scorePlayer(*summary, row.playerId);
        D6R_REQUIRE_EQ(row.rounds.back().totalPoints(), score.roundPoints);
        D6R_REQUIRE_EQ(row.statistics.totalPoints(), score.cumulativePoints);
        exposesDistinctRoundAndCumulativeScore |= score.roundPoints != score.cumulativePoints;
    }
    D6R_REQUIRE(exposesDistinctRoundAndCumulativeScore);
}

D6R_TEST_CASE("NET-SOLO production removal retains scored first round through normal completion") {
    verifyProductionCanonicalSoloRemovalRetainsScore(0);
}

D6R_TEST_CASE("NET-SOLO production removal retains current score after an earlier completed round") {
    verifyProductionCanonicalSoloRemovalRetainsScore(1);
}

D6R_TEST_CASE("NET-SOLO production removal preserves earlier cumulative stats through completed no-winner match") {
    ProductionCanonicalFixture fixture(3);
    D6R_REQUIRE(fixture.driveToRound(2));
    AuthoritativeMatch *match = fixture.controller.match();
    D6R_REQUIRE(match != nullptr);
    D6R_REQUIRE_EQ(ActionResult::Accepted, match->submit({match->currentTick(), fixture.sequence++, 1, 0,
            ActionKind::RemovePlayer, 102, 0, 0}));
    D6R_REQUIRE(fixture.controller.observeMatchOutcome());
    D6R_REQUIRE(!fixture.controller.currentSessionResult());
    D6R_REQUIRE(fixture.finishSoloRounds());
    D6R_REQUIRE(fixture.controller.currentSessionResult().has_value());
    const SessionResult &result = *fixture.controller.currentSessionResult();
    D6R_REQUIRE(result.state == ResultState::Completed);
    D6R_REQUIRE(result.finalNoWinner);
    D6R_REQUIRE(result.finalWinnerPlayerIds.empty());
    D6R_REQUIRE(result.finalWinningTeam == Team::None);
    D6R_REQUIRE_EQ(3, result.completedRounds);
    D6R_REQUIRE_EQ(std::size_t{3}, result.rounds.size());
    D6R_REQUIRE(result.rounds[0].rosterOrder == std::vector<Identity>({101, 102}));
    for (const auto &row: result.players) {
        D6R_REQUIRE_EQ(std::size_t{3}, row.rounds.size());
        D6R_REQUIRE_EQ(1, row.rounds[0].roundsPlayed);
    }

    const auto states = deliveredStates(fixture.payloads);
    const auto *following = lastPhase(states, R::Phase::Lobby);
    D6R_REQUIRE(following != nullptr && following->result.available);
    D6R_REQUIRE_EQ(std::string("Completed"), following->result.state);
    D6R_REQUIRE(following->score.winner.noWinner);
    D6R_REQUIRE(following->score.winner.winnerPlayerIds.empty());
    requireCumulativeScoreMatchesResult(*following, result);
}

D6R_TEST_CASE("lobby mutation outcomes preserve canonical versions and remain usable after rejection") {
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101, 102}},
            {2, false, R::ConnectionState::Connected, true, {201, 202}}};
    const std::vector<PlayerDefinition> players = {
            {1, 101, "Host One", 0}, {1, 102, "Host Two", 1},
            {2, 201, "Guest One", 2}, {2, 202, "Guest Two", 3}};
    auto settings = config();
    settings.mode = Mode::TeamDeathmatch;
    settings.teamCount = 2;

    AuthoritativeReplication uninitialized(700);
    auto outcome = uninitialized.updateLobbyForConfiguration(participants, players, settings, "change");
    D6R_REQUIRE(outcome.outcome == CanonicalLobbyMutationOutcome::InternalFailure);
    D6R_REQUIRE(!outcome.update.has_value());
    D6R_REQUIRE_EQ(0u, uninitialized.replicator().version());

    AuthoritativeReplication replication(701);
    D6R_REQUIRE(replication.setLobby(1, participants, players, settings));
    const auto original = replication.fullSnapshot();
    D6R_REQUIRE(original.has_value());
    const auto originalBytes = R::serializeReplicationSnapshot(*original);

    outcome = replication.updateLobbyForConfiguration(participants, players, settings, "");
    D6R_REQUIRE(outcome.outcome == CanonicalLobbyMutationOutcome::Rejected);
    D6R_REQUIRE_EQ(original->version, replication.replicator().version());
    D6R_REQUIRE_EQ(originalBytes, R::serializeReplicationSnapshot(*replication.fullSnapshot()));

    auto invalidPlayers = players;
    invalidPlayers.back().playerId = invalidPlayers.front().playerId;
    outcome = replication.updateLobbyForConfiguration(participants, invalidPlayers, settings, "invalid roster");
    D6R_REQUIRE(outcome.outcome == CanonicalLobbyMutationOutcome::Rejected);
    D6R_REQUIRE_EQ(original->version, replication.replicator().version());
    D6R_REQUIRE_EQ(originalBytes, R::serializeReplicationSnapshot(*replication.fullSnapshot()));

    auto changedPlayers = players;
    changedPlayers[0].displayName = "Renamed Host";
    std::swap(changedPlayers[0].rosterOrder, changedPlayers[1].rosterOrder);
    auto changedSettings = settings;
    changedSettings.teamCount = 3;
    outcome = replication.updateLobbyForConfiguration(
            participants, changedPlayers, changedSettings, "settings names roster");
    D6R_REQUIRE(outcome.outcome == CanonicalLobbyMutationOutcome::Committed);
    D6R_REQUIRE(outcome.update.has_value());
    D6R_REQUIRE_EQ(original->version + 1, replication.replicator().version());
    const auto changed = replication.fullSnapshot();
    D6R_REQUIRE(changed.has_value());
    D6R_REQUIRE_EQ(std::string("Renamed Host"), changed->state.players[0].displayName);
    D6R_REQUIRE_EQ(1u, changed->state.players[0].rosterPosition);
    D6R_REQUIRE_EQ(3u, changed->state.settings.teamCount);
    D6R_REQUIRE_EQ((std::vector<std::int64_t>{0, 0, 0}), changed->state.score.teamTotals);
    D6R_REQUIRE_EQ((std::vector<std::uint8_t>{1, 2, 3}), changed->state.score.teamRanking);
    for (const auto &participant: changed->state.participants) D6R_REQUIRE(!participant.ready);

    const std::vector<R::ParticipantState> hostOnlyParticipants = {
            {1, true, R::ConnectionState::Connected, false, {101, 102}}};
    const std::vector<PlayerDefinition> hostOnlyPlayers = {
            changedPlayers[0], changedPlayers[1]};
    outcome = replication.updateLobbyForConfiguration(
            hostOnlyParticipants, hostOnlyPlayers, changedSettings, "guest left");
    D6R_REQUIRE(outcome.outcome == CanonicalLobbyMutationOutcome::Committed);
    const auto removed = replication.fullSnapshot();
    D6R_REQUIRE(removed.has_value());
    const auto removedBytes = R::serializeReplicationSnapshot(*removed);

    outcome = replication.updateLobbyForConfiguration(
            participants, changedPlayers, changedSettings, "reuse removed identities");
    D6R_REQUIRE(outcome.outcome == CanonicalLobbyMutationOutcome::PublicationFailure);
    D6R_REQUIRE(!outcome.update.has_value());
    D6R_REQUIRE_EQ(removed->version, replication.replicator().version());
    D6R_REQUIRE_EQ(removedBytes, R::serializeReplicationSnapshot(*replication.fullSnapshot()));

    auto subsequentlyUsable = hostOnlyPlayers;
    subsequentlyUsable[0].displayName = "Still Usable";
    outcome = replication.updateLobbyForConfiguration(
            hostOnlyParticipants, subsequentlyUsable, changedSettings, "valid after failure");
    D6R_REQUIRE(outcome.outcome == CanonicalLobbyMutationOutcome::Committed);
    D6R_REQUIRE_EQ(removed->version + 1, replication.replicator().version());
    D6R_REQUIRE_EQ(std::string("Still Usable"), replication.fullSnapshot()->state.players[0].displayName);

    const auto usableVersion = replication.replicator().version();
    replication.publisher.currentVersion = (std::numeric_limits<R::StateVersion>::max)();
    const auto maximumVersionBytes = R::serializeReplicationSnapshot(*replication.fullSnapshot());
    outcome = replication.updateLobbyForConfiguration(
            hostOnlyParticipants, subsequentlyUsable, changedSettings, "version boundary");
    D6R_REQUIRE(outcome.outcome == CanonicalLobbyMutationOutcome::VersionFailure);
    D6R_REQUIRE(!outcome.update.has_value());
    D6R_REQUIRE_EQ((std::numeric_limits<R::StateVersion>::max)(), replication.replicator().version());
    D6R_REQUIRE_EQ(maximumVersionBytes, R::serializeReplicationSnapshot(*replication.fullSnapshot()));
    replication.publisher.currentVersion = usableVersion;
    subsequentlyUsable[1].displayName = "Usable After Version Failure";
    outcome = replication.updateLobbyForConfiguration(
            hostOnlyParticipants, subsequentlyUsable, changedSettings, "valid after version failure");
    D6R_REQUIRE(outcome.outcome == CanonicalLobbyMutationOutcome::Committed);
    D6R_REQUIRE_EQ(usableVersion + 1, replication.replicator().version());
    D6R_REQUIRE_EQ(std::string("Usable After Version Failure"),
                   replication.fullSnapshot()->state.players[1].displayName);
}

D6R_TEST_CASE("controller classifies every external failure and rolls back readiness and canonical state") {
    using Duel6::Network::Lifecycle::HostSessionLifecycle;
    using Duel6::Network::Lifecycle::ParticipantAction;
    using Duel6::Network::Lifecycle::ParticipantActionKind;
    using Duel6::Network::Lifecycle::ReadinessMutationOutcome;

    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101, 102}},
            {2, false, R::ConnectionState::Connected, true, {201, 202}}};
    const std::vector<PlayerDefinition> players = {
            {1, 101, "Host One", 0}, {1, 102, "Host Two", 1},
            {2, 201, "Guest One", 2}, {2, 202, "Guest Two", 3}};
    auto settings = config();
    settings.mode = Mode::TeamDeathmatch;
    settings.teamCount = 2;
    AuthoritativeHostedMatchController controller(1, {}, 702);
    D6R_REQUIRE(controller.initializeReplication(participants, players, settings));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE(controller.setParticipantReady(1, true));
    D6R_REQUIRE(controller.setParticipantReady(2, true));

    auto nextSettings = settings;
    nextSettings.teamCount = 3;
    auto nextPlayers = players;
    nextPlayers[0].displayName = "Changed";
    std::swap(nextPlayers[0].rosterOrder, nextPlayers[1].rosterOrder);
    const auto baseline = controller.currentSnapshot();
    D6R_REQUIRE(baseline.has_value());
    const auto baselineBytes = R::serializeReplicationSnapshot(*baseline);

    controller.replication.publisher.currentVersion = (std::numeric_limits<R::StateVersion>::max)();
    const auto maximumControllerBytes = R::serializeReplicationSnapshot(*controller.currentSnapshot());
    bool externalCalled = false;
    D6R_REQUIRE(controller.commitLobbyConfiguration(
            participants, nextPlayers, nextSettings, "version boundary", [&] {
                externalCalled = true;
                return LobbyCommitOutcome::Committed;
            }) == LobbyCommitOutcome::VersionFailure);
    D6R_REQUIRE(!externalCalled);
    D6R_REQUIRE_EQ(maximumControllerBytes,
                   R::serializeReplicationSnapshot(*controller.currentSnapshot()));
    D6R_REQUIRE(controller.participantReady(1));
    D6R_REQUIRE(controller.participantReady(2));
    controller.replication.publisher.currentVersion = baseline->version;

    for (const auto failure: {LobbyCommitOutcome::Rejected,
                              LobbyCommitOutcome::LifecycleFailure,
                              LobbyCommitOutcome::PublicationFailure,
                              LobbyCommitOutcome::VersionFailure,
                              LobbyCommitOutcome::InternalFailure}) {
        D6R_REQUIRE(controller.commitLobbyConfiguration(
                participants, nextPlayers, nextSettings, "typed failure",
                [failure] { return failure; }) == failure);
        D6R_REQUIRE_EQ(baseline->version, controller.currentSnapshot()->version);
        D6R_REQUIRE_EQ(baselineBytes, R::serializeReplicationSnapshot(*controller.currentSnapshot()));
        D6R_REQUIRE(controller.participantReady(1));
        D6R_REQUIRE(controller.participantReady(2));
    }
    D6R_REQUIRE(controller.commitLobbyConfiguration(
            participants, nextPlayers, nextSettings, "missing callback", {})
                == LobbyCommitOutcome::InternalFailure);
    D6R_REQUIRE(controller.commitLobbyConfiguration(
            participants, nextPlayers, nextSettings, "", [] {
                return LobbyCommitOutcome::Committed;
            }) == LobbyCommitOutcome::Rejected);

    HostSessionLifecycle lifecycle(702, 1, 10, {101, 102});
    D6R_REQUIRE(lifecycle.admitGuest(2, 20, {201, 202}, true).has_value());
    D6R_REQUIRE(lifecycle.setReadyTransactional(1, 10, true) == ReadinessMutationOutcome::Committed);
    D6R_REQUIRE(lifecycle.setReadyTransactional(2, 20, true) == ReadinessMutationOutcome::Committed);
    D6R_REQUIRE(lifecycle.allConnectedAndReady());
    const ParticipantAction rejectedAction{702, 2, ParticipantActionKind::ConfigurationChanged};
    D6R_REQUIRE(controller.commitLobbyConfiguration(
            participants, nextPlayers, nextSettings, "rejected lifecycle", [&] {
                const auto result = lifecycle.applyParticipantReadinessAction(rejectedAction, 99);
                return result == ReadinessMutationOutcome::Rejected
                       ? LobbyCommitOutcome::Rejected : LobbyCommitOutcome::InternalFailure;
            }) == LobbyCommitOutcome::Rejected);
    D6R_REQUIRE(lifecycle.allConnectedAndReady());
    D6R_REQUIRE_EQ(baselineBytes, R::serializeReplicationSnapshot(*controller.currentSnapshot()));

    const ParticipantAction acceptedAction{702, 2, ParticipantActionKind::ConfigurationChanged};
    D6R_REQUIRE(controller.commitLobbyConfiguration(
            participants, nextPlayers, nextSettings, "valid configuration", [&] {
                return lifecycle.applyParticipantReadinessAction(acceptedAction, 20)
                               == ReadinessMutationOutcome::Committed
                       ? LobbyCommitOutcome::Committed : LobbyCommitOutcome::LifecycleFailure;
            }) == LobbyCommitOutcome::Committed);
    D6R_REQUIRE(!lifecycle.ready(1));
    D6R_REQUIRE(!lifecycle.ready(2));
    D6R_REQUIRE(!controller.participantReady(1));
    D6R_REQUIRE(!controller.participantReady(2));
    const auto committed = controller.currentSnapshot();
    D6R_REQUIRE(committed.has_value());
    D6R_REQUIRE_EQ(baseline->version + 1, committed->version);
    D6R_REQUIRE_EQ(3u, committed->state.settings.teamCount);
    D6R_REQUIRE_EQ(std::string("Changed"), committed->state.players[0].displayName);
    D6R_REQUIRE_EQ(1u, committed->state.players[0].rosterPosition);
    D6R_REQUIRE_EQ((std::vector<std::int64_t>{0, 0, 0}), committed->state.score.teamTotals);
    D6R_REQUIRE_EQ((std::vector<std::uint8_t>{1, 2, 3}), committed->state.score.teamRanking);
    for (std::size_t index = 0; index < players.size(); ++index) {
        D6R_REQUIRE_EQ(players[index].playerId, committed->state.players[index].playerId);
        D6R_REQUIRE_EQ(players[index].participantId, committed->state.players[index].ownerParticipantId);
    }

    D6R_REQUIRE(controller.commitParticipantReady(1, true, [] {
        return LobbyCommitOutcome::Committed;
    }) == LobbyCommitOutcome::Committed);
    const auto readyVersion = controller.currentSnapshot()->version;
    D6R_REQUIRE(controller.participantReady(1));
    D6R_REQUIRE(controller.commitParticipantReady(1, false, [] {
        return LobbyCommitOutcome::LifecycleFailure;
    }) == LobbyCommitOutcome::LifecycleFailure);
    D6R_REQUIRE(controller.participantReady(1));
    D6R_REQUIRE_EQ(readyVersion, controller.currentSnapshot()->version);
    D6R_REQUIRE(controller.commitParticipantReady(1, false, [] {
        return LobbyCommitOutcome::Committed;
    }) == LobbyCommitOutcome::Committed);
    D6R_REQUIRE(!controller.participantReady(1));
    D6R_REQUIRE_EQ(readyVersion + 1, controller.currentSnapshot()->version);
}

D6R_TEST_CASE("staged lobby allocation and callback failures are internal transactional and retryable") {
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    const auto players = roster(2);
    auto settings = config();

    AuthoritativeReplication replication(801);
    D6R_REQUIRE(replication.setLobby(1, participants, players, settings));
    const auto replicationBefore = R::serializeReplicationSnapshot(*replication.fullSnapshot());
    {
        ScopedAllocationFailure failure(0);
        const auto result = replication.updateLobbyForConfiguration(
                participants, players, settings, "copy allocation failure");
        D6R_REQUIRE(result.outcome == CanonicalLobbyMutationOutcome::InternalFailure);
        D6R_REQUIRE(!result.update);
    }
    D6R_REQUIRE_EQ(replicationBefore,
                   R::serializeReplicationSnapshot(*replication.fullSnapshot()));
    const auto retry = replication.updateLobbyForConfiguration(
            participants, players, settings, "retry after allocation failure");
    D6R_REQUIRE(retry.outcome == CanonicalLobbyMutationOutcome::Committed);
    D6R_REQUIRE_EQ(2u, replication.replicator().version());

    AuthoritativeHostedMatchController controller(1, {}, 802);
    D6R_REQUIRE(controller.initializeReplication(participants, players, settings));
    D6R_REQUIRE(controller.markServiceReady());
    D6R_REQUIRE(controller.setParticipantReady(1, true));
    D6R_REQUIRE(controller.setParticipantReady(2, true));
    const auto before = R::serializeReplicationSnapshot(*controller.currentSnapshot());
    const auto beforeVersion = controller.currentSnapshot()->version;
    {
        ScopedAllocationFailure failure(0);
        const auto prepared = controller.prepareLobbyConfiguration(
                participants, players, settings, "controller copy allocation failure");
        D6R_REQUIRE(prepared.outcome == LobbyCommitOutcome::InternalFailure);
        D6R_REQUIRE(!prepared.mutation);
    }
    D6R_REQUIRE_EQ(before, R::serializeReplicationSnapshot(*controller.currentSnapshot()));
    D6R_REQUIRE(controller.participantReady(1) && controller.participantReady(2));

    D6R_REQUIRE(controller.commitParticipantReady(1, false, ThrowingCopyPreflight{})
                == LobbyCommitOutcome::InternalFailure);
    D6R_REQUIRE_EQ(beforeVersion, controller.currentSnapshot()->version);
    D6R_REQUIRE_EQ(before, R::serializeReplicationSnapshot(*controller.currentSnapshot()));
    D6R_REQUIRE(controller.participantReady(1) && controller.participantReady(2));

    int callbackCalls = 0;
    NoncopyablePreflight noncopyable(callbackCalls);
    D6R_REQUIRE(controller.commitParticipantReady(1, false, noncopyable)
                == LobbyCommitOutcome::Committed);
    D6R_REQUIRE_EQ(1, callbackCalls);
    D6R_REQUIRE(!controller.participantReady(1));
    D6R_REQUIRE_EQ(beforeVersion + 1, controller.currentSnapshot()->version);
}

D6R_TEST_CASE("prepared lobby tokens are owner scoped single use and commit one strict version") {
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, false, {101}},
            {2, false, R::ConnectionState::Connected, false, {102}}};
    auto players = roster(2);
    auto settings = config();
    AuthoritativeHostedMatchController first(1, {}, 811);
    AuthoritativeHostedMatchController second(1, {}, 812);
    for (auto *controller: {&first, &second}) {
        D6R_REQUIRE(controller->initializeReplication(participants, players, settings));
        D6R_REQUIRE(controller->markServiceReady());
    }

    auto wrongOwner = first.prepareParticipantReady(1, true);
    D6R_REQUIRE(wrongOwner.outcome == LobbyCommitOutcome::Committed && wrongOwner.mutation);
    auto wrongOwnerToken = std::move(*wrongOwner.mutation);
    D6R_REQUIRE(second.commitPreparedLobbyMutation(std::move(wrongOwnerToken))
                == LobbyCommitOutcome::InternalFailure);
    D6R_REQUIRE_EQ(1u, first.currentSnapshot()->version);
    D6R_REQUIRE_EQ(1u, second.currentSnapshot()->version);
    D6R_REQUIRE(!first.participantReady(1) && !second.participantReady(1));

    auto stale = first.prepareParticipantReady(1, true);
    auto winner = first.prepareParticipantReady(2, true);
    D6R_REQUIRE(stale.mutation && winner.mutation);
    const auto baseline = first.currentSnapshot()->version;
    auto winnerToken = std::move(*winner.mutation);
    D6R_REQUIRE(first.commitPreparedLobbyMutation(std::move(winnerToken))
                == LobbyCommitOutcome::Committed);
    D6R_REQUIRE_EQ(baseline + 1, first.currentSnapshot()->version);
    D6R_REQUIRE(first.participantReady(2));
    D6R_REQUIRE(!first.participantReady(1));
    D6R_REQUIRE(first.commitPreparedLobbyMutation(std::move(winnerToken))
                == LobbyCommitOutcome::InternalFailure);
    D6R_REQUIRE(first.commitPreparedLobbyMutation(std::move(*stale.mutation))
                == LobbyCommitOutcome::InternalFailure);
    D6R_REQUIRE_EQ(baseline + 1, first.currentSnapshot()->version);
    D6R_REQUIRE(first.participantReady(2) && !first.participantReady(1));

    auto moved = first.prepareParticipantReady(1, true);
    D6R_REQUIRE(moved.mutation);
    auto movedToken = std::move(*moved.mutation);
    D6R_REQUIRE(first.commitPreparedLobbyMutation(std::move(*moved.mutation))
                == LobbyCommitOutcome::InternalFailure);
    D6R_REQUIRE(first.commitPreparedLobbyMutation(std::move(movedToken))
                == LobbyCommitOutcome::Committed);
    D6R_REQUIRE_EQ(baseline + 2, first.currentSnapshot()->version);
    D6R_REQUIRE(first.participantReady(1) && first.participantReady(2));
}

D6R_TEST_CASE("prepared lobby configuration owns input views and commits a valid move exactly once") {
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, true, {101}},
            {2, false, R::ConnectionState::Connected, true, {102}}};
    auto players = roster(2);
    auto settings = config();
    AuthoritativeHostedMatchController controller(1, {}, 821);
    D6R_REQUIRE(controller.initializeReplication(participants, players, settings));
    D6R_REQUIRE(controller.markServiceReady());

    auto proposedPlayers = players;
    std::swap(proposedPlayers[0].rosterOrder, proposedPlayers[1].rosterOrder);
    proposedPlayers[0].displayName = "Prepared Name";
    std::string reason = "Owned reason text";
    const auto baseline = controller.currentSnapshot()->version;
    auto prepared = controller.prepareLobbyConfiguration(
            participants, proposedPlayers, settings, std::string_view(reason));
    D6R_REQUIRE(prepared.outcome == LobbyCommitOutcome::Committed && prepared.mutation);
    reason.assign("destroyed source");
    proposedPlayers[0].displayName.assign("destroyed player source");
    proposedPlayers[0].rosterOrder = 0;
    auto token = std::move(*prepared.mutation);
    D6R_REQUIRE(controller.commitPreparedLobbyMutation(std::move(token))
                == LobbyCommitOutcome::Committed);
    const auto committed = controller.currentSnapshot();
    D6R_REQUIRE_EQ(baseline + 1, committed->version);
    D6R_REQUIRE_EQ(std::string("Owned reason text"), committed->state.messages.status);
    D6R_REQUIRE_EQ(std::string("Prepared Name"), committed->state.players[0].displayName);
    D6R_REQUIRE_EQ(1u, committed->state.players[0].rosterPosition);
    const auto bytes = R::serializeReplicationSnapshot(*committed);
    D6R_REQUIRE(controller.commitPreparedLobbyMutation(std::move(token))
                == LobbyCommitOutcome::InternalFailure);
    D6R_REQUIRE_EQ(baseline + 1, controller.currentSnapshot()->version);
    D6R_REQUIRE_EQ(bytes, R::serializeReplicationSnapshot(*controller.currentSnapshot()));
}

D6R_TEST_CASE("prepared lobby token cannot bind to a same-address replacement owner") {
    const std::vector<R::ParticipantState> participants = {
            {1, true, R::ConnectionState::Connected, false, {101}},
            {2, false, R::ConnectionState::Connected, false, {102}}};
    const auto players = roster(2);
    const auto settings = config();
    SameAddressOwner<AuthoritativeHostedMatchController> storage;
    auto *original = storage.construct(1, MatchRuntimeDependencies{}, Identity{901});
    D6R_REQUIRE(original->initializeReplication(participants, players, settings));
    D6R_REQUIRE(original->markServiceReady());
    auto old = original->prepareParticipantReady(1, true);
    D6R_REQUIRE(old.outcome == LobbyCommitOutcome::Committed && old.mutation);
    const auto originalAddress = original;

    auto *replacement = storage.replace(1, MatchRuntimeDependencies{}, Identity{901});
    D6R_REQUIRE_EQ(static_cast<const void *>(originalAddress),
                   static_cast<const void *>(replacement));
    D6R_REQUIRE(replacement->initializeReplication(participants, players, settings));
    D6R_REQUIRE(replacement->markServiceReady());
    const auto baseline = replacement->currentSnapshot();
    D6R_REQUIRE(baseline.has_value());
    const auto baselineBytes = R::serializeReplicationSnapshot(*baseline);
    D6R_REQUIRE_EQ(1u, baseline->version);
    D6R_REQUIRE(!replacement->participantReady(1));

    D6R_REQUIRE(replacement->commitPreparedLobbyMutation(std::move(*old.mutation))
                == LobbyCommitOutcome::InternalFailure);
    D6R_REQUIRE_EQ(1u, replacement->currentSnapshot()->version);
    D6R_REQUIRE_EQ(baselineBytes,
                   R::serializeReplicationSnapshot(*replacement->currentSnapshot()));
    D6R_REQUIRE(!replacement->participantReady(1));
    D6R_REQUIRE(!replacement->participantReady(2));

    auto fresh = replacement->prepareParticipantReady(1, true);
    D6R_REQUIRE(fresh.outcome == LobbyCommitOutcome::Committed && fresh.mutation);
    D6R_REQUIRE(replacement->commitPreparedLobbyMutation(std::move(*fresh.mutation))
                == LobbyCommitOutcome::Committed);
    D6R_REQUIRE_EQ(2u, replacement->currentSnapshot()->version);
    D6R_REQUIRE(replacement->participantReady(1));
    D6R_REQUIRE(!replacement->participantReady(2));
}
}
