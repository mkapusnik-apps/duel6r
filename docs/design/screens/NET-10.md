# NET-10 — Mixed session browser

Functional authority: [network-browser](../../screens/network-browser.md), [host-directory](../../network-host-directory.md), especially NET-DIR-013/014/027/032/034–038 and NET-PASS-001–018, and product-owned NET-ADM/NET-SOLO. Presentation retains mixed Hosting, common Password, and bound selection in both hosting modes. Product owns public name disclosure, phase decoding, eligibility, the common encrypted channel, supported clients, waiting admission, and final closure.

Structural sources: [NET-10 results](../wireframes/NET-10/NET-10.svg), [NET-10-E empty](../wireframes/NET-10/NET-10-E.svg), and [NET-10-U failed refresh](../wireframes/NET-10/NET-10-U.svg).

States retain NET-10-loading, NET-10-results, NET-10-empty, NET-10-stale, NET-10-unavailable, NET-10-dedicated-idle, and NET-10-dedicated-reserved. NET-10-dedicated-unsupported is retired for the four approved baseline clients; do not reuse it for ordinary full, stale, busy, closed, or security failure. Product owns its retirement in the functional inventory. Browse retains the existing list and framed selected details, paging, and single footer row. Discovery, selection, eligibility, joining, recovery, and NET-03 copy remain unchanged.

## Presentation and allocation

The [unified presentation](../../design.md#unified-network-presentation) applies. Inline empty/error presentation, upper Refresh, and the single-row footer supersede the grey list replacement and lower Refresh/two-row footer. Six columns, selected details, reserved paging, and bound setup remain.

The Browse window is the existing raised panel at (24, 24), 802 by 544 logical pixels, not the surrounding 850 by 700 menu canvas. Keep that panel and its title chrome unchanged. Body components must stay at least 8 logical pixels inside its outer left, right, and bottom edges: four more than the former 4-pixel inset. This leaves 6 pixels inside its 2-pixel bevel, or 4 pixels when a 2-pixel outer focus keyline is present. Keep the existing top allocation below the title; add no new panel, decorative space, or text-size change.

- **UX-NET-10-001** BROWSE SESSIONS must remain above the reserved directory-feedback allocation without `Sessions listed` on successful results.
- **UX-NET-10-002** The table must retain its inset white body and fixed grey heading strip.
- **UX-NET-10-003** Row selection must retain its selection fill/text, textual marker, and separate focus outline.
- **UX-NET-10-004** The six headings must be `Session / endpoint`, `Mode`, `Hosting`, `Players`, `Phase`, and `Access`, in that order.
- **UX-NET-10-005** Selected details must remain below the table and above paging with room for full endpoint/identity and eligibility. The read-only region must have a thin black border, at least 8 logical pixels of inner padding, and a 12-logical-pixel gap below the list. The border must not imply an action or add a focus stop.
- **UX-NET-10-006** Pagination must show both framed directions when either direction exists and hide both when neither exists.
- **UX-NET-10-007** The current page label must not invent a total and must hide with unnecessary pagination.
- **UX-NET-10-008** The footer must use the single-row geometry and action order defined below.
- **UX-NET-10-009** The table must lose visible rows before details, paging, or footer overlap.
- **UX-NET-10-010** Loading, empty, stale, and unavailable feedback must retain their owning allocation.
- **UX-NET-10-011** Session / endpoint must retain the largest column allocation.
- **UX-NET-10-012** Show the validated custom name instead of the endpoint in `Session / endpoint` when the listing has one under NET-DIR-039. Clip long names and fallback endpoints inside that column without splitting UTF-8 characters. Selected details must expose the complete name and endpoint through wrapping and existing scrolling when needed.
- **UX-NET-10-013** Full selected session identity and mode must remain separately labeled and accessible without smaller text or split UTF-8 characters.

Use the relative allocation in the wireframes. Keep `Session / endpoint` widest and fit `Team deathmatch`, `Player-hosted`, `Restricted`, and `Unconfirmed` without clipping or reducing the text size. Preserve fixed-height rows, full-row pointer targets, and the table/details relationship. A row count must not take precedence over required detail readability.

On the existing logical canvas, inset the heading strip to (32, 490), 786 by 20, and the list body to (32, 248), 786 by 242. Preserve ten visible rows at the existing 22-logical-pixel pitch. Place the detail border at (32, 108), 786 by 128. Keep its 8-pixel inner padding and 12-pixel list separation. Necessary eligibility explanations and ongoing/final-round context must stay inside the padding without covering paging or actions. These bounds apply to results, empty, and unavailable variants; hidden selected metadata must remain hidden.

### Selected details and connected players

- **UX-NET-10-047** For an inspectable selection, divide the detail interior into two approximately equal halves. In the left half, show `Session name` first only when the listing has a valid custom name. Keep the existing `Session` identity, `Mode`, `Endpoint`, and `Protection` on their own labeled lines. Wrap overlong values at complete UTF-8 characters and keep eligibility and match context separate and readable. If the lines overflow, allow the parameter viewport to scroll without moving the border or covering the reason, paging, or footer.
- **UX-NET-10-048** In the right half, move the standard inset white listbox up into the former heading space and omit `Connected players` without a replacement heading. Keep five visible rows at the existing height and text size. This is a read-only list: no player selection, action, or transfer of session selection. Right-align a fixed, non-interactive count line below the box, clear of its focus outline and inside the detail border. Show `N connected` using the validated connected roster length, not the table's occupancy. For vertical overflow, show the visible range and total instead (for example, `11–15 / 15`), without repeating the total. Keep the existing `Col …` cue on the same line when names overflow horizontally. Make all 15 rows reachable vertically and let the user scroll across clipped names without splitting UTF-8 characters.
- **UX-NET-10-049** Use `No connected players.` in the box with `0 connected` below it only for a validated empty roster. Use `Player names unavailable.` with no count or overflow cue when an inspectable selection has no current valid roster, including while pending, age-stale, or expired. Neither message is a player row or input target. With no inspectable selection, hide the listbox and count line; do not add a placeholder to the successful empty or failed read layouts.

Within selected details, only viewports with overflow may receive focus. Use the normal focus keyline and supported keyboard, controller, and pointer scrolling within the applicable viewport. Route pointer scrolling to the viewport under the pointer, and directional scrolling to the focused viewport; neither may move the session selection or page. Read-only scrolling must not trigger Join. If a detail viewport loses overflow or becomes hidden, use UX-NET-10-040. Use the existing desktop canvas and scale at all supported sizes; never reduce type to fit either half.

## Upper Refresh and single-row footer

These values use the existing 850 by 700 logical canvas and bottom-left renderer origin. SVG coordinates are top-left structural allocation.

- **UX-NET-10-042** Refresh must occupy (706, 518), 112 by 24 logical pixels: 4 pixels left of its former position, with unchanged vertical allocation and size.
- Refresh must retain right edge 818 and an 8-logical-pixel gap above header top 510.
- Its 2-logical-pixel outer focus keyline must retain 6 logical pixels of clearance from the header and title strip at 550.
- Loading and age-stale feedback must move their left origin 4 logical pixels right and keep at least 8 logical pixels of clearance from the Refresh focus keyline.
- The footer under UX-NET-10-008 must show Join selected, Direct connect, and Back at (32, 32), (300, 32), and (568, 32), respectively. It remains the lowered single row, moved up only 4 pixels for the bottom inset.
- Each footer action must measure 250 by 32 logical pixels with 18-logical-pixel gaps, fitting the inset width without reducing caption size.
- Captions must remain centered at the standard 16-logical-pixel text size.
- Whole button rectangles must remain pointer targets with current pressed, disabled, focus, and canvas-scaling behavior.
- The former lower Refresh action must not remain as a separate affordance or activation target. Direct connect must occupy its approved single-row footer bounds. Conditional paging must keep the 8-pixel gap above that row: Previous page at (32, 72) and Next page at (568, 72), each 250 by 24, with the centered current-page label between them moved up 4 pixels. Former bounds must not retain duplicate action targets.

Forward traversal must cycle Refresh → table → left detail viewport if scrollable → connected-player listbox if scrollable → Previous page → Next page → Join selected → Direct connect → Back → Refresh. Reverse traversal must reverse this cycle. Both must skip hidden, disabled, or non-scrollable read-only targets. Without detail overflow, traversal is unchanged.

Initial results focus remains on the table. Completed empty/error focus remains on Refresh when enabled. Pending initial-read focus remains on Direct connect. This browser-specific cycle must not change focused-disabled retention on other screens.

## Mixed row content

- **UX-NET-10-014** Hosting must show Player-hosted or Dedicated from validated classification rather than infer it from an address or password flag.
- **UX-NET-10-015** For open admission in either hosting kind, `Access` must show `Open` for validated no-password protection or `Restricted` for validated password protection. Selected details must separately show `Protection: No password` or `Protection: Password` for any inspectable row, including when admission is blocked.
- **UX-NET-10-016** Access and selected details must not disclose passwords, owner tokens, or reconnect credentials.
- **UX-NET-10-017** Hosting and Access must not imply verified endpoint identity, certificate validation, or universal reachability.
- **UX-NET-10-018** Players must show authoritative advertised count and effective capacity as count / limit, including reserved slots.
- **UX-NET-10-019** A prepared empty dedicated session must show Idle and 0 / limit without inventing participants, a controller, or a round.
- **UX-NET-10-020** Dedicated idle details must omit `Ready empty session. Your role is confirmed only after admission.` without replacement text. This omission must not imply a role assignment or change dedicated idle behavior.
- **UX-NET-10-021** Controller reservation must show Reserved and truthful occupancy while Access reflects the separately advertised admission state.
- **UX-NET-10-022** Phase must show the product-decoded Lobby, Round 1, Started, Idle, Reserved, or Cleanup context independently from Access.
- **UX-NET-10-023** For visible rows, pending refresh or age-stale results must show `Unconfirmed` in Access. Otherwise the admission state `busy`, `closed`, or `full` must show `Busy`, `Closed`, or `Full`, respectively, regardless of password protection. `Closed` must stay `Closed` at capacity. Only open admission uses the protection-dependent labels in UX-NET-10-015.
- **UX-NET-10-024** Cleanup/busy details must explain the temporary block without service-administration or controller-election actions.
- **UX-NET-10-025** Unknown or unvalidated metadata must not default to Player-hosted, No password, Open, or a known mode, or open a credential task. Missing or unsupported mode metadata must follow existing directory validation and fail-closed handling; do not substitute an idle placeholder for rejected data.

For a prepared dedicated `Idle` session, the row and selected details must show `Not set` for Mode: the advertised default is not a configured match. For other validated rows, both must show the advertised gameplay mode as `Deathmatch`, `Predator`, or `Team deathmatch`. Mode is not a compatibility indicator; the actual connection retains the release/content checks. Retired Invite metadata must not be relabeled Password or No password. Product owns safe exclusion, fail-closed page handling, and legacy capability isolation.

## Selection and recovery

- **UX-NET-10-026** Join selected must open the applicable bound NET-03 task without connecting or reserving authority.
- **UX-NET-10-027** Selected dedicated rows must enter NET-03-B with bound hosting/protection, endpoint, and session identity.
- **UX-NET-10-028** Selected player-hosted rows must enter NET-03-E with the same read-only target/binding requirements.
- **UX-NET-10-029** Linux x86-64, Windows x86-64, Linux AArch64/Pi 5, and experimental Apple Silicon macOS 14+ clients must show the same eligible Join selected action for both hosting types.
- **UX-NET-10-030** Dedicated details must omit the former Mac/Pi unsupported reason and any replacement platform-warning step.
- **UX-NET-10-031** Stale or expired selection must require successful refresh and must not transfer binding to Direct connect.
- **UX-NET-10-032** Refresh must retain selection by the approved immutable listing/session identity rather than row position.
- **UX-NET-10-033** Same-identity phase changes must update details without claiming replacement or role assignment.
- **UX-NET-10-034** A removed or replaced selection must not select or join a substitute automatically.
- **UX-NET-10-035** Back from selected setup or failure must restore the browser without changing to another selected row.
- **UX-NET-10-036** Independent Direct connect must clear selection binding and secrets before unbound setup.

Protected selection initially focuses Password under UX-NET-03-063. No password selection initially focuses local setup under UX-NET-03-064 while Password remains optional and reachable. Both hosting types use the same encrypted connection; browser labels do not establish authenticated host identity. Hosting remains visible for lifecycle and role comprehension, not as a crypto choice. Password correction must preserve bound setup in both modes.

Full, closed, busy, and age-stale successful results remain inspectable. Failed reads hide cached rows/details. Necessary disabled explanations remain; a password requirement or the former dedicated platform exclusion must not disable otherwise eligible joining on an approved client. This client parity does not add Intel macOS or expand dedicated hosting platforms.

## Inline states and hidden input

- **UX-NET-10-037** Completed empty/error reads must retain all six headings over the existing inset white body and show one complete noninteractive description in standard 16-logical-pixel dark-grey #595959 text with at least 4 logical pixels of horizontal padding and contrast of at least 4.5:1.
- **UX-NET-10-038** Failed reads must hide cached rows and selected identity, endpoint, mode, hosting, and protection details without exposing a browser join target.
- **UX-NET-10-039** Hidden pagination and noninteractive empty/error bodies must have no pointer, wheel, keyboard, or controller input target.
- **UX-NET-10-040** If browser focus becomes unavailable or hidden, it must move to inspectable results, otherwise enabled Refresh, otherwise Direct connect.

Empty/error bodies must show no session rows, body dividers, separators, scrollbar, selection fill/marker, hover, focus, or action frame. Header dividers remain confined to the heading strip. The description must not wrap, truncate, or shrink. Status and paging spaces remain reserved.

| Existing state | Presentation |
|---|---|
| NET-10-results | Six-column table/details; no successful-load status; conditional pagination |
| NET-10-empty | `No active sessions listed. You can host a session or connect directly.` once in the white body; successful no-selection reason blank |
| NET-10-unavailable | `Directory unavailable. Direct connection and local play are still available.` once in the white body; cached rows/details hidden; necessary unavailable explanation retained |
| NET-10-stale | Age-stale successful rows inspectable; Access `Unconfirmed`; successful refresh required |
| NET-10-loading | Loading or refreshing in the reserved status region; no false empty/error outcome; joining disabled |

An empty intermediate page may use `No active sessions on this page. Continue with Next page.` Successful current populated results without selection and successful zero-row results must leave the reason line blank without a replacement instruction. Join selected remains disabled. Loading, unavailable, full, closed, stale, expired, and removed-selection explanations remain when applicable.

A generic Selected session label is permitted without retained metadata. A retry after failure must not expose cached selected details before success. Recovery presents retained selection only when its validated identity/session remains present; product owns that decision.

## Ongoing context

- **UX-NET-10-043** Known later-match details must show `Match in progress. Your players join next round if admitted.`; known final-round details must show `Final round in progress. You may not play in this match if admitted.`; unknown context must not promise immediate spawn.
- Selected details must retain full endpoint, identity/mode, protection meaning, and necessary state-dependent feedback. Every browser state must omit `The host confirms availability when you connect.` without replacement text. Authority still follows the functional contract; bound NET-03 guidance remains unchanged.
- **UX-NET-10-046** The browser must omit `A listing does not guarantee reachability.` in every state without replacement text.
- The existing `LAN-first.` text and vertical position must remain unchanged; the common horizontal inset applies to its placement only, without introducing absent copy.
- Context must wrap or use existing scrolling before it covers paging or the footer.
- **UX-NET-10-044** The results representative must show the selected protected session at `15 / 15` with 15 connected players and `Full`, alongside an eligible ongoing `Restricted` session, a genuinely completed `Closed` session, and a ready-idle dedicated `Open` session.
- **UX-NET-10-045** Started or password protection must not imply Closed; joining must follow product-authorized admission and existing freshness/capability checks, not the displayed Access label.

Product determines eligibility and the confirmed lobby, immediate-play, Connected-waiting, or rejection destination. The UI must not infer that decision from Phase, capacity, a listing label, or a local timer.

## Requirement reference compatibility

Each identifier has one canonical meaning in this file.

| Imported develop reference | Canonical composed requirement |
|---|---|
| UX-NET-10-011 inline states | UX-NET-10-037 |
| UX-NET-10-008 upper Refresh | UX-NET-10-042 |
| UX-NET-10-012 single-row footer | UX-NET-10-008 |
| UX-NET-10-013 ongoing details | UX-NET-10-043 |
| UX-NET-10-014 representative | UX-NET-10-044 |
| UX-NET-10-015 phase/admission | UX-NET-10-045 |

## Acceptance

Check both browser traversal directions with keyboard/controller and scaled pointer targets at 850 by 700, 1280 by 720, and 1920 by 1080. Check unchanged Refresh caption/status/focus clearance, the taller list and its last visible row, padded detail containment, equal lowered footer sizes/gaps, conditional paging clearance, and complete inline descriptions. Necessary reasons and long selected values must remain readable; the removed captions must not leave replacement instructions or new input targets.

Check single/multiple pages, refresh-driven pagination changes, hidden input exclusion, blank successful no-selection reasons, failed populated refresh, recovery identity present/absent, and age-stale inspection. Check mixed Password/No password, dedicated Idle/Reserved/Cleanup, full/closed states, long context, and independent Direct. On each approved client, check pointer, keyboard Confirm, and controller Confirm entry to eligible dedicated setup without the retired platform block.

Both selected hosting modes must retain immutable targets and protection-aware Password focus. All joining paths must use the same validated availability, freshness, identity, capability, and admission checks. Stills do not establish those behaviors, security, leases, or lifecycle authority.

### Minimum native capture matrix

Use the existing native Linux x86-64 Docker Release GL4/Lua ON profile with shipped font and assets and the full 1280 × 900 client. Use disposable display names in owned sessions. Apply the [catalog capture standard](../screenshots/README.md#capture-standard).

| Wireframe | State | Visible result | Destination |
|---|---|---|---|
| `NET-10` | `NET-01` → Join, fresh mixed results under UX-NET-10-044; select the named protected `15 / 15` Full lobby and scroll to the last connected player | The selected row shows its custom name; at least one other row shows endpoint fallback. The selected details show the name, original identity and complete endpoint, `Protection: Password`, full reason, and disabled Join. Five final player names appear in the white listbox, with no heading and `11–15 / 15` right-aligned below it. | `docs/design/screenshots/NET-10/NET-10.png` |

Reuse the existing [NET-10-E empty](../screenshots/README.md#current-net-10-e) and [NET-10-U unavailable](../screenshots/README.md#current-net-10-u) stills for their unchanged layout. Check that pending and stale rows distinguish unconfirmed session labels from connected-player names, which must be hidden; failed, empty, and removed selections must hide old selected details. Unchanged stills do not prove these transitions. Check true empty versus unavailable copy and left/right overflow at the existing minimum viewport, with the complete session name and the first and fifteenth connected-player names reachable. No new still is needed for every listing state, platform, NET-03, or gameplay.
