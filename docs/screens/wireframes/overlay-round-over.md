# OVER-02 wireframe — Round-over summary

Representative viewport: 1280 by 900 desktop client.
This representative state is a non-final Team deathmatch result after the next round of a resumed match.
The match resumes with two completed rounds and shows the result after round 3 of 5.
The result retains the undivided shared arena and adds the animated winner-curtain sequence and score panel.
The fixed footer below the ranking rows matches the `---SCORE---` strip and is the only location for round count and the next-round countdown.
The screen has no mobile layout, so this single desktop wireframe covers the target overlay.

[![OVER-02 — Non-final Team round summary, round 3 of 5](../../design/wireframes/OVER-02/OVER-02.svg)](../../design/wireframes/OVER-02/OVER-02.svg)

The monochrome drawing shows the scoreboard, table and in-panel footer. The animated dark-red curtain and translucent production surfaces are described in annotations and [docs/design.md](../../design.md). [OVER-02](../overlay-round-over.md#layout-and-hierarchy) owns panel sizing and footer spacing; the SVG is schematic.

The counter uses the exact format `Rounds: <played>|<total>`.
The representative `3|5` value includes the completed round and the two rounds completed before resume.
`Rounds: 3|5` and the illustrative `Next in 2s` are centered in the left and right halves respectively, in 32 px white text.
The `---SCORE---` heading remains horizontally centered in its strip.
The heading strip uses the existing solid blue fill and extends 5 px beyond each outer-panel side.
The score heading remains the first panel content row. Score-table row spacing and panel side padding remain unchanged.
The top-center arena progress is hidden from the first summary frame through the last summary frame.
The top-center arena progress returns in the first visible frame of the next active round.
The curtain must continue to fade toward the documented dark red treatment after the opening phase.
The representative state uses four teams and two nested players per team.
Each team row touches its nested player rows without an internal gap.
Each adjacent group boundary uses an 8 px band.
Each band contains a 2 px white rule at 70% opacity with 3 px of clear space above and below it.
The rule spans the score-table width and does not cross the panel padding.
The three separator bands add 24 px to the representative panel height.
Two-team and three-team states use the same treatment with one and two separator bands.
Deathmatch and Predator outcomes use the same footer without these separators.
An unlimited-match variant retains its existing layout without the strip or either label.
Final results use the [final strip labels](../../design.md#shared-final-presentation), with no next-round countdown.
The active-round Team Tab overlay uses the same separator treatment without the footer or curtain.

See [SS-011](../../design/screenshots/README.md#current-ss-011) for the non-final four-team Local representative.
