# NET-02 — Host setup

## Status, purpose, and requirements

`NET-02-password` is the optional password setup state under [NET-PASS-001](../network-host-directory.md#optional-password). Listening mode and selection follow [NET-HOST-IF-001 through NET-HOST-IF-024](../network-play-first-release.md#host-listening-address). The default is IPv4 wildcard `0.0.0.0` through `Listen on all`; explicit mode permits multiple individual choices. [HSL-IF-001 through HSL-IF-005](../network-host-service-lifecycle.md) own startup and all-or-nothing binding. [NET-DIR-017 through NET-DIR-020](../network-host-directory.md) own concrete endpoint publication. Functional acceptance uses NET-HOST-IF-AC-001 through NET-HOST-IF-AC-007, HSL-AC-019, and NET-DIR-AC-006 in addition to existing unaffected criteria. Current unified host settings and presentation remain owned by [NET-02](../design/screens/NET-02.md). This is player-hosted setup, not dedicated-service administration.

This screen is implemented and accepted for issue #38 at checkpoint `e70a057819c97100b083c3cdaae5dc24566435cd`. It collects the listening interface, direct listening port, and host local players before creating a player-hosted session. It implements `NET-AC-001`, updated `NET-AC-002`, `NET-AC-003`, `NET-AC-004`, `NET-AC-005`, `NET-AC-009`, `NET-AC-015`, `NET-AC-016`, `NET-AC-017`, `NET-AC-019`, `NET-HOST-IF-001` through `NET-HOST-IF-012`, and `NET-HOST-IF-AC-001` through `NET-HOST-IF-AC-006` in [`docs/network-play-first-release.md`](../network-play-first-release.md).
It preserves `INP-001` through `INP-010` and implements `NIN-OWN-006` and `NIN-BOUND-003` in [`docs/network-authoritative-player-input.md`](../network-authoritative-player-input.md).
It implements `NET-VIS-001`, `NET-VIS-002`, `NET-VIS-009` through `NET-VIS-011`, `NET-VIS-AC-001`, `NET-VIS-AC-004`, and `NET-VIS-AC-005`. It also consumes `CMP-VIS-001` through `CMP-VIS-004`, `CMP-VIS-AC-001`, and updated `AC-012` from [`docs/network-compatibility-and-admission.md`](../network-compatibility-and-admission.md).
It implements `NET-OWN-001` and `NET-OWN-AC-001`. Successful startup consumes `ADM-OWN-001` and `ADM-OWN-AC-001` from the compatibility and admission specification.
It consumes `TRU-BIND-001` through `TRU-BIND-007` from [`docs/network-trust-and-abuse-limits.md`](../network-trust-and-abuse-limits.md).
It consumes `HSL-IF-001` through `HSL-IF-003` and `HSL-AC-019` from [`docs/network-host-service-lifecycle.md`](../network-host-service-lifecycle.md).
Issue #30 defines the host compatibility result for this flow in [`docs/network-compatibility-and-admission.md`](../network-compatibility-and-admission.md).
Issue #30 must not implement this graphical screen.
Issue #31 defines the hosted-service lifecycle for this flow in [`docs/network-host-service-lifecycle.md`](../network-host-service-lifecycle.md).
Issue #31 must not implement this graphical screen.
Issue #38 owns its graphical controls, focus, disabled reasons, and visual evidence.

Entry is `NET-01` → Host. Successful confirmed startup enters `NET-04`; startup failure enters `NET-08`; Back from editable setup returns directly to `MENU-01` before a session exists.

## Session name

- Editable Host setup must offer an optional, initially empty session name for Browse. Start session must remain available for an otherwise valid setup with an empty name or a valid value containing only Unicode whitespace; that session has no custom name.
- The field must accept at most 64 bytes of well-formed UTF-8 and follow the control, newline, NUL, and bidirectional-control exclusions in the [bounded name policy](../network-trust-and-abuse-limits.md#bounded-validation). Preserve valid nonblank names verbatim, including case and spaces. Reject an invalid or overlong typing or paste insertion as a whole, keep the previous value, and show feedback without repeating the rejected text. A rejected insertion must not block an otherwise valid Start.
- Start session must finalize the name for that attempt. Starting and Cancelling must not allow edits. Completed Cancel and Edit setup must retain the draft; eligible Retry must use the retained name. Back discards the draft, and a fresh Host setup must not inherit it from an earlier session. Do not save it as a local preference or offer in-session renaming.
- [NET-DIR-039](../network-host-directory.md#public-session-name) owns publication, validation, and fallback. The name is public listing text, not a player name, credential, or session identity.

## Port input

- Editable Host Port must accept typing and paste containing only ASCII digits `0`–`9`, with at most five digits in the resulting value. Reject an insertion as a whole if it contains any other character or would exceed five digits; do not strip, truncate, or partially apply it. Keep the prior value and other setup unchanged. Show input feedback without echoing the rejected text; clear it after a successful edit or when Port loses focus.
- Keep Backspace editing, allow a blank draft, and preserve leading zeros within the five-digit limit. Only a value in `1–65535` is valid for Start session. A blank or out-of-range value must keep Start disabled with `Enter a valid port (1–65535).` Rejecting an insertion alone must not change Start eligibility or start a session. An accepted port edit retains the existing Password context rules under NET-PASS-013.
- These input rules apply only to editable `NET-02`. Direct Join, the port used for the listening selection, and host startup and recovery rules remain unchanged.

## Password setup

- Fresh Host setup must offer `Configure` with no active or focusable Password editor or password `Remove` action. `Configure` must replace itself with the existing Password editor and a separate `Remove` action.
- Password `Remove` must erase the entered password, clear any password-entry feedback, and restore `Configure` without changing other host settings. Configuring again must open an empty editor.
- Start session must use no password when the editor is closed or empty. An empty editor must not block otherwise valid startup, even after deleting all text. A non-empty value must retain its exact meaning under [NET-PASS-001–002 and NET-PASS-011–013](../network-host-directory.md#optional-password), including passwords containing only spaces.
- Completed startup Cancel and `Edit setup` must preserve any same-context password for continued editing under NET-PASS-013. Existing context-erasure rules still apply.

## Listening functional states

- **NET-02-listen-all:** `Listen on all` is enabled. Individual eligible choices appear checked and disabled. Enumeration failure does not block wildcard Start. The operating system determines interface coverage.
- **NET-02-listen-explicit:** `Listen on all` is disabled. Each eligible address has an independent enabled checkbox. First entry to this mode selects all currently eligible choices; later entries restore the retained explicit set.
- **NET-02-listen-empty:** Explicit mode has no selected address. Start session is disabled and the reason requests at least one listening interface.
- **NET-02-listen-invalid:** Explicit mode contains a selected address that is no longer eligible, or current eligibility cannot be established. Start session is disabled until selection is valid. The screen must identify unavailable selected choices so the host can clear them.
- **NET-02-listening-popup:** The popup is open over editable setup in either listening mode. Closing it retains checkbox changes and returns focus to `Listening interface`.

The mode and selected set remain editable only before startup. A checkbox action never creates a listener. Reopening the Network journey from Local Play resets the mode to `Listen on all` and resets the explicit set. All other retention and refresh rules reference NET-HOST-IF-005 through NET-HOST-IF-024 rather than introducing separate screen requirements.

## Presentation context

The current linked UX specification owns unified host settings, control grouping, popup layout, scrolling, and focus presentation. Legacy layout notes below are context only where that specification keeps the region unchanged; they must not restore an older layout.

- Use the scaled retro canvas with a `HOST NETWORK SESSION` title.
- Use the [NET-02 presentation contract](../design/screens/NET-02.md#hierarchy-and-controls) for the setup field order, Host-only copy, and focus.
- Show `Listen on all` and eligible individual choices according to the current functional contract.
- Show the IPv4 literal before a scope label such as `Same machine` or `Private LAN`.
- Do not offer an ineligible concrete address as an individual choice.
- Show the host's local Persons and Local Players panels with person and control assignment for each selected player.
- Do not show a profile selector, profile column, profile value, or profile-editing action.
- Follow the [NET-02 presentation contract](../design/screens/NET-02.md#local-player-count-and-common-password) for the local-player count. The listening popup may obscure the roster header.
- Footer actions are `Start session` and `Back`, with a persistent reason line below or adjacent to Start session.
- Keep the screen content inside the shared 24-logical-pixel canvas margin.
- Use a fixed title and setup-field region, a flexible setup region, and a fixed status and action region.
- Refer to the UX specification for the collapsed listening-mode and multiple-selection summary.
- Keep the split setup-panel top edge fixed when the selector opens.
- Overlay the expanded option list above lower content instead of moving the split panels.
- Limit the expanded list to the available canvas height and scroll its option rows when necessary.
- Keep one address per option row.
- Clip descriptive option text only after the complete IPv4 literal.
- Split the flexible setup region between Persons and Local Players with one 8-logical-pixel gap.
- Keep the two setup regions equal in height.
- Let each setup list scroll vertically without moving its title or actions.
- Keep each person and control assignment on one row.
- Clip an overlong row value inside its column.
- Keep the persistent validation or lifecycle status above the footer actions.
- Wrap a long status at word boundaries and grow the status region upward without covering setup controls.

## Navigation and significant variants

- Editable setup is the representative state. Start session remains disabled until Port, `Listening interface`, and every local-player requirement are valid.
- First entry must use `NET-02-listen-all`.
- Disabling `Listen on all` must enter the applicable explicit-selection state.
- Explicit Start must revalidate every selected address before service creation or the startup clock begins.
- An unavailable selected explicit address must keep `NET-02` editable and show `Selected listening interface is no longer available. Choose another interface.`
- Invalid explicit selection must not start a service attempt or create a listener.
- Wildcard Start must not depend on individual-address enumeration.
- Editable setup must let the host add or remove local player slots before Start session begins.
- Start session must finalize the displayed local-player count and ordered slot set for the startup attempt.
- Starting and Cancelling must not permit a local player slot to be added, removed, transferred, or reordered.
- Starting must show exactly `Starting session…` and `Startup can take up to 10 seconds.`.
- Starting must lock every setup control.
- Starting must replace Start session and Back with Cancel.
- Starting must not show Retry or permit another startup attempt.
- Starting must not say `Listening`, `Ready`, `Connected`, or `Playable`.
- Accepted Cancel must show exactly `Cancelling session…` until cleanup completes.
- Cancelling must keep every setup control locked and must not accept another Cancel.
- Completed Cancel must return to editable `NET-02` with the port and local-player setup retained.
- Completed Cancel must retain the listening mode and explicit selected set.
- Completed Cancel may permit the host to change the retained local-player count before a new attempt.
- Completed Cancel must not show a success or failure message.
- Confirmed startup enters `NET-04` and identifies this participant as Host.
- Confirmed startup must commit the exact ordered host player identities and ownership for the displayed slot count.
- Confirmed readiness strictly before 10 seconds enters `NET-04`; at or after 10 seconds startup fails and leaves no listener.
- A port conflict or transport startup failure that is confirmed before timeout enters `NET-08` with the specific supported reason.
- A hosted-service exit before readiness enters `NET-08` with `Hosted session stopped before it was ready.`.
- A startup attempt without a complete result at the deadline enters `NET-08` with `Hosted session startup timed out.`.
- Another confirmed startup failure enters `NET-08` with `Hosted session could not start.`.
- An invalid host gameplay-content manifest must enter `NET-08` with `Hosted gameplay content is invalid. Restore the supported gameplay content and restart the application.`
- An invalid host gameplay-content manifest must leave no listener or session.
- An invalid host gameplay-content manifest must disable Retry for the current application session.
- Edit setup must return here with the listening mode, explicit selected set, port, and local-player setup retained.
- Eligible Retry must reuse retained setup after cleanup and apply the validation rules for the retained listening mode.
- The [NET-08 exit](network-failure.md#exit-and-contextual-return) returns to `MENU-01` after cleanup.
- A confirmed invalid host manifest must take precedence over a later startup timeout.
- An accepted user Cancel must take precedence over a later startup result.
- An accepted application shutdown must take precedence over a later startup result.
- A complete specific failure before the deadline must take precedence over a later timeout.
- Readiness must enter `NET-04` only when it is complete strictly before the deadline.
- Back discards uncommitted network setup only; it does not alter the local-only `MENU-01` setup.

## Truthful copy, disabled reasons, and input

- Example disabled reasons are `Enter a valid port (1–65535)`, `Select an eligible listening interface`, `Selected listening interface is no longer available. Choose another interface.`, `Add at least one local player`, and `Assign a valid control to every local player`.
- No dedicated-service administration, automatic LAN discovery, or NAT control may appear. NET-PASS owns optional password setup. Listening selection must follow the current trust policy.
- Interface enumeration and selection must not change an interface, route, firewall, Docker network, NAT rule, port-forwarding rule, or other network infrastructure.
- Interface enumeration must not discover another host or session.
- Editable focus order is defined in the [NET-02 presentation contract](../design/screens/NET-02.md#hierarchy-and-controls).
- The selector must use a textual focus indicator that does not rely on color.
- The host must be able to open the popup and independently toggle enabled checkboxes with pointer, keyboard, or controller input.
- Keyboard or controller directional input must move through interface options while the selector is open.
- Escape or controller Back must close the expanded selector and retain focus on `Listening interface`.
- Escape or controller Back must activate Back only when the selector is closed and no startup is active.
- Starting focus must move to Cancel.
- Cancelling must keep a visible status, but it must have no activatable control.
- Tab or directional input must move focus.
- Enter, Space, or controller Confirm must activate the focused control.
- A pointer must be able to open the collapsed selector and toggle each enabled checkbox choice.
- Escape or controller Back must activate Cancel while Starting.
- Every selected local player and control assignment must be operable by keyboard and controller, with a visible textual focus state.
- The host must be able to select any established keyboard preset or detected supported controller preset for each owned local player.
- The setup must permit the same control preset for more than one owned local player.
- Controller detection and connection changes must preserve the established local device behavior.
- A selected person's colors, hair, and headband must be resolved by the initiating client under NET-VIS-018–024, without adding profile UI or changing person/control selection.
- A profile or cosmetic difference must not create a setup warning or prevent Start session.
- A required default network visual resource failure must use the existing required-resource failure behavior and must not load peer content as a fallback.
- The invalid host-manifest reason and disabled Retry reason must remain readable without color, sound, or transient motion.

Current representative: [SS-016 — editable Host setup](../design/screenshots/README.md#current-ss-016).
