# Network trust boundaries and abuse limits

## Status

This document defines the production trust and resource policy delivered for issue [#39](https://github.com/mkapusnik-apps/duel6r/issues/39), under [#27](https://github.com/mkapusnik-apps/duel6r/issues/27). It complements the approved [first-release network-play target](network-play-first-release.md) and the current [transport documentation](networking.md).

The code remains an experimental scaffold with no playable network session. These controls do not add a lobby, compatibility admission, simulation, reconnect exchange, or graphical network UI, and they must not be used to remove the experimental/no-playable warning.

## Supported trust boundary

### Current functional policy

The current target permits valid public-unicast IPv4 connections as well as loopback and private LAN connections. LAN remains the supported player-hosted environment. The [directory and password contract](network-host-directory.md) owns the common optional password procedure for both hosting modes, protected exchange, listing ownership and secret non-disclosure. Its requirements replace the no-password and no-encryption exclusions in the historical description below. A password must not imply Internet safety.

Both hosting modes must use the common encrypted EC-JPAKE profile under NET-PASS and TRU-PUB below. Neither mode requires a gameplay certificate, certificate frontend, pin, trust prompt, or account. An unlocked connection encrypts traffic but does not authenticate the server against an active intermediary. A shared password does not establish personal identity or distinguish one password holder from another. Existing bounded validation, participant ownership, content restrictions, and non-disclosing diagnostics remain applicable to both modes.

Dedicated directory publication and browser admission use the same channel as player-hosted admission. Hosting metadata identifies lifecycle semantics, not a choice of encryption or proof of gameplay endpoint identity, operator trust, or controller authority. The dedicated service may listen directly under the existing IPv4 listening policy without a certificate frontend or PROXYv2 handoff. Its advertised endpoint must identify the common encrypted listener. The selected hosting kind, endpoint and expected nonzero prepared session identity must remain bound before authority allocation through offer, confirmation, snapshot and reconnect grant. Direct joining remains explicitly unbound.

Dedicated listing disclosure requires explicit consumer capability support under NET-DIR-022; an ignored appended field is not safe isolation. Legacy v1 consumers receive player-hosted-only results or fail closed. Mode-aware missing/unknown/inconsistent metadata, including retired Invite protection, must reject or be safely excluded without reinterpretation or admission-mode/endpoint/session fallback. Every supported client platform may join either hosting kind when otherwise eligible. Public listing metadata contains no password, reusable proof, listing-owner token or reconnect credential. The service retains its memory-only publication credential independently of the controller; it grants no participant operator/publication rights. End/expiry/restart invalidates old admission identity immediately, so an old row cannot authorize or redirect a fresh session even after lost removal.

The historical private-only address policy and CLI copy below are not the current target. The current player-host listening policy permits default IPv4 wildcard `0.0.0.0` through `Listen on all`, or an explicit selected set. Dedicated direct listening may use the same eligible IPv4 address policy without adding a graphical host-setup requirement. Earlier loopback-default, explicit-non-loopback-selection, wildcard-rejection, public-address-rejection, and blanket Internet-exposure prohibitions do not apply to this policy. Concrete choices and guest destinations retain all other invalid-address checks. Guest resolution may retain valid public-unicast IPv4 destinations. Existing resource, ownership, and validation bounds remain required. No automatic routing, firewall, or NAT changes are permitted. A listening address does not establish server identity or replace password enforcement.

### Encrypted dedicated operation with common optional Password

- **TRU-PUB-001** Both hosting modes must encrypt all gameplay application traffic and reconnect credentials through the current maintained player-hosted EC-JPAKE profile under NET-PASS.
- **TRU-PUB-002** Both hosting modes must use the same configured secure-channel profile for Direct, browser-selected, and reconnect attempts without a server-type security selector.
- **TRU-PUB-003** Encryption or secure-channel incompatibility failure must stop the attempt without plaintext, a legacy-channel retry, or a user bypass.
- **TRU-PUB-011** Credentials must not appear in source control, shipped artifacts, endpoint URLs, process arguments, environment variables, logs, diagnostic output or user-visible failure messages. NET-PASS-014–017 permit only the protected operator file as server-configuration password persistence and require secure runtime erasure.
- **TRU-PUB-013** Public operation must retain bounded admission work, connections, queues, and participant input validation.
- **TRU-PUB-014** A gameplay listener must not accept plaintext application traffic from remote peers.
- **TRU-PUB-016** An encryption or confirmed secure-channel incompatibility failure must use `Secure connection could not be established. Check the endpoint and try again.` and permit Edit setup or the [applicable exit](screens/network-failure.md#exit-and-contextual-return) without a connection bypass or direct Retry.
- **TRU-PUB-018** A dedicated service must support direct common-channel listening without a required certificate frontend or PROXYv2 handoff. Dedicated listening must default to IPv4 wildcard `0.0.0.0` on the configured valid port, as in player-hosted wildcard operation. An explicit bind must use eligible assigned loopback, private, or public unicast IPv4 addresses under the existing address checks. An invalid explicit bind must fail startup without falling back to wildcard.
- **TRU-PUB-019** Dedicated direct listening must use the actual accepted TCP peer address for existing source quotas and rate accounting. A peer-supplied source header must not replace that address. Common password enforcement and existing bounded abuse controls must remain applicable. All connection stages must share the existing absolute connection deadline without restarting it. Existing cancellation, accounting, and locking bounds must remain applicable.

TRU-PUB-001–003/014/016/018–019 define the common-channel contract. Their former dedicated outer-certificate and mandatory proxy requirements are superseded, not optional connection profiles. The client must not probe a legacy profile after a common-channel failure. A peer-supplied source header must not replace the actual source used for direct-listener abuse accounting. Directory HTTPS certificate verification remains mandatory under NET-DIR-DEP; the gameplay-channel change does not change directory trust.

The retired `--trusted-proxy-protocol=v2` configuration must fail as unsupported before readiness or publication. It must not enable a hidden legacy listener or header parser. A direct listener observes the TCP peer, including a NAT or forwarder's observed address when present; this contract adds no forwarded-source compatibility or network-infrastructure automation.

The unchanged EC-JPAKE profile, entropy requirements, record/key budgets, and supported-library maintenance policy in [password and credential protection](network-directory-implementation.md#password-and-credential-protection) apply to both hosting kinds. Hardware AES capability checks must precede cryptographic context, entropy, and RNG initialization under that policy and the MAC-NET/PI5 platform contracts. Software AES and plaintext fallback remain forbidden. A key-budget closure must use a fresh common channel and the existing scoped reconnect flow, not reuse channel keys or create a new participant. The record tag remains 64 bits, not 128-bit authentication. Descriptions of the former dedicated outer channel do not define an alternate current profile; TRU-PUB owns the common-channel selection and exposure policy.

TRU-PUB-004–010/012/015/017 and TRU-PUB-AC-002 are retired invitation-only identifiers and must never be reused. The `D6PI` envelope and `--invite-file` are retired, not password aliases or authentication fallbacks. NET-PASS-001–018 now own optionality, input, operator configuration, correction, erasure and password replacement. No password or reusable password proof may enter a gameplay application frame. The narrowly protected player-host startup IPC may carry its initial configuration to its owned child; it is not a remote controller settings frame. The dedicated protected operator file is the limited persistence exception. Passwords grant no operator rights, accounts, recovery or migration. Only a scoped reconnect credential restores the reserved identity; retained zeroizable password state may establish the secure channel but cannot replace that credential.

| Criterion | Required outcome | Requirements |
|---|---|---|
| **TRU-PUB-AC-001** | Both hosting modes establish the same real encrypted EC-JPAKE channel with correct Password or No password. Wrong passwords, tampering, replay, missing entropy, and unavailable secure hardware fail closed. No raw password, plaintext application path, ignored explicit password, legacy-profile retry, or automatic unlocked retry exists. Direct dedicated operation needs no certificate frontend or proxy and retains actual source accounting, bounded work, cancellation, and the single absolute deadline. Guidance discloses the common unlocked first-contact limitation without claiming authenticated server identity. | TRU-PUB-001–003/013–014/016/018–019; NET-PASS-002/007–010/017 |
| **TRU-PUB-AC-003** | Common password, listing-owner and reconnect handling preserves secure erasure and bounded work without credential disclosure or privilege escalation. Editable buffers clear on confirmed admission/context changes; only zeroizable channel state survives reserved reconnect and is erased at final disposal. The protected operator file is the sole server-configuration persistence exception. | TRU-PUB-011/013; NET-PASS-005–007/011–018 |

### Historical private-only transport context

The earlier transport had no initial-admission authentication, passwords, tokens, certificates, TLS, or encryption. It was supported only between trusted game instances:

- on one trusted machine through IPv4 loopback; or
- on a trusted private RFC1918 IPv4 LAN through an explicitly selected private interface address.

It is not safe or supported on a hostile multi-user machine, the public Internet, a public VPN, a relay, NAT or port-forwarded exposure, or any network where an untrusted party can reach the port. Default bind is `127.0.0.1`; the exact `localhost` name is also accepted only when it resolves to an allowed assigned loopback address. LAN hosting requires an explicit `10/8`, `172.16/12`, or `192.168/16` IPv4 literal that operating-system interface enumeration confirms is assigned to a local interface and is unicast for that interface prefix. Linux supplies the netmask and, where applicable, `ifa_broadaddr`; Windows supplies `OnLinkPrefixLength`. Listener startup rejects every other hostname, unassigned private address, network address, directed or limited broadcast address, wildcard/unspecified address, public address, multicast, and link-local address before creating a listener. Prefixes `/0` through `/30` have network and broadcast endpoints, both rejected. RFC 3021 `/31` interfaces have no network/broadcast pair, and `/32` is treated as a host route. Address scope is still determined by the full IPv4 range: `.255` is not presumed broadcast without prefix metadata, so assigned `10.0.0.255/16` is valid while assigned `192.168.1.255/24` is not. Guest endpoint hostnames are ASCII and at most 253 bytes; resolution may return at most 64 IPv4 addresses and connection attempts retain loopback or RFC1918 results, including `.255` destinations, because the remote interface prefix is unknown.

The exact CLI exposure copy is:

```text
Network session is limited to this machine. No authentication or encryption is used.
Network session is limited to a private LAN. No authentication or encryption is used. Do not expose this port to the Internet.
Network session cannot use a public or wildcard address. Use loopback or a private LAN address.
```

An unsupported, unassigned, network, or broadcast listener address emits only the applicable rejection line and exits before constructing a listener. In that fixed copy, “private LAN address” means an assigned private unicast address valid for the host interface prefix; the copy remains non-disclosing and does not reveal interface details. The pure `decideLocalListenerBind` helper accepts explicit address/prefix/optional-broadcast records so platform-shaped policy cases are deterministic, while `localListenerBindDecision` enumerates real interfaces and fails closed when metadata is invalid or unavailable. Normal `duel6r` startup and local-only Play still start no network service.

### Host listening-address selection

- **TRU-BIND-001** The host application must offer `Listen on all` and individual choices limited to IPv4 loopback and eligible assigned private or public unicast IPv4 addresses.
- **TRU-BIND-002** The host application must create listeners only after the host activates Start session with a valid listening mode.
- **TRU-BIND-003** Explicit mode must validate every selected address against current local interface information before listener creation.
- **TRU-BIND-004** Explicit mode must not start a service attempt when any selected address is no longer eligible.
- **TRU-BIND-005** Address enumeration and selection must not change an interface, route, firewall, Docker network, NAT rule, port-forwarding rule, or other network infrastructure.
- **TRU-BIND-006** Local interface enumeration must not perform peer, host, or session discovery.
- **TRU-BIND-007** The host application must use wildcard as the default listening mode without claiming guaranteed Internet connectivity or security.
- **TRU-BIND-008** Wildcard mode must permit only IPv4 `0.0.0.0` as its unspecified listening address.
- **TRU-BIND-009** The application must not use wildcard `0.0.0.0` as a guest destination or advertised directory address.
- **TRU-BIND-010** Wildcard mode must not require individual-address enumeration or validation before listener creation.

Wildcard mode can expose the session on private, public, virtual, and later-added IPv4 interfaces according to operating-system behavior. Individual-choice exclusions do not limit wildcard coverage. IPv6 remains outside this hosting contract. Password, admission, resource-limit, ownership, and cleanup requirements remain unchanged.

## Assets, actors, and boundaries

Protected assets are host authority, participant and player-slot ownership, canonical future simulation state, session availability, process memory and CPU, local files and scripts, reconnect identity, and non-disclosing diagnostics.

Trust boundaries are:

- **Local host authority:** created only by trusted local session setup. It is never granted by a remote message.
- **Dedicated controller authority:** created only by the service's first successful authorized admission under NET-PUB-002 through NET-PUB-004. For public mode, this binding replaces the local-host prerequisite for host-only session actions; it grants no service administration or deployment authority.
- **Transport peer:** every remote connection, frame, message, count, string, name, profile field, and source address is untrusted until its applicable bounded validation succeeds.
- **Admission:** a transport connection has no committed participant identity, player slot, readiness, or host authority. It may submit exactly one bounded initial request within three seconds. A successful compatibility decision creates only a private provisional reservation. The guest must repeat the exact ordered identity offer in one acceptance before the single total 10-second Connect deadline; the host then commits atomically and sends a final exact `admitted` confirmation.
- **Participant authority:** after admission, one immutable connection-to-participant binding controls only that participant's readiness, proposals, leave action, person values for existing owned player slots, and those owned player slots. Local control assignments remain participant-local. Host-only actions require the locally created host participant. Disconnect removes the connection's authority while reservation ownership may remain for #36; intentional or expired participant removal clears ownership.
- **Content and scripting:** Peer-supplied Lua, content files, profile files, and profile-selected scripts must not load or execute. Owner-local cosmetic resolution is limited to NET-VIS-018–024; first-release network matches must disable all optional gameplay scripts, as specified for issue #32.
- **Appearance values:** Only owner-supplied bounded colors, hair, and headband values may cross the player-configuration boundary under NET-VIS-018–024 in [network play](network-play-first-release.md#selected-person-appearance-ownership-and-lifetime). Validation must precede commit; these values grant no file/resource lookup, script execution, additional player authority, or gameplay effect. Existing payload, queue, connection-policy, and redaction limits remain unchanged.
- **Resolver helper:** the packaged helper is started by an explicit executable path with direct arguments and no shell, bounded output, restricted inherited handles, fail-closed supervision, and the existing process-global cap of 32 active or delayed helpers.
- **Diagnostics:** peer-facing copy and trusted local diagnostics are separate. The diagnostic API accepts only a trusted timestamp, local connection number, enumerated stage/category/limit name, and bounded counters.

These resource controls limit accidental exposure and straightforward resource abuse by reachable peers. NET-PASS and TRU-PUB own the applicable encryption and authentication guarantees. They do not establish personal identity, anti-cheat, resistance to a malicious local administrator, or complete public-service hardening.

### Admitted player-slot authority

- **TRU-OWN-001** Admission must bind one immutable set of player identities and owned player slots to the participant.
- **TRU-OWN-002** A participant may change a person only for an existing player slot that it owns.
- **TRU-OWN-003** A participant may change its local control assignment only for an existing player slot that it owns.
- **TRU-OWN-004** A person or control change must not replace the player identity or transfer ownership.
- **TRU-OWN-005** The service must reject a post-admission request to add, remove, or transfer one player slot.
- **TRU-OWN-006** Participant Leave or authoritative expiry must revoke all authority for that participant and its owned player slots.
- **TRU-OWN-007** A reconnect must restore only the same reserved participant and player-slot ownership.

## Admission and connection quotas

| Limit | Policy |
|---|---:|
| Total transport connections | 15 |
| Pending pre-admission connections, process-wide | 8 |
| Pending pre-admission connections per source IPv4 | 4 |
| Admission attempts per source IPv4 | 20 in a rolling 60 seconds |
| Immediate admission-attempt burst | 4 |
| First admission request | exactly one per connection |
| First request deadline | 3 seconds |
| Admission-offer acceptance | exactly one per successful offer |
| Total manifest and admission deadline | 10 seconds from Connect; no separate offer timer |
| Concurrent manifest validations | 2 |

Pending accounting is keyed by source IPv4 and is released when admission commits or the connection closes. Before commit, rejected offers and offers interrupted by send failure, invalid or missing acceptance, cancellation, timeout, or close roll back all provisional participant, player-slot, ownership, and authority state. Provisional identity values remain burned and cannot be reassigned within the session. Commit is atomic and final: confirmation-send failure or loss does not roll host state back, although the guest cannot report success without the exact final confirmation. The policy deliberately permits sequential and concurrently admitted participants behind one trusted IPv4 address. Limits are temporary controls only: there is no persistent ban or source denylist.

Source-rate bookkeeping is itself bounded to 256 active/recent IPv4 records and expires idle records after the rolling window. Exhausting that internal bookkeeping capacity fails closed without exposing source values.

The current explicit server transport gives the diagnostic echo path a bounded transport-only success hook so #29 diagnostics continue to work without participant authority. Because that diagnostic is not a network session or admission path, it retains the transport's 15-connection diagnostic contract instead of consuming session pending-admission reservations. The normal scaffold session path enforces the pending/source quotas and the #30 request/offer/accept/commit/final-confirmation transaction.

## Bounded validation

All checks occur before downstream policy may rely on a value. The reusable constants and validators enforce:

| Value | Maximum or rule |
|---|---|
| Initial admission payload | 262,144 bytes |
| Properties | 4,096 |
| Property key | 128 bytes |
| General string | 4,096 bytes |
| Hostname | 253 bytes, ASCII hostname syntax |
| Participant/player name | 64 UTF-8 bytes; valid UTF-8; no control, newline, NUL, or bidirectional-control code point |
| Reason | 256 bytes, printable ASCII only |
| General collection | 256 entries |
| Gameplay manifest | 256 entries |
| Canonical logical path | 240 ASCII bytes, 1–16 segments, using the exact first-release segment grammar |
| Roster/participants | 15 |
| Resolver result | 64 IPv4 addresses |

The generic validation API exposes allocation-free `string_view`/count checks for property count, property key, general string, ASCII reason, collection size, manifest entry count, hostname, participant/player name, and canonical path. Property keys are 1–128 ASCII bytes, begin with an ASCII letter or digit, and otherwise contain only ASCII letters, digits, `.`, `_`, or `-`. General strings are bounded to 4,096 bytes; a more specific validator must also be applied whenever the field is a hostname, participant name, reason, or path. The prototype property parser applies the generic key/value/count checks without adding #30 fields or compatibility meaning.

Malformed data fails closed. Count and `string_view` validators run before downstream allocation, logging, manifest comparison, or authority changes. Guest profile metadata is data only and cannot select or load a local file or script.

The admission validation-work seam runs only after an actual concurrent-work reservation is acquired. A false result or exception fails as `host-policy-rejected`; scope-bound cleanup releases that work reservation on every return and exception path. Empty runtime seams select production client, connection, listener, clock, wait, outbound, identity, limiter, and manifest behavior. Injected runtime hooks that throw or report failure close or reject fail-closed and still execute applicable transaction, listener, connection, and worker cleanup.

## Queues, bandwidth, and processing

The existing per-connection queue limits remain 256 frames and 4 MiB in each direction. A process-wide 32 MiB aggregate application-payload queue budget now applies in addition. Outbound reservation is atomic: failure returns backpressure without accepting, evicting, dropping, or reordering existing admitted output. Inbound payload reservation occurs before allocation; exhaustion waits only for the existing bounded progress interval and then closes the offending connection. Dequeue, completion, close, and failure release reservations safely.

Reusable monotonic token buckets define these later session-policy limits:

| Direction/action | Sustained limit | Burst |
|---|---:|---:|
| Guest to host bytes | 512 KiB/s | 1 MiB |
| Host to one guest bytes | 4 MiB/s | 4 MiB |
| Non-input guest actions | 30/s | 60 |
| Inputs per owned player slot | 120 per one-second window | — |
| Accepted inputs across the host | 1,800 per one-second window | — |

Bandwidth and non-input action limits use token buckets. Token-bucket rates, capacities, and consumption requests must be finite and non-negative; invalid constructor values are rejected and invalid consumption never mutates the bucket. Input limits use bounded one-second counters because no additional input burst was approved. At most one input may be applied for one player slot in one simulation tick. Two over-limit windows close only the offender when their monotonic one-second window indices differ by exactly one. An empty or skipped window resets the sequence, as does an injected clock moving backward; index comparison is overflow-safe. The policy primitives are independent of gameplay; #33 and the authoritative simulation must consume them when those message/application paths exist.

## Authorization and outcomes

The authorization primitive models a locally created host, immutable connection-to-participant bindings, immutable participant-owned player slots, host-only actions, and guest-own readiness/proposal/leave/input actions. Host identity and ownership are initialized before listener readiness. Guest binding and ownership become visible together only when the matching admission acceptance commits; final-confirmation loss cannot revoke that committed authority. Unauthorized authority action uses `session-policy-violation`, the fixed copy `Connection ended.`, and requires closing only the offender. No lobby or simulation behavior is implemented here.

Initial and session policy outcomes are fixed and non-disclosing:

| Code | Exact user copy |
|---|---|
| `malformed-request` | `Connection request rejected.` |
| `not-authorized` | `Connection not authorized.` |
| `host-policy-rejected` | `Host rejected the connection.` |
| `session-policy-violation` | `Connection ended.` |

Copy never includes peer values, names, release IDs, manifest counts, thresholds, source addresses, credentials, paths, hashes, or raw payload. Host/local diagnostic events likewise have no API field for peer text, unvalidated path, credential, hash, profile value, or source IP. Secrets are not accepted through CLI arguments, environment settings, files, logs, diagnostics, or crash messages.

## Reconnect credential primitive

The #36 handoff provides a memory-only opaque credential generated by the operating system CSPRNG (`BCryptGenRandom` on Windows and `getrandom` on Linux). It is 128 bits, scoped to one session, participant, and reservation, expires after 30 seconds, and uses constant-time credential comparison. Generation retries at most four times and fails closed if the random source fails or repeatedly returns all-zero bytes. An all-zero credential is never made active, returned, or accepted. Credential objects own their bytes through RAII: storage and every controlled copy or move are erased with `SecureZeroMemory` on Windows, `explicit_bzero` on supported Linux, or a volatile-write fallback before release. Move operations erase the source. Reservation invalidation and destruction, successful consume, expiry, cancellation, participant removal, session end, replacement, failed generation candidates, and old replacement values all use the same non-optimizable erase path.

A failed or wrong credential, wrong session, wrong participant, wrong reservation, or presented all-zero value does not invalidate, change, cancel, extend, or shorten the valid reservation. Only the offending connection closes under the applicable rate policy. `authorizeAndConsume` reports every failure as a rate-policy failure with exactly `Reconnect authorization failed. This session cannot be restored.` and discloses neither reservation existence nor which check failed.

A successful consume invalidates and erases the credential while holding the reservation lock before returning success to the future restoration caller; replay therefore fails. Expiry invalidates on the first reservation operation at or after the deadline. Correctly scoped participant removal, session end, and explicit cancellation invalidate immediately. Replacement first invalidates the correctly scoped old credential, then generates a nonzero credential distinct from the old value; if generation fails or repeats the old value through all bounded attempts, neither old nor replacement is usable. Wrong-scope cancellation, removal, end, or replacement requests leave an unrelated valid reservation unchanged. A later disconnect can use replacement to create a new reservation credential and a fresh 30-second expiry.

This issue does not implement credential exchange, persistence, command-line transfer, logging, reconnect attempts, connection-close rate handling, or state restoration.

## Downstream handoff and non-goals

- #30 delivers release ID, capabilities, canonical manifest serialization/digest/exchange/comparison, bounded compatibility admission, stable session identities, and reusable reconnect compatibility mappings in the explicit scaffold. Its authoritative contract is in [`network-compatibility-and-admission.md`](network-compatibility-and-admission.md). The implementation uses the pending-admission controls, two-validation work limit, bounded manifest/path policy, optional-script bounds, and fixed outcome precedence without weakening them. Issue #32 disables the diagnostic optional-script path for supported first-release matches.
- #36 owns disconnect reservation lifecycle, secure credential exchange over the approved future session channel, reconnect attempt state, closing only the offending failed-attempt connection under rate policy, restoration after successful invalidate-before-return, and replacement after later disconnect.
- #38 owns graphical network UI and must reuse the fixed copy. No graphical screens, wireframes, or screenshots are changed by #39.
- #33 and #32 own applying action/input/authority/rate decisions to authoritative gameplay.

This resource policy does not own compatibility fields, lobby/simulation implementation, reconnect exchange, or graphical UI. NET-PASS and TRU-PUB own approved secret protection and public-pilot admission. Accounts, general Internet-safety claims, hostile-machine isolation, anti-cheat, relays, and NAT traversal remain excluded. Full network-release validation remains downstream of #27.
