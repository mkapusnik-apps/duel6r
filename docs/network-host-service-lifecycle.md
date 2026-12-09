# Player-hosted service lifecycle

## Status and authority

This document is the authoritative product target for GitHub issue #31. It defines supervision of the first-release player-hosted service.

This document defines target behavior, not implemented or playable network support. The current status remains in [`networking.md`](networking.md).

The approved scope and journeys are in [`network-play-first-release.md`](network-play-first-release.md). This document must not change those boundaries.

The production transport contract is in [`networking.md`](networking.md). Compatibility and admission behavior is in [`network-compatibility-and-admission.md`](network-compatibility-and-admission.md).

The trust and resource policy is in [`network-trust-and-abuse-limits.md`](network-trust-and-abuse-limits.md). This document must not weaken those contracts.

Local Play remains subject to [`features.md`](features.md). This document does not change Local Play behavior.

## Terms

The ownership, supervision, and orphan-prevention rules in the player-hosted sections below apply only to player-hosted operation. For the public pilot, the operator owns the service and the first admitted participant controls the session under NET-PUB. A dedicated participant must not launch, adopt, stop, or supervise the remote service process. Both modes retain the current round-one admission, service-authoritative clock and recovery contracts unless HSL-PUB states a difference. The common optional Password and protected-secret contract is NET-PASS-001–018 in [network-host-directory.md](network-host-directory.md).

### Dedicated service lifecycle

- **HSL-PUB-001** While its environment is running, a dedicated service must remain available for a new session after an ended session completes cleanup.
- **HSL-PUB-002** Dedicated readiness must require validated common EC-JPAKE admission availability, operator password configuration under NET-PASS-014–016 and gameplay content plus one prepared empty session with a nonzero identity, zero participants/players, no controller and no round. No file or a valid empty file permits No password; a supplied invalid file must fail before readiness/publication without fallback. Direct common-channel listening must not require a certificate frontend or PROXYv2. Listening must retain the existing eligible IPv4 address, source-accounting, resource, and secure-hardware checks. Readiness and directory publication must precede first admission without requiring a controller. Failed startup must not publish or admit participants.
- **HSL-PUB-003** A controller's confirmed End session must end only the current session, not the environment's service.
- **HSL-PUB-004** The service must reject admission while session cleanup or deployment shutdown is in progress.
- **HSL-PUB-005** An accepted intentional controller End notice must use the existing `NET-09` outcome for other participants.
- **HSL-PUB-012** A service-confirmed session end requested by normal controller application shutdown must use the intentional controller-end outcome; unconfirmed shutdown must remain ambiguous to other participants.
- **HSL-PUB-006** A confirmed service notice of controller reservation expiry must enter `NET-08` with `Session ended because the controller did not reconnect.`
- **HSL-PUB-007** A confirmed service notice of deployment or rollback interruption must enter `NET-08` with `Session ended for service maintenance. Connect again to start or join a new session.`
- **HSL-PUB-008** Outcomes in HSL-PUB-006 and HSL-PUB-007 must disable reconnect Retry and permit Edit setup and the [applicable exit](screens/network-failure.md#exit-and-contextual-return).
- **HSL-PUB-009** A client without a confirmed terminal notice must use the existing ambiguous-loss reconnect behavior and fixed deadline.
- **HSL-PUB-010** A client must not describe a fresh admission after maintenance as restoration of the previous session.
- **HSL-PUB-011** A failed or incomplete dedicated startup must not report readiness or accept session admission.
- **HSL-PUB-013** A shutdown signal or transport closure alone must not establish deployment, rollback, controller departure, or another terminal reason for a client.

SIGTERM interruption is permitted. Delivery of a maintenance notice is not required for shutdown completion. HSL-PUB-007 applies only when an authenticated service notice explicitly establishes maintenance; absent that notice, HSL-PUB-009 applies. Neither the endpoint name nor a recent deployment attempt proves a termination reason to the client.

| Criterion | Required outcome | Requirements |
|---|---|---|
| **HSL-PUB-AC-001** | An empty secure service reports readiness and publishes only after its validated nonzero empty session is prepared, without a controller or round. Failed startup publishes nothing and admits nobody. First committed admission preserves that identity. End/expiry/restart immediately invalidates old identity; cleanup precedes a fresh distinct empty session/listing, independently of old listing removal. Existing confirmed terminal causes and the fixed 30-second controller reservation remain unchanged; participants never own process supervision or publication actions. | HSL-PUB-001–004, HSL-PUB-011; NET-PUB-002/014/024–025; NET-DIR-025–031 |

The service owns its directory publisher and memory-only listing-owner credential independently of controller presence. An orderly session end/service shutdown attempts listing removal; failed removal uses directory lease expiry without keeping the ended identity admissible. Cleanup must complete before preparing/publishing the next distinct empty session. Publication failure is observable to the operator and uses bounded service retries without ending gameplay, blocking direct/Local Play or requiring session restart. It grants no controller Retry publication right. A selected old identity must reject before authority allocation even while its old unexpired row coexists with the fresh listing. Directory outcomes do not replace the confirmed-cause/ambiguous-loss rules below.
| **HSL-PUB-AC-002** | Confirmed controller end, including a received normal-shutdown request, and controller expiry produce their distinct destinations and copy. An authenticated maintenance notice, when supplied, uses the maintenance outcome. SIGTERM or abrupt interruption without a terminal notice retains ambiguous reconnect until a terminal response or the original deadline. Fresh admission is not presented as restoration. | HSL-PUB-005–010, HSL-PUB-012–013 |

- **Host application:** The game instance in which the host starts and controls a player-hosted session.
- **Hosted service:** The separate service that owns the authoritative session and its listening endpoint.
- **Owned service:** A hosted service that the host application started and must supervise until final cleanup.
- **Startup attempt:** The period from Start session activation until readiness, cancellation, or a startup failure.
- **Readiness:** Confirmation that all readiness conditions in this document are true.
- **Stop request:** A request to end an owned service and release all service resources.
- **Retained setup:** The listening mode, explicit selected address set, port, local-player setup, and other editable values from `NET-02`.

## Ownership model

- One host application must own no more than one hosted service at one time.
- The host application must create the hosted service only after the user activates Start session.
- The host application must supervise the owned service until the application confirms final cleanup.
- The host application must not adopt an unrelated or previously running service as its owned service.
- A startup retry must create a new startup attempt after cleanup of the prior attempt.
- A stale readiness or failure result from a prior attempt must not change the current attempt.
- The hosted service must own the authoritative session after readiness.
- The hosted service must own the listener, host participant, admitted participants, roster ownership, and authoritative session state.
- The host application must own presentation, local input collection, the host journey, and supervision status.
- A guest must not gain host authority through a service lifecycle message.

The host application must not report cleanup while an owned service or its owned service resources remain active.

## Host service state machine

The host application must use these product states:

| State | Meaning | Permitted next states |
|---|---|---|
| `No service` | No owned service or listener exists. Host setup can be edited. | `Starting`, `Application exit` |
| `Starting` | One owned startup attempt is active. Setup is locked. | `Active`, `Stopping`, `Startup failed` |
| `Active` | Readiness is confirmed. One authoritative hosted session exists. | `Stopping`, `Session failed` |
| `Stopping` | The host application requested service cleanup. | `No service`, `Application exit` |
| `Startup failed` | Startup ended without readiness. No owned service or listener remains. | `Starting`, `No service`, `Application exit` |
| `Session failed` | An active service stopped without an applicable stop request. No hosted session remains. | `No service`, `Application exit` |
| `Application exit` | Application shutdown is in progress. | None |

The state names are product states. They do not prescribe implementation names or a process-control design.

### Start

Start session must be available only when the retained setup is valid. The host must own from 1 through 15 valid local players.

- **HSL-IF-001** Retained setup must include wildcard mode or a non-empty explicit selected address set allowed by the trust policy.
- **HSL-IF-002** Start session must validate every explicit selected address before service creation without requiring individual enumeration in wildcard mode.
- **HSL-IF-003** An empty or locally invalid explicit selected set must keep the host in editable `NET-02` without starting a service attempt.
- **HSL-IF-004** Explicit startup must succeed on every selected address before the hosted service reports readiness.
- **HSL-IF-005** Failure of any required bind must fail the whole startup attempt and release every listener created by that attempt before the application reports completed failure.

All selected binds belong to one hosted session, use one port, and share the existing startup deadline. Wildcard readiness requires successful IPv4 wildcard bind and active accept processing. A bind failure uses the existing port-unavailable or generic startup-failure outcome as applicable. Partial readiness and automatic fallback are not permitted.

Start session must move `No service` or an eligible `Startup failed` state to `Starting`. It must start one new startup deadline.

The host application must not start another attempt while `Starting`, `Active`, or `Stopping`.

### Active session

Readiness must move `Starting` to `Active` only when all readiness conditions are true strictly before the deadline.

The host application must ignore readiness after cancellation, failure selection, timeout selection, or application-exit selection.

An unrequested hosted-service stop in `Active` must move the host application to `Session failed`.

### Stop

Cancel during `Starting` must move the attempt to `Stopping`. Confirmed End session during `Active` must also move the session to `Stopping`.

Normal application shutdown from `Starting` or `Active` must move directly toward `Application exit` through bounded service cleanup.

The cleanup deadline begins when Cancel, confirmed End session, application shutdown, or a failure stop is accepted, not when a monitor later observes that selection. The host application must complete cleanup within three seconds when the operating system honors termination. At the deadline, it must force-stop any remaining owned service process tree.

The host application may report final cleanup only after it has reaped the direct child and confirmed that the complete owned process tree and listener are gone. If the operating system has not confirmed termination by the deadline, the application must retain ownership in `Stopping` or incomplete `Application exit`, continue fail-closed force and reap supervision, and keep Retry and completed destinations unavailable. It must not claim `No service` or `cleanup complete` merely because the deadline elapsed.

The host application must release the owned endpoint, service work, and queued service data before it reaches `No service` or completes exit.

Repeated stop requests must keep the first stop deadline. They must not create another service or extend cleanup.

## Readiness contract

The hosted service is ready only when all these conditions are true:

1. The hosted service is running and remains under host-application supervision.
2. The host compatibility claim satisfies the issue #30 contract.
3. The host gameplay-content manifest is valid and frozen for the session.
4. The host participant and all host player identities are stable, unique, and nonzero.
5. The production listener coverage includes the IPv4 wildcard endpoint or every explicit selected endpoint.
6. Every required listening endpoint is accepting production transport connections.
7. The service can apply the approved compatibility and admission contract to a new connection.
8. No cancellation, shutdown, failure, or deadline outcome has already won.

Process creation alone is not readiness. A bound endpoint without active accept processing is not readiness.

Transport connection alone is not participant admission. Readiness must not claim that a guest is connected, compatible, admitted, or playable.

The host application must enter `NET-04` only after it accepts one complete readiness result for the current startup attempt.

## Startup deadline and outcome precedence

Start session activation begins one 10-second deadline on the host session clock. Readiness must complete strictly before that deadline.

Readiness at or after the deadline must fail as `host-service-startup-timed-out`. The host application must leave no listener or session.

Before readiness, the host application must select the first applicable outcome in this order:

1. User Cancel accepted before another terminal result.
2. Application shutdown accepted before another terminal result.
3. A specific issue #30 host compatibility failure confirmed before the deadline.
4. A port conflict confirmed before the deadline.
5. A hosted-service exit first confirmed with an authoritative observation timestamp strictly before the deadline.
6. Another specific startup failure confirmed before the deadline.
7. Readiness confirmed strictly before the deadline.
8. No complete result at the deadline.

Cancel is not a failure. It must return to editable `NET-02` after cleanup.

A complete specific result confirmed before the deadline must not change to timeout because cleanup completes later.

The child-process boundary must record its first confirmed exit observation exactly once. Delayed monitor processing must retain that recorded timestamp rather than resampling the clock. An exit first confirmed strictly before the startup deadline uses `host-service-exited-before-ready`; an exit first confirmed at or after the deadline uses `host-service-startup-timed-out`. A specific fixed failure status observed strictly before the deadline keeps its higher precedence over an exit observed in the same monitor cycle. Ready at or after the deadline cannot activate, and Ready observed in the same cycle as exit follows the exit precedence. Cancel or application shutdown already accepted under the lifecycle lock remains authoritative.

An invalid host manifest must keep `host-gameplay-content-manifest-invalid` and its issue #30 behavior. This document does not replace that identifier.

## Fixed outcomes and copy

The following machine identifiers and visible copy are exact and case-sensitive:

| Condition | Machine identifier | Exact visible copy | Retry |
|---|---|---|---|
| The service cannot start for a confirmed reason other than the listed specific outcomes. | `host-service-start-failed` | `Hosted session could not start.` | Enabled after cleanup when retained setup remains valid. |
| The selected endpoint cannot bind because its port is unavailable. | `host-service-port-unavailable` | `The selected port is unavailable. Choose another port and try again.` | Enabled after cleanup when retained setup remains valid. |
| The hosted service exits before readiness and before an applicable stop request. | `host-service-exited-before-ready` | `Hosted session stopped before it was ready.` | Enabled after cleanup when retained setup remains valid. |
| No complete startup result exists at the 10-second deadline. | `host-service-startup-timed-out` | `Hosted session startup timed out.` | Enabled after cleanup when retained setup remains valid. |
| The hosted service stops after readiness without an applicable stop request. | `host-service-stopped-unexpectedly` | `Hosted session stopped unexpectedly.` | Disabled. The ended session cannot be restored by startup Retry. |

The host application must use `host-service-port-unavailable` only for a confirmed local bind conflict. Other bind failures use `host-service-start-failed`.

The copy must not contain an endpoint, process value, filesystem path, command, credential, peer value, payload, or operating-system error text.

Trusted local diagnostics may contain an enumerated failure category. They must follow the redaction rules in the trust policy.

## Retained setup, Retry, and destinations

Cancel, startup failure, and startup timeout must retain all editable `NET-02` setup. This setup includes the listening mode, explicit selected address set, port, and local-player configuration. [NET-HOST-IF-005 through NET-HOST-IF-024](network-play-first-release.md) own selection retention, validation, and reset behavior. Every listener created by an attempt or session is subject to this document's cleanup and orphan-prevention requirements.

Retry must repeat the retained startup attempt only after final cleanup. Retry must use the same 10-second startup deadline rules.

Retry must be enabled only when all these conditions are true:

- no owned service or listener remains;
- retained setup remains locally valid;
- the outcome does not require application restart;
- the outcome did not end a previously active session.

The invalid-host-manifest outcome must keep Retry disabled for the current application session, as required by issue #30.

After `host-service-stopped-unexpectedly`, Retry must be disabled. `Edit setup` must return to retained `NET-02` for a new session.

`Edit setup` must return to editable `NET-02` with retained setup. The [NET-08 exit](screens/network-failure.md#exit-and-contextual-return) returns to `MENU-01` after cleanup.

The product must not label a new startup attempt as restoration of an ended session.

## End session, application shutdown, and failure

### Intentional End session

Only the confirmed host action End session is an intentional host end. It must use the confirmation and destinations in the first-release specification.

After confirmation, the supervisor must record the exact reason `intentional-host-end`, emit exactly one observable internal intentional-end handoff event, capture the cleanup deadline, enter `Stopping`, and wake independent cleanup supervision. Only then may it invoke the downstream handoff sink, outside the lifecycle lock. A missing dependency uses the installed no-op sink, so accepted End still invokes the boundary exactly once. The `duel6r-host-supervisor` production CLI installs a fixed sink that writes and flushes exactly one machine lifecycle event line, `intentional-host-end`, for accepted Active End only.

The downstream sink is a handoff-only boundary. Its fixed CLI line contains no dynamic data, endpoint, PID, secret, or delivery-success claim. It does not send a guest network frame, wait for delivery, claim delivery, or route a guest to `NET-09`. A blocked output stream or blocking, failing, throwing, or reentrant sink must not delay cooperative stop, force termination, tree-zero confirmation, or reap cleanup and must not move the accepted three-second deadline. Issue #36 owns any future mapping from this event to an intentional host-end protocol notice; issue #38 owns any resulting guest presentation and `NET-09` route.

The host must then stop the hosted service and return directly to `MENU-01`. The host must discard session-only results.

Cancel, application shutdown, startup failure, and session failure must never emit or invoke this handoff.

### Normal application shutdown

Normal application shutdown is not the End session action. It must not emit the intentional-end handoff or create or imply a valid intentional host-end notice.

The host application must stop and clean the owned service before application exit completes. It must discard session-only results.

Guests must treat lost contact as ambiguous. They must remain subject to the issue #36 reconnect deadline and outcomes.

### Host application crash or forced termination

A host application crash is not an intentional host end. It must not create a guest-visible host-end claim.

The owned service must not remain after the host application terminates. The product must not depend on normal application cleanup for this guarantee.

Guests must treat the resulting loss of contact as ambiguous. The future issue #36 behavior must apply.

### Hosted-service failure after readiness

An unrequested stop after readiness must end the authoritative hosted session. The host must enter `NET-08` with `host-service-stopped-unexpectedly`.

The host must discard the session-only result set. The host must not restart the service automatically.

The host supervisor must not emit the intentional-end handoff after this failure. Issue #36 owns the resulting ambiguous reconnect behavior.

## Service supervision and orphan prevention

- The host application must detect service creation failure, readiness, early exit, normal exit, and unexpected exit.
- The host application must associate each service result with exactly one current startup attempt or active session.
- The host application must reject stale, duplicate, malformed, or unrelated service status without changing the current state.
- Cancellation and shutdown must prevent a later readiness result from entering `Active`.
- The hosted service must not continue listening after startup cancellation, startup failure, timeout, intentional End session, or application shutdown.
- The hosted service must not continue after host application crash or forced termination.
- The application must not report a completed cancellation, return destination, or completed exit while an owned service remains.
- On Linux, leader exit observation must not reap the process-group leader while descendants remain. The unreaped leader is the PID/PGID ownership anchor for bounded descendant discovery and group termination. The supervisor may reap the exact leader only after descendant tree-zero and must never signal that numeric process group afterward.

This specification defines required outcomes. It does not prescribe an operating-system supervision mechanism.

### Supported supervision fault boundary

- **HSL-FAULT-001** Startup failure, cancellation, timeout, server failure, normal application shutdown, and abrupt application termination must clean up the owned service and its descendants while the independent cleanup mechanism remains operational.
- **HSL-FAULT-002** This guarantee must not require normal server shutdown or cooperation from the simulation loop.
- **HSL-FAULT-003** A stopped or hung server and its ordinary owned descendants remain included when the independent cleanup mechanism is operational.
- **HSL-FAULT-004** Loss of supervision must be terminal: the owned service must not admit participants or continue the session.
- **HSL-FAULT-005** A runnable owned service must stop itself and its descendants on supervision loss through an independent liveness monitor.
- **HSL-FAULT-006** Supervision loss must not be reported as intentional End session.
- **HSL-FAULT-007** Unconfirmed cleanup must never be reported as NoService, completed cancellation or exit, enabled Retry, or a completed return destination.

These requirements assume the operating system honors termination. The existing three-second cleanup deadline remains unchanged; ownership must be retained until positive cleanup confirmation. Excluded faults are simultaneous loss of the application and independent cleanup mechanism, or cleanup-mechanism failure while the service cannot independently respond, hostile local administrator interference, and deliberate process-group escape. Owned code must not escape its process group. These exclusions do not exclude ordinary descendants or a hung/stopped server with an operational guardian.

## Secret and configuration handling

Both hosting modes must follow NET-PASS-001–018 for common Password handling and TRU-PUB for the same encrypted EC-JPAKE channel. Dedicated direct listening requires no certificate frontend or protected proxy handoff. The earlier no-startup-password exclusion does not apply to this approved procedure. Dedicated configuration is loaded once before readiness/publication, remains static across fresh service sessions and changes only through operator restart; controllers cannot manage it. Restart invalidates old identities and reconnect credentials. Password values never enter process arguments, environment variables or diagnostics; only the protected operator file is the limited configuration persistence exception. Channel state retained for reserved reconnect is erased at final disposal and never substitutes for the scoped reconnect credential.

The host application may provide only validated, non-secret startup configuration to the hosted service. It must not place a secret in startup arguments.

The product must not place a secret in an environment value, generated command, log, diagnostic, crash output, or user-visible copy.

Future issue #36 reconnect credentials must not become startup configuration. The hosted service must create and manage them under the trust policy.

The approved player-host password path uses its protected transfer contract. This document does not authorize another host-service secret transfer mechanism.

## Local Play independence

- `Play (F1)` must not create, find, adopt, start, stop, or supervise a hosted service.
- Local Play must not bind a listener or wait for hosted-service readiness.
- Local Play must start and complete without network availability.
- A network startup failure or retained network setup must not change Local Play.
- Exiting Local Play must not run hosted-service cleanup when the application owns no hosted service.
- This document must not change local profiles, scripts, controls, statistics, Elo, saves, or match behavior.

## Downstream handoff

- Issue #30 owns host compatibility validation, manifest freezing, host identity assignment, and invalid-host-manifest behavior before readiness.
- Issue #36 owns guest disconnect detection, reservations, reconnect credentials, retries, expiry, restoration, and guest destinations.
- Issue #38 owns graphical presentation, focus, actions, disabled reasons, and visual evidence for the states and copy in this document.
- Issue #40 owns artifact inclusion and supported deployment instructions.
- Issue #41 owns complete release-candidate validation.

Issue #36 owns intentional host-end notice construction, delivery, acceptance, and reconnect behavior downstream from the handoff. It must not treat normal application shutdown, host crash, forced termination, or service failure as an intentional host end.

Issue #38 owns guest `NET-09` presentation after the future issue #36 notice is accepted. It must not show `NET-04`, listening, ready, connected, admitted, or playable before the applicable runtime confirmation.

## Visual impact

This issue has visual impact because it defines pending, cancellation, failure, Retry, and destination states with fixed visible copy.

Issue #38 owns graphical implementation. UX must translate these states without changing their behavior, copy, precedence, or destinations.

The affected target states are `NET-02` and `NET-08`. This document does not change their UX-owned layouts or wireframes.

## Non-goals

- Graphical implementation of `NET-02`, `NET-04`, or `NET-08`.
- Dedicated-server process adoption or supervision by a participant. HSL-PUB owns the operator-run pilot lifecycle.
- Automatic service restart or restoration of an ended session.
- Host migration.
- Guest reconnect implementation or reconnect credential exchange.
- Gameplay simulation, replication, remote input, scoring, or persistence implementation.
- NAT traversal, automatic LAN discovery, matchmaking, accounts, and general Internet-safety claims. NET-DIR, NET-PASS, and TRU-PUB own approved browsing and secret protection.
- Changes to Local Play.
- A playable-networking or release-readiness claim.

## Acceptance criteria

- **HSL-AC-001 — Ownership:** One host application must own no more than one supervised hosted service and must not adopt an unrelated service.
- **HSL-AC-002 — Explicit start:** Only Start session must create a hosted service attempt. Local Play must create none.
- **HSL-AC-003 — State transitions:** Every start, ready, cancel, failure, End session, shutdown, and exit outcome must follow the defined state machine.
- **HSL-AC-004 — Readiness:** The host must enter `NET-04` only after every readiness condition is true strictly before the startup deadline.
- **HSL-AC-005 — Admission dependency:** Issue #30 host validation, manifest freezing, and stable host identities must complete before readiness.
- **HSL-AC-006 — Deadline:** A startup without a complete readiness or specific failure result at 10 seconds must use `host-service-startup-timed-out`.
- **HSL-AC-007 — Cancellation:** Cancel before readiness must retain setup, leave no listener or session, and ignore later readiness.
- **HSL-AC-008 — Specific startup failures:** Port conflict, early exit, other startup failure, and timeout must use their exact identifiers and copy.
- **HSL-AC-009 — Outcome precedence:** Cancel, shutdown, specific compatibility failure, specific startup failure, readiness, and timeout must use the defined precedence.
- **HSL-AC-010 — Retry:** Retry eligibility, retained setup, disabled states, and destinations must follow this document after final cleanup.
- **HSL-AC-011 — Unexpected stop:** An unrequested post-readiness stop must show the exact host failure and must not restart or restore the session.
- **HSL-AC-012 — Intentional end handoff:** Only confirmed End session may emit exactly one `intentional-host-end` handoff event and invoke the downstream sink. Deadline capture, event recording, the `Stopping` transition, and the independent cleanup wake must occur before sink invocation. Sink invocation must occur outside the lifecycle lock and must not claim notice delivery or guest `NET-09` routing.
- **HSL-AC-013 — Other termination:** Normal application shutdown, crash, forced termination, and service failure must not imply intentional host end to guests.
- **HSL-AC-014 — Cleanup:** Cancel, failure, End session, and application shutdown must release all owned service resources within three seconds under HSL-FAULT-001 through HSL-FAULT-007. Retain ownership until positive cleanup confirmation and keep unconfirmed outcomes fail-closed.
- **HSL-AC-015 — Orphan prevention:** An owned hosted service and its descendants must not remain after host application termination under HSL-FAULT-001 through HSL-FAULT-007, including a stopped/hung server with operational independent cleanup. Native evidence must also cover supervision loss with a runnable service; the three-second cleanup deadline and fail-closed unconfirmed outcomes remain unchanged.
- **HSL-AC-016 — Redaction:** Startup configuration and all outcomes must satisfy the secret and non-disclosure rules.
- **HSL-AC-017 — Local independence:** Local Play must start and complete without any hosted service or network availability.
- **HSL-AC-018 — Scope truth:** Completion of issue #31 alone must not create or support a playable-networking claim.
- **HSL-AC-019 — Listening coverage:** Wildcard Start does not depend on individual enumeration. Explicit Start validates and binds every selected eligible address on the selected port. Failure of any required bind leaves no listener or session after cleanup. Cancel, failure, timeout, Edit setup, and eligible Retry retain the listening mode and explicit set without changing network infrastructure.

## Future acceptance evidence

When team requests product acceptance, the evidence packet must identify the implementation state, environment, scenario, and observation.

For acceptance, the evidence packet must cover:

- one successful startup that proves readiness strictly before 10 seconds;
- Cancel before readiness, including retained setup and completed cleanup;
- port conflict, early exit, generic start failure, and startup timeout outcomes;
- a post-readiness service failure and the host-only `NET-08` result;
- intentional End session with exactly one observable handoff, including missing, blocking, throwing, and reentrant downstream sink variants without delayed cleanup;
- normal application shutdown, host application crash, and forced termination without an orphan service;
- Local Play startup and completion without a hosted service;
- reviewer assessment of ownership, stale-result rejection, redaction, and cleanup behavior;
- tester results for state transitions, deadlines, Retry, and destinations;
- supported-platform evidence from DevOps when hosted checks become applicable.

Optional supporting evidence may include bounded timing records, process-lifecycle diagnostics, or recordings of later issue #38 states.

Recordings and screenshots do not prove service cleanup by themselves. UX must assess supplied visual artifacts after issue #38 implements the affected states.

Completion of this specification does not assign product acceptance. Issue #41 remains the complete network-play release gate.
