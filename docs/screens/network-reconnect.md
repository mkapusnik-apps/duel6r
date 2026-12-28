# NET-07 — Guest reconnect

## Status, purpose, and requirements

### Public pilot functional contract

`NET-07-PUBLIC-RECONNECT` applies to dedicated controllers as well as guests. It implements `NET-PUB-010`–`NET-PUB-012` and `HSL-PUB-006`–`HSL-PUB-010`. The service owns the reservation clock. The existing positive countdown, retained non-current context, input suppression, and fixed deadline remain unchanged. A restored controller retains its exact role; no guest receives it.

Presentation authority: [NET-07 UX contract](../design/screens/NET-07.md). Both hosting kinds reconnect through the same configured EC-JPAKE channel without a service-type selector, certificate prompt, legacy-channel retry, or automatic unlocked retry. The participant retains its endpoint, any selected hosting/session binding, and scoped reconnect identity; the password cannot replace that identity. The controller uses the same existing 30-second reservation as guests after unexpected contact loss. This is an approved functional rule, not a UX assumption. Explicit controller departure is a different action and ends the session. A disconnected client must not infer maintenance from SIGTERM, a failed retry, DNS, or the endpoint name.

For a controller, Leave uses `End session for everyone?` rather than the guest-only player-removal consequence. Confirm stops local reconnect and returns directly to `MENU-01`. If the service receives the authorized End request, it ends the session immediately; otherwise controller reservation expiry ends it. The isolated client must not claim that the service received the request.

This screen truthfully presents a guest's host-clock 30-second reconnect reservation and active-session behavior.

An unintentional guest disconnect from `NET-04`, `NET-05`, or `NET-06` enters this state. Accepted restore returns to current authoritative lobby, match, or summary. Only a valid intentional host End notice accepted through the current established session enters `NET-09`; terminal rejection or deadline expiry enters `NET-08`.

## Representative layout

- At match time, preserve the current arena as context under a readable compact reconnect panel; lobby and summary use their applicable current context.
- Show `Reconnecting to <endpoint>…`, a numeric countdown, and `Your player slots are reserved`.
- The representative state shows `24 seconds remaining` at 1280 by 900.
- During an active round, show `Match continues while you reconnect` and `Reserved players receive no input and remain in play`.
- Offer `Leave session` with supporting consequence `Your reserved players will be removed now and reconnect will stop`.
- Center the reconnect panel in the client and keep at least 16 px from every client edge.
- Limit the panel width to 640 px or the available client width, whichever is smaller.
- Keep the heading, countdown, and Leave session action visible.
- Wrap supporting prose at word boundaries.
- Break an endpoint at a character boundary only when it cannot fit on one line.
- Grow the panel downward for representative copy and use an internal body scroll only when the available client height cannot contain it.
- Keep the last confirmed context visible around the panel without presenting that context as current.
- A retained arena context must keep accepted player appearance and visual gameplay state from the last complete accepted state under NET-VIS-022–024.
- Retention/reconnect must not reread local profiles, rerandomize appearance, or restart/expire a retained effect using disconnected time. Restoration uses the current accepted snapshot.

## Navigation and significant variants

- The host starts one deadline at declared disconnect `D`. Automatic and manual attempts accept only strictly before `D + 30 seconds`, retain that deadline across repeats, and never claim success until current authoritative state is restored.
- The reservation must retain the participant's exact admitted player slots, player identities, and ownership.
- Reconnect must not add, remove, replace, reorder, or transfer a reserved slot.
- Display `ceil(deadline - now)` while positive, so active values are `30` through `1`, never `0`. A later disconnect after successful restore creates a new reservation.
- Apply the fixed outcome order: accepted intentional host End notice; accepted reconnect before deadline; terminal rejection; retryable ambiguity; deadline expiry.
- Resolution failure, refusal, unreachable, reset, timeout, host crash, host-machine/listener loss, temporary transport failure, and no response are retryable ambiguous outcomes. Show their retry status but remain here through the original deadline.
- Invalid or expired reconnect credential, missing reservation or removed participant, and compatibility/trust rejection are terminal only when established by an authoritative response. They enter `NET-08` with Retry disabled.
- Match simulation, timers, hazards, connected input, combat, winner checks, and round progression continue behind this state.
- Success replaces this screen with the current `NET-04`, `NET-05`, or `NET-06` state; missed time is not rewound.
- Success must restore the same reserved player identities and ownership before it replaces this screen.
- Guest-side expiry states exactly `Reconnect time expired. The session could not be restored.` and enters `NET-08` with Retry disabled. It does not claim host end, reservation removal, or player removal.
- Authoritative host-side expiry follows the lifecycle-specific lobby, active-round, non-final-summary, or final-summary batch rules.
- Authoritative expiry must remove all slots owned by the expired participant, and those player identities must not be reused during the session.

## Truthful copy, disabled reasons, and input

- Countdown text must use positive ceiling seconds and remain understandable without animation or color.
- Retry-now may be shown only if it does not extend the fixed deadline; while an attempt is active it is disabled with `Reconnect attempt in progress`.
- Focus defaults to `Leave session`. Keyboard/controller Confirm opens `Leave session? Your reserved players will be removed now and reconnect will stop.` Confirm returns directly to `MENU-01`; Cancel continues reconnect against the unchanged deadline. Escape/controller Back does not bypass confirmation.
- No Pause, host migration, or manual identity/account action may appear.
- No silence, refusal, unreachable, reset, timeout, host crash, host-machine/listener loss, temporary failure, or isolation-only state may use `NET-09` or claim that the host ended the session.

Current representative: [SS-021 — dedicated controller reconnecting](../design/screenshots/README.md#current-ss-021).
