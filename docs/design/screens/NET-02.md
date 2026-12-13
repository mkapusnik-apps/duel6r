# NET-02 — Host setup

Functional contract: [network-host-setup](../../screens/network-host-setup.md), including NET-HOST-IF-001–024 and NET-OWN-001. State `NET-02-password` consumes [NET-PASS-001 and NET-DIR-001/015](../../network-host-directory.md). Listening startup consumes [HSL-IF-001–005](../../network-host-service-lifecycle.md); publication consumes [NET-DIR-017–020](../../network-host-directory.md). Wireframes: [NET-02 editable](../wireframes/NET-02/NET-02.svg), [NET-02-LA wildcard popup](../wireframes/NET-02/NET-02-LA.svg), [NET-02-LE explicit popup](../wireframes/NET-02/NET-02-LE.svg), and [NET-02-P pending startup](../wireframes/NET-02/NET-02-P.svg). These variants do not add functional screen identities. NET-02-P remains unchanged.

Visual impact covers the Session name field, Listening interface field and popup, validation feedback, editable host footer, and the setup lists and roster-header count. The footer omits static listing/direct-play help and idle readiness text and uses one bottom action row. This section supersedes the legacy single-address selector presentation in `docs/design.md`; unrelated styling and input rules remain authoritative. Product owns mode initialization, retention, eligibility, startup, and publication outcomes. No design-system token changes are required.

## Presentation and allocation

The [shared visual baseline](../../design.md#unified-network-presentation) applies.

- **UX-NET-02-001** The host task must keep a fixed title and endpoint region above two equal-height setup panels.
- **UX-NET-02-002** The first setup row must show `Name:` with its framed text field, then `Port:` with a separate framed text field on the same baseline. The Name field must align with the Listening interface and Password value areas; their labels remain in the left column.
- **UX-NET-02-003** The Port field must provide room for about eight standard text characters after padding, keeping all five digits and its existing focus cue visible without horizontal scrolling.
- **UX-NET-02-004** The collapsed listening interface selector must show the label `Interface:` and the existing listening mode and selection summary. Use this label in editable setup and behind the open popup. This replaces the older collapsed caption in the shared design system for NET-02 only; keep `LISTENING INTERFACE` as the popup title and retain live feedback. Static popup help must follow UX-NET-02-024, UX-NET-02-025, and UX-NET-02-032.
- **UX-NET-02-005** Persons and Local players and controls must each have a title strip and an independently contained white list body. Both panels and list bodies must extend downward by 44 logical px without moving their top edges, headings, or first rows. Both lists must use the additional height for ten complete visible rows instead of eight at their existing row pitches; further entries must remain accessible through existing scrolling.
- **UX-NET-02-006** Each player row must keep its existing control-assignment target separate from its Remove button.
- **UX-NET-02-007** The setup lists must give remaining horizontal space to person and control values after row-action bounds are reserved.
- **UX-NET-02-008** The fixed lower region must keep conditional validation/input feedback above one centered bottom action row, with Start session on the left and Back on the right. Both buttons must use the original Back button's bottom position and 32-logical-pixel height, retain their current horizontal allocation and 16-logical-pixel gap, and keep the shared control-clearance rules.
- **UX-NET-02-009** The listening popup must overlay lower body content inside the canvas without moving the setup headings or footer.
- **UX-NET-02-010** NET-02-P must present the existing startup status and timing help in a fixed status group above the sole Cancel action.
- **UX-NET-02-011** Cancelling must use the same progress allocation without an enabled Cancel, Start session, or Back affordance.

NET-02-P preserves the current separate progress presentation. It does not introduce a new editable form, setup summary, progress percentage, or directory-success claim. Retained setup remains available through the existing completed-cancel transition.

### Editable host geometry

These exact bounds use the existing 850 × 700 logical canvas and bottom-left origin. They apply to NET-02 and the underlying setup in NET-02-LA/LE only, not Join or NET-02-P. The original Back allocation in develop `07416c5ebb60657cd6de03cd9bd7e2c6383d9277` is y=38 with height 32; the bottom row restores that vertical allocation. Its lower edge is 38 px above the canvas bottom and 14 px above the enclosing panel's y=24 lower edge.

| Region | Left / bottom | Width / height | Preserved relationship |
|---|---|---|---|
| Name field | 224 / 494 | 292 / 24 | Aligned with the existing selector and Password value areas |
| Port field | 584 / 494 | 72 / 24 | Same baseline and height; 64 px of text width with 4 px padding on each side |
| Interface selector | 224 / 462 | 586 / 24 | Unchanged |
| Password controls | 224 / 430 | 586 / 24 overall | Unchanged; `Configure` or the masked field and `Remove` share the same row height |
| Start session | 117 / 38 | 300 / 32 | Left action; 44 px below the previous row at y=82 |
| Back | 433 / 38 | 300 / 32 | Right action; same vertical centerline and 16 px gap |
| Persons panel | 46 / 158 | 358 / 246 | Top remains y=404; height increases from 202 by 44 |
| Local players and controls panel | 426 / 158 | 398 / 246 | Same top, bottom and height as Persons |
| Persons list body | 48 / 162 | 354 / 220 | Top remains y=382; height increases from 176 by 44 |
| Local players and controls list body | 428 / 162 | 394 / 220 | Same top, bottom and height as Persons list body |

Keep an 8-logical-pixel vertical gap from the bottom of the Name/Port fields to the top of the Interface selector, matching the gap from the bottom of the selector to the top of either Password state. Measure between the unfocused control borders, excluding focus outlines. Move the Name and Port labels, values, focus outlines, pointer bounds, and inline Port input feedback with the first row. Keep `Name:` at x=50 and `Port:` at x=532. Keep both focus outlines clear of the title strip and neighboring controls. The row stays visible above the listening popup.

Keep the first row at y=364 and the existing 18 px Persons / 22 px local-player row pitches. Keep control-assignment and Remove bounds separate. Keep conditional feedback at (50,94) in the existing 16 px text. Retain blank idle feedback, readable conditional reasons, focus clearance and existing wrapping without covering lists or actions. The listening popup's lower edge remains y=202; its top edge adjoins the field as specified below. Other SVG positions remain structural approximations; the action bounds and this allocation table define the exact geometry.

## Hierarchy and controls

- Keep static `LAN-first` and same-line platform text absent in editable `HOST NETWORK SESSION`, including behind the listening popup. Keep the existing Listening interface, Password, roster, and footer allocation.
- Use the standard inset single-line fields and non-color focus cues. If the Name does not fit, show the trailing text and focus underscore when editing, or the leading text when unfocused. Mark the clipped end with an ellipsis at a complete UTF-8 character boundary. This changes only the visible text, not the name or its limit. Keep the existing feedback region for `Session name is too long or contains unsupported characters.` without obscuring a reason that disables Start session.
- Show `Use 1–5 digits.` to the right of Port when an insertion is rejected. Keep this feedback within the row and separate from the existing Start session validation and name/password feedback.
- Listening interface must present the eligible loopback, assigned private, and assigned public unicast IPv4 choices defined by NET-HOST-IF-002–003.
- Public address scope must not imply guaranteed Internet reachability.
- Keep the existing `Password` label and row after Listening interface. Show `Configure` alone in the row's value area by default. When the editor is open, keep the existing masked field inset on the left and place a separately framed `Remove` button to its right, on the same row. Give the editor the remaining width after reserving room for `Remove` and the shared control clearance.
- Omit `Password optional` in all Host setup states without replacement help. Switching the Password controls must not move the other endpoint fields, roster panels, feedback, footer, or listening popup.
- The UI must not place a password in a heading, status line, directory row, or endpoint.
- Port must keep initial focus under NET-HOST-IF-010. Keep Name immediately before Port in traversal, reachable by reverse traversal from Port. Forward traversal then goes from Port to Listening interface, then to `Configure` or the editor followed by `Remove`, then through the existing roster controls in reading order to Start session and Back. Each textbox must use only its visible rectangle as its pointer target after scaling. Captions, spacing, and vacated field bounds must not focus either textbox. Activating `Configure` must focus the editor; activating the password `Remove` must return focus to `Configure`. Both buttons must use the existing pointer, keyboard and controller interaction and focus treatments.
- Roster headings and the footer must remain fixed.
- Long rosters must scroll inside their existing regions.
- Editable host setup must omit `Listing does not guarantee reachability.`, `Direct play remains available.`, and `Ready to start a player-hosted session.` without replacement text. Existing errors, disabled reasons, input-rejection feedback, and non-static statuses must remain visible when present.
- Starting and Cancelling must retain their existing locked setup and Cancel behavior.
- Startup copy must not imply successful directory registration.

## Acceptance

At 850 × 700, the Password label, visible Password controls, validation, and footer must remain separate and readable. With the popup closed, the complete roster heading and count must remain readable and visibly separated, including at `Local players: 15`. Expanded interface options must remain inside the canvas. Focus must remain visible without color. Directory registration failure must not be presented as hosted-session startup failure when the host service is running. NET-04 owns registration feedback.

At 850 × 700 and 1280 × 720, keep the first row on one line without reducing text size. Check equal gaps with `Configure` and with the Password editor open. Check five visible Port digits and its focus cue, a long Name without overlap, and readable rejection feedback when shown. Check initial Port focus, forward and reverse traversal, and scaled pointer alignment. While the popup is open, neither textbox may receive pointer focus, typing, or paste. Closing the popup must restore selector focus without changing either value.

The editable representatives must show the default `Configure` state and the configured state with the focused mask and a separate `Remove` button. The two popup representatives must show wildcard coverage and an independent explicit subset without the old Password help in the exposed setup. The progress representative retains its prior scope. See the [current Host setup stills](../screenshots/README.md#current-ss-016) and the [pinned footer matrix and configured-state evidence][footer-evidence].

## Listening summary and popup

These requirements apply to `NET-02-listen-all`, `NET-02-listen-explicit`, `NET-02-listen-empty`, `NET-02-listen-invalid`, and `NET-02-listening-popup`. NET-02-LA represents the popup in wildcard mode. NET-02-LE represents the popup in explicit mode. Empty, unavailable, enumeration-failure, and overflow variants use the same structure; they do not need additional permanent wireframes.

- **UX-NET-02-012** Wildcard summary must read `Listen on all (0.0.0.0)`.
- **UX-NET-02-013** A valid single explicit selection must show its complete IPv4 literal before its scope label.
- **UX-NET-02-014** Multiple explicit selections must use `Explicit: N addresses` without implying that every available address is selected.
- **UX-NET-02-015** Empty explicit selection must use `Explicit: no addresses selected`.
- **UX-NET-02-016** Invalid explicit selection must use `Explicit: selection unavailable` and retain a readable validation reason below the setup panels.
- **UX-NET-02-017** The collapsed selector must keep its existing full field width and a persistent popup affordance.
- **UX-NET-02-018** The popup's top edge must meet the bottom edge of the framed `Interface:` field with no gap or overlap. Their left and right edges must align. Keep the shared clearance for actionable controls.
- **UX-NET-02-019** The popup must use the same layout in both modes, with a fixed heading, `Listen on all` row, and `Close` around the scrollable address-list viewport.
- **UX-NET-02-020** The address-list viewport must show five complete rows without scrolling when the list contains at least five rows. Keep the 24-logical-pixel row pitch and 4-logical-pixel inset above and below the rows. A constrained viewport must reduce visible rows before it reduces text size or covers the fixed footer.
- **UX-NET-02-021** Each address row must show one checkbox, its complete IPv4 literal, and a scope label such as `Same machine`, `Private LAN`, or `Public IPv4`.
- **UX-NET-02-022** Long interface descriptions must clip after the IPv4 literal and scope label inside the row.
- **UX-NET-02-023** Wildcard mode must show eligible address checkboxes checked with a flat disabled frame and readable text.
- **UX-NET-02-024** Wildcard mode must omit `Uses 0.0.0.0. The operating system controls coverage.` and `Turn off Listen on all to choose individual addresses.` without replacement help.
- **UX-NET-02-025** Explicit mode must omit `Only checked addresses will listen on the selected port.` and `Every selected bind must succeed.` without replacement help.
- **UX-NET-02-026** An unavailable selected address must retain its complete literal, checked checkbox, and textual `Unavailable` marker in the explicit list.
- **UX-NET-02-027** An unavailable selected address must remain clearable rather than appear as a disabled checked choice.
- **UX-NET-02-028** Enumeration failure must show `Individual addresses could not be listed.` in the list region without disabling the wildcard checkbox or presenting wildcard setup as invalid.
- **UX-NET-02-029** Empty explicit selection must show `Select at least one listening interface.` in the persistent validation region.
- **UX-NET-02-030** A stale explicit selection must show the product's exact `Selected listening interface is no longer available. Choose another interface.` reason in the persistent validation region.
- **UX-NET-02-031** Unknown current eligibility in explicit mode must show `Listening interfaces could not be verified. Use Listen on all or correct the selection.` without claiming that a specific address has disappeared.
- **UX-NET-02-032** The popup must provide a framed `Close` action without `Changes are kept when closed.` or replacement help. It must not add Apply or Cancel actions.
- **UX-NET-02-033** The popup must contain pointer interaction and focus while it is open so that covered setup controls and Start session cannot activate.
- **UX-NET-02-034** The popup must use the existing network panel, inset list, checkbox, disabled-state, and non-color focus treatments without new visual tokens.

On the 850 × 700 logical canvas, keep the popup at (224,202), with width 586 and top edge at y=462. Keep the listbox width. The 128-logical-pixel listbox spans y=256 to y=384. Its top edge is 20 logical px below the bottom edge of the `Listen on all` row. The `Close` frame and pointer target share bounds (690, 221, 108, 28), leaving 7 logical px between the frame and the listbox and 11 logical px to the nearest actionable address row. Keep enumeration feedback readable in its existing region.

The mode row is separate from the individual-address list. A checked wildcard row is not a select-all shortcut for explicit mode. The wildcard list illustrates OS coverage; it is not a complete interface-coverage guarantee. Do not add refresh, discovery, per-address ports, publication-address selection, or network-configuration actions.

## Popup input, focus, and containment

- **UX-NET-02-035** Opening the popup must place focus on `Listen on all` without toggling it from the opening input.
- **UX-NET-02-036** Tab, reverse Tab, and keyboard or controller directional navigation must reach the mode row, each enabled address row in displayed order, and Close.
- **UX-NET-02-037** Confirm, Enter, or Space on an enabled checkbox must toggle that checkbox without closing the popup.
- **UX-NET-02-038** Navigation to an off-screen address must scroll the list to show the full focused row and its focus outline.
- **UX-NET-02-039** Pointer activation bounds must include the checkbox and its label without overlapping another row.
- **UX-NET-02-040** Escape, controller Back, or Close must close the popup and return focus to Listening interface without activating the screen's Back action.
- **UX-NET-02-041** Disabled wildcard address rows must not activate or imply independently editable selections.
- **UX-NET-02-042** A focus retained on a row that becomes disabled must remain visible under the shared disabled-focus rule.
- **UX-NET-02-043** Mode changes must keep focus on Listen on all so that enabling address choices does not trigger an address toggle.
- **UX-NET-02-044** The popup must omit address-range text without replacement in wildcard and explicit modes, both initially and while scrolling. Overflowing addresses must remain accessible through existing scrolling.
- **UX-NET-02-045** The popup must keep its fixed controls and live feedback inside the existing 850 × 700 logical canvas at every supported desktop scale.

The popup ends above the validation region. It can cover Password and the roster panels, including the local-player count in the underlying header. Closing it restores their visibility without changing their allocation. The diagrams show approximate space allocation, not production typography or appearance. No mobile presentation is introduced.

## Listening UX acceptance

- **UX-NET-02-AC-001** At 850 × 700, 1280 × 720, and 1280 × 900, the collapsed summaries, popup heading, mode row, full IPv4 literals, Close action, and persistent validation must remain readable without overlap.
- **UX-NET-02-AC-002** Wildcard and explicit checkboxes must be distinguishable by their checked, disabled, focused, and enabled treatments without relying on color.
- **UX-NET-02-AC-003** Keyboard, controller, and pointer input must permit an independent explicit subset and popup closure without starting a service or leaving NET-02.
- **UX-NET-02-AC-004** Empty, stale, and unknown-eligibility explicit states must show a disabled Start reason and a discoverable recovery path through Listening interface.
- **UX-NET-02-AC-005** Enumeration failure in wildcard mode must preserve the wildcard summary and enabled listening-mode control without adding a listening-validation blocker.
- **UX-NET-02-AC-006** With six addresses, five complete rows must be visible initially and the sixth must be fully visible after scrolling. Neither mode may show address-range text initially or after scrolling. Overflow and maximum-length descriptions must preserve full addresses, focus bounds, Close, and the underlying status/footer. Clicking the moved Close button must return focus to `Interface:`.

Focused QA must also cover first explicit initialization, later mode restoration, a newly eligible unchecked address, stale-selection clearing, return focus, popup opening-input protection, maximum local slots, long names/control labels, invalid Port, and Cancel/Edit setup retention. Product criteria NET-HOST-IF-AC-001–007 and HSL-AC-019 own bind success, atomic cleanup, and reset behavior; screenshots alone cannot prove them. NET-04 owns publication-unavailable feedback and keeps its existing wireframes.

## Local-player count and common Password

Product-owned [NET-SOLO](../../network-play-first-release.md#hosted-solo-round-rules) and NET-PASS continue to govern hosted eligibility and password behavior. Presentation does not change capacity, listening, startup, or Local Play rules.

- **UX-NET-02-046** Show the live `Local players: N` count on the existing `LOCAL PLAYERS AND CONTROLS` header strip. Keep the title in place and right-align the count at the same baseline, with the same white 16-logical-pixel header text and a 6-logical-pixel right inset from the panel edge to mirror the title's left inset. The count is read-only text with no focus stop or pointer target. Do not duplicate the count below the panels or above the popup. Omit `Lobby 1–15` and `Match 1–15` without replacement in editable Host setup, including both popup states.
- **UX-NET-02-047** The canonical NET-02, NET-02-LA, and NET-02-LE representatives must use one valid local player/control and real eligible listening addresses without changing popup behavior or input targets.
- Common Password entry must retain product-owned UTF-8, byte-limit, whole-event rejection, masking, and context-erasure behavior.
- Password rejection feedback must remain secret-free in the existing validation region.

NET-02, NET-02-LA, and NET-02-LE share these count and Password requirements and the editable footer above. NET-02-P and every unrelated diagram remain unchanged. The [footer evidence matrix][footer-evidence] defines the affected representatives.

[footer-evidence]: https://github.com/mkapusnik-apps/duel6r/blob/dabdc89774962fac3e4951f46a6c5cfc6a18475a/docs/design/screenshots/README.md#net-02-current-footer-capture-matrix
