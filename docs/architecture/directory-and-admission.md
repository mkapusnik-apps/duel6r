# Directory and admission implementation notes

This document describes implementation choices for issue #98. The requirements in
[the directory contract](../networking/host-directory.md) and
[network play](../networking/session-play.md) remain authoritative. These notes are
not a release-readiness or deployment claim.

## Configuration and independence

The CMake cache option `D6R_DIRECTORY_DEFAULT_URL` defaults to empty for
unchannelled builds. Distribution workflows select `https://staging.duel.netusite.cz`
for nightly clients and `https://duel.netusite.cz` for release clients, including
manual release-workflow invocations. This selection is independent of
`CMAKE_BUILD_TYPE`; both channels may use `Release` optimization. The experimental
macOS network application uses the same selector and directory client, with pinned
private libcurl using OpenSSL and Apple SecTrust rather than a Homebrew curl fallback.

A present `D6R_DIRECTORY_URL` overrides the compiled origin. A present empty or
invalid value makes the directory unavailable without fallback; only an absent
variable selects the compiled origin. An unchannelled build without an override
therefore has no directory origin. Requests never switch channels after failure.
Certificate-chain and hostname verification are mandatory; redirects, URL
credentials, and implicit proxy configuration are not accepted. Directory
unavailability is not a networking or Local Play failure. The approved
[directory deployment contract](../networking/host-directory.md#directory-deployment)
owns domain and selection requirements for the environments described in the
[deployment runbook](../operations/directory-cloud-run.md).

For explicit local development only, `D6R_DIRECTORY_ALLOW_HTTP=1` permits an origin
beginning with `http://127.0.0.1:`. This exception is not for deployment or LAN
credentials. The client requires libcurl's asynchronous resolver support so DNS
does not defeat its request deadline.

Local Play does not construct a publisher or issue browser requests. Publication
starts only after supervised host readiness and a valid authoritative snapshot.
The publisher has one worker, coalesces state changes, attempts renewal every
20 seconds, and gives publication requests a three-second deadline. Directory
failure does not own the simulation or transport lifecycle. Shutdown attempts
removal with a one-second deadline; lease expiry handles missed removal.

## Directory contract

Legacy player-hosted-only reads use `/v1/listings`; the unreleased mixed contract uses `/v2/listings`, `mixed-v2` and `m2_` cursors. Its atomic common-password update keeps hosting explicit and permits only `none`/`password` consistent with `passwordRequired`. Retired Invite records are excluded safely or fail closed, not reinterpreted; existing lease expiry handles them without a running database migration or v3 compatibility adapter. Registration returns a random listing identifier
and a distinct 256-bit owner bearer credential. Firestore stores a SHA-256 digest
of that high-entropy credential, not a player password. Owner mutation requires
the credential and the current `If-Match` revision. Transactions prevent concurrent
writers from silently overwriting one another. Expired and incorrectly owned
records use the same rejection outcome.

The active query orders by the Firestore timestamp `leaseExpiry` and document ID,
excluding expired history before fetching at most 26 records for a 25-row page.
The bounded cursor contains that ordering tuple. Renewal can move a listing to a
later page: this is a live view, not a frozen traversal. Selection uses the stable
listing/session identity, not a row number. Reads recheck expiry after query
completion. Optional TTL cleanup on `leaseExpiry` is storage retention only; it is
not required for read correctness. The approved cloud setup enables it separately
for each named database; see the deployment runbook.

Body size is limited to 2 KiB; HTTP header size to 4 KiB; per-instance concurrent
work to 32 and connections to 64. Responses time out after eight seconds without
releasing unfinished database work from the concurrency counter. Shared quotas
admit at most 30 registrations, 240 page reads, and 600 mutations per minute.
Rejected quota transactions still cost database work. Deployment ingress,
instance scaling, billing controls, and abuse monitoring remain operational
requirements, not guarantees supplied by these application quotas.

## Password and credential protection

Both hosting kinds use the same maintained raw-socket EC-JPAKE channel for Password and No password. The user approved the existing player-hosted trust level for dedicated operation: no mandatory gameplay certificate frontend or endpoint verification remains. This is a fixed common profile, not fallback after certificate failure. No raw password or reusable proof enters application frames. The existing absolute connection deadline covers resolution, channel, admission and initial state without restarting between stages.

The dedicated listener accepts this channel directly and rejects the retired PROXY option; source accounting uses the accepted TCP peer. All gameplay framing traverses PAKE protection. Current bounds, cancellation, key budgets and serialized record operations remain required. NET-PASS-011–018 retain password validation, protected operator file, erasure and reserved reconnect storage. Owned player-host startup IPC remains the configuration exception, not a remote settings frame; controllers cannot manage the dedicated password. Directory HTTPS/native certificate trust is separate and unchanged.

The native channel uses Mbed TLS 3.6.7 LTS's built-in TLS EC-JPAKE implementation:
TLS 1.2, P-256/SHA-256 PAKE and `TLS_ECJPAKE_WITH_AES_128_CCM_8`. Upstream labels
this Thread ciphersuite experimental. The record authentication tag is **64 bits**;
it must not be described as 128-bit authentication. There is no custom PAKE,
password-hash challenge protocol, raw-password PSK substitution, certificate
fallback, plaintext fallback, session ticket, session-cache resumption,
renegotiation, or early-data path. Both platform artifacts require actual matching
and mismatching-password handshake checks, not symbol-presence checks.

The configured library must enable EC-JPAKE, TLS 1.2, client/server support, P-256,
SHA-256, AES-CCM, system entropy and CTR-DRBG. TLS 1.3 and PSA-backed TLS are disabled
for this private profile. Each connection owns its TLS, entropy and DRBG contexts;
record operations are serialized. Configured headers and compiled libraries must
match. The application uses the Apache-2.0 licensing option; distribution must
retain applicable notices. The 3.6 LTS branch's support ends in March 2027, requiring
a supported-version migration before then. The developer and repository maintainers
own this migration before March 2027.

Secure networking requires x86-64 AES-NI or Linux AArch64 with ARM AES and ASIMD
capabilities (the approved Raspberry Pi 5 64-bit extension). The private library
selects `MBEDTLS_AESNI_C` on x86-64 or `MBEDTLS_AESCE_C` on Linux AArch64, always
with `MBEDTLS_AES_USE_HARDWARE_ONLY`, excluding software table AES.
The application checks CPUID leaf 1's AES bit on x86-64, or the Linux
`getauxval(AT_HWCAP)` AES and ASIMD bits on AArch64, **before any Mbed context
initialization, entropy polling or CTR-DRBG seeding**. Unavailable capabilities
fail closed. No global ARM crypto instruction requirement may bypass this check.
This covers both CCM record encryption and CTR-DRBG's AES use. There is
no software-AES fallback. Missing capability disables secure connection/listener
startup with fixed local feedback; Local Play is unaffected. Tests may restrict
hardware capability but cannot override a negative physical CPU check. This is
an AES dispatch guarantee, not a claim that every operation in the application
has been proven constant-time.

Each connection is limited to 2^20 TLS records per direction, 1 GiB of TLS
application plaintext per direction (including game framing), and 30 minutes from
creation, whichever is reached first. Record counts include handshake records and
are tracked across partial socket operations, not inferred from application calls.
The first authentication/decryption failure ends the channel. These caps limit key
exposure; they do not increase the tag length or provide public-service hardening.
Exhaustion closes the transport and an admitted guest must use the existing
reserved reconnect flow with a fresh PAKE/key exchange. It cannot silently reuse
keys, allocate new players, reset a world, or declare intentional host end.

Receive draining is conditional on the maintained SDK permitting further operations on the secure context. A fatal inner secure-context error that prohibits reads and writes must stop both operations and close that context; the existing bounded drain must not continue on it. Complete authenticated frames already delivered to application-owned storage retain their original receipt timestamps and remain subject to existing protocol, session and outcome-precedence checks before disconnected publication. Partial or unverified data and notices not received before fatal closure provide no terminal proof. Graceful or transient draining is permitted only while the context remains legally usable and within existing bounds. End-notice delivery is best effort; closure alone does not establish intentional End, expiry or maintenance. Unknown loss retains the original reconnect deadline. No context reset, insecure fallback, authentication bypass or additional drain interval is authorized.

A configured session password is domain-prefixed and SHA-256 mapped to 32 bytes
using Mbed TLS before being handed to the library's PAKE API. This preserves the
128-byte input limit with the Thread profile's 32-byte MPI bound. The digest is
only an in-memory PAKE input, never a transmitted challenge response, stored
verifier, or TLS PSK. No player account or username is created.
The no-password path instead uses a distinct, public protocol value. Knowledge
of that public value does not remove ephemeral key exchange or record encryption,
but it does not authenticate a server in either hosting kind against an active intermediary. This is the explicitly approved common first-contact limitation.
Fresh library-generated ephemeral scalars and zero-knowledge-proof randomness are
created for every connection from the operating-system-seeded DRBG. Knowing the
public unlocked PAKE input does not reveal those scalars or the derived ephemeral
shared key to a passive observer. No PAKE state or TLS session is resumed or cached.
An entropy failure aborts setup; the only entropy test seam can force failure and
cannot substitute deterministic bytes for system entropy.
An unlocked endpoint-only first connection protects against passive observation,
**not active interception**. Session-ID comparison is not cryptographic host
identity. A person who knows a shared session password can impersonate another
password holder; passwords do not establish personal identity or prevent cheating.

Passwords remain application memory, travel to the supervised host only through
its existing private inherited control channel, and are not placed in process
arguments, environment variables, directory listings, saved persons, or diagnostics.
Entering a password requests password-authenticated transport; it does not fall
back to the unlocked value after failure. The host's admission transport uses the same enforcement for direct and browser
joins. Reconnect uses encrypted transport plus the existing scoped, expiring,
consume-once reconnect credential; it does not allocate new players.

## Live admission and bounds

The canonical network release identifier is `duel6r-network-r7`; the encrypted
session transport does not provide a legacy plaintext fallback. The approved ongoing-admission target orders outcome and round-start decisions before admission at an equal host-clock instant. Active rounds and non-final delays remain open; only final outcome closes admission before final delay/summary. Lobby return reopens it. An offer alone reserves no participant authority. These target changes require implementation verification and do not inherit earlier acceptance below.

Admission wire version **4** binds a browser-selected nonzero session ID and expected hosting kind inside the
encrypted `D6RA` request before reservation or commitment. The guest additionally
checks the confirmed snapshot and reconnect grant agree on session identity and
checks the exact ordered offered/accepted/confirmed participant/player identities.

Offers, acceptance and confirmation encode session ID followed by one hosting-kind byte (`1` player-hosted, `2` dedicated). The request appends expected kind (`0` unbound Direct, `1` or `2` selected) after expected session ID. Missing/unknown/trailing data rejects without a legacy adapter. Direct publishes kind only after complete admission. Lifecycle envelope **2** includes confirmed kind in grants and accepted reconnect responses; changed kind cannot restore the session. Framing remains **1** and the required capability names remain unchanged. Replace matching clients/services together. Legacy dedicated outer-TLS frontends and PROXY backends are unsupported, never probed; pre-admission mismatch does not prove a release mismatch.

### Selected-person appearance encoding

Release `duel6r-network-r7` requires admission **4**, host-composition **4**, and
replication **8**, with no old-schema/default-appearance fallback. Matching clients
and services must be replaced together; this is not a live deployment instruction.

Every appearance is exactly 32 bytes: ten opaque RGB triples in `PlayerSkinColors`
order (hair top, hair bottom, body outer, body inner, hand outer, hand inner,
trousers, shoes, face, headband), then hair (`0` Normal, `1` None, `2` Short) and
headband (`0` Off, `1` On). Channels are unsigned bytes; there is no alpha or
resource selector. Hair values above 2, headband values above 1, incomplete values,
or trailing data fail validation. Headband outline color retains local derivation.

Admission requires an ordered name and appearance for every local player. Each
existing length-prefixed name is immediately followed by its appearance; names
are no longer optional. Initial host setup, setup updates, and owned-person edits
use the same name/appearance pairing within the existing bounded player count.
The service binds proposals to that connection's immutable owned slots. Unchanged
names cannot submit different appearances. Person and appearance replacements
commit together with readiness clearing; reorder and control edits preserve them.

Replication appends the 32-byte base appearance after each player record's
`animation.weaponVisible`, in both full and incremental records. It participates
in player equality, validation, and conservative payload accounting (32 additional
bytes per player). Waiting slots carry it without an actor. Recovery restores
service-retained values, never a receiver profile. Reconnect compatibility retains
the client's already-resolved configuration but is not a configuration mutation.
Team colors are presentation overrides over that base. Positive authoritative
`temporaryMovementRemaining` selects the existing brown skin; expiry or round
reset restores the applicable base/Team skin without a client effect timer.

Under NET-ADM-001 through NET-ADM-016, commit strictly before the first-round outcome initializes only appended players in the current world with normal loadout, retaining Team starting-area rotation and the existing Predator. Other ongoing commits retain waiting ownership without bodies until the first strictly later round start, then use normal initialization exactly once with cleared input. Leave/expiry cancels pending spawn; reconnect does not accelerate or duplicate it. Final active waiting creates no extra round. Existing players, world state, and timers remain intact. Initial snapshots carry current calibrated authoritative state, including Waiting where applicable, not an artificial lobby.

At most 15 players remain admitted simultaneously. The in-round history has a
separate bound of 32 identities, including departed players, so references and
session-only result rows remain stable without unbounded allocation. Remaining
history space can reduce advertised ongoing-admission capacity after repeated
departures and arrivals; exhausted capacity rejects before commitment rather than
resetting the match. This is a storage/work bound, not account tracking or a
person-name-based respawn restriction. The lobby starts a fresh match history.
