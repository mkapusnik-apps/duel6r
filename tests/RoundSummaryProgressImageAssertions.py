#!/usr/bin/env python3
"""Pixel-level assertions for the real round-summary SDL/OpenGL harness."""

import functools
import os
import subprocess
import sys

import SharedArenaImageAssertions as final_images


WIDTH = 1280
HEIGHT = 900
LABEL_WIDTH = 176
LABEL_HEIGHT = 32
BACKING_HEIGHT = 40
SUMMARY_HEADER = (0, 0, 255)
PANEL_STRIP = (350, 386)
PANEL_BOTTOM = PANEL_STRIP[0] - 28 + 160 + 3 * 32  # Three rows in the Local fixture.
RETIRED_COUNTER_TOP = HEIGHT - 16 - BACKING_HEIGHT
PREDATOR_NAME_CHARACTERS = len("Predator")


def fail(message):
    raise SystemExit(f"round-summary-progress: FAIL: {message}")


def pixels(path):
    output = subprocess.check_output(
        ["convert", path, "-resize", f"{WIDTH}x{HEIGHT}!", "-depth", "8", "rgb:-"]
    )
    expected = WIDTH * HEIGHT * 3
    if len(output) != expected:
        fail(f"unexpected decoded image size for {path}: {len(output)}")
    return output


def pixel(image, x, y):
    offset = (y * WIDTH + x) * 3
    return image[offset], image[offset + 1], image[offset + 2]


def white(image, x, y):
    red, green, blue = pixel(image, x, y)
    return min(red, green, blue) >= 205 and max(red, green, blue) - min(red, green, blue) <= 48


def white_count(image, box):
    left, top, right, bottom = box
    return sum(white(image, x, y) for y in range(top, bottom) for x in range(left, right))


def blue_strip_bands(image):
    rows = []
    for y in range(300, 430):
        blue = 0
        # Sample the glyph-free left end of the strip. SCORE text punches
        # holes in the middle, while a duplicate no-progress panel extends
        # this same opaque edge to a second vertical origin.
        for x in range(345, 535):
            red, green, value = pixel(image, x, y)
            if red <= 20 and green <= 20 and value >= 220:
                blue += 1
        if blue >= 180:
            rows.append(y)
    bands = []
    for row in rows:
        if not bands or row != bands[-1][1]:
            bands.append([row, row + 1])
        else:
            bands[-1][1] = row + 1
    return [tuple(band) for band in bands]


def only_blue_strip(image, label):
    """Identify the panel by its single opaque SCORE strip."""
    bands = blue_strip_bands(image)
    if len(bands) != 1:
        fail(f"{label}: expected exactly one summary panel/SCORE strip, got bands {bands}")
    return bands[0]


def blue_strip_bounds(image, strip):
    """Return the longest opaque-blue run in the SCORE strip."""
    best = None
    for y in range(*strip):
        run_start = None
        for x in range(300, 981):
            red, green, blue = pixel(image, x, y)
            opaque_blue = red <= 20 and green <= 20 and blue >= 220
            if opaque_blue and run_start is None:
                run_start = x
            if not opaque_blue and run_start is not None:
                candidate = (run_start, x)
                if best is None or candidate[1] - candidate[0] > best[1] - best[0]:
                    best = candidate
                run_start = None
        if run_start is not None:
            candidate = (run_start, 981)
            if best is None or candidate[1] - candidate[0] > best[1] - best[0]:
                best = candidate
    return best


@functools.lru_cache(maxsize=None)
def expected_text_mask(font_path, text):
    raw = subprocess.check_output([
        "convert", "-background", "black", "-fill", "white", "-font", font_path,
        "-pointsize", "32", f"label:{text}", "-resize", f"{LABEL_WIDTH}x{LABEL_HEIGHT}!",
        "-depth", "8", "gray:-",
    ])
    if len(raw) != LABEL_WIDTH * LABEL_HEIGHT:
        fail(f"could not render expected label {text!r}")
    return [value >= 64 for value in raw]


def menu_message_evidence(image, message):
    """Identify the exact centered modal message panel rendered by Menu."""
    logical_width, logical_height = 850, 700
    panel_width = min(790, len(message) * 8 + 60)
    panel_height = 20
    panel_x = (logical_width - panel_width) // 2
    panel_y = (logical_height - panel_height) // 2
    scale = min(WIDTH / logical_width, HEIGHT / logical_height)
    offset_x = (WIDTH - logical_width * scale) / 2

    def screen_x(value):
        return round(offset_x + value * scale)

    def screen_y(value):
        return round(value * scale)

    left, right = screen_x(panel_x), screen_x(panel_x + panel_width)
    top, bottom = screen_y(panel_y), screen_y(panel_y + panel_height)

    def pink(x, y):
        red, green, blue = pixel(image, x, y)
        return red >= 220 and 165 <= green <= 230 and 165 <= blue <= 230

    # Text only occupies the middle of the panel, so the inset ends provide
    # stable fill evidence. The black frame and exact width distinguish the
    # expected prompt from the surrounding menu controls.
    center_y = (top + bottom) // 2
    fill_points = [
        (x, y)
        for y in range(top + 4, bottom - 4)
        for x in list(range(left + 5, left + 25)) + list(range(right - 25, right - 5))
    ]
    pink_fill = sum(pink(x, y) for x, y in fill_points)
    black_frame = 0
    frame_points = []
    for y in range(top, bottom + 1):
        frame_points.extend(((left, y), (right, y)))
    for x in range(left, right + 1):
        frame_points.extend(((x, top), (x, bottom)))
    for x, y in frame_points:
        red, green, blue = pixel(image, x, y)
        black_frame += max(red, green, blue) <= 30

    matched = pink_fill >= int(len(fill_points) * 0.75) and black_frame >= int(len(frame_points) * 0.45)
    return matched, (
        f"message-panel={message!r} bounds=({left},{top})..({right},{bottom}) "
        f"pink-fill={pink_fill}/{len(fill_points)} black-frame={black_frame}/{len(frame_points)}"
    )


def observed_text_mask(image, left, top):
    return [
        white(image, left + x, top + y)
        for y in range(LABEL_HEIGHT)
        for x in range(LABEL_WIDTH)
    ]


def dice(first, second):
    overlap = sum(a and b for a, b in zip(first, second))
    total = sum(first) + sum(second)
    return 2.0 * overlap / total if total else 0.0


def crop_mask(mask, box):
    left, top, right, bottom = box
    return [
        mask[y * LABEL_WIDTH + x]
        for y in range(top, bottom)
        for x in range(left, right)
    ]


def played_numeral_region(expected_masks):
    """Return the tight label-relative box whose pixels distinguish numerals."""
    changing = [
        (x, y)
        for y in range(LABEL_HEIGHT)
        for x in range(LABEL_WIDTH)
        if len({mask[y * LABEL_WIDTH + x] for mask in expected_masks.values()}) > 1
    ]
    if not changing:
        fail("rendered round-progress numerals do not have a changing region")
    return (
        min(x for x, _ in changing),
        min(y for _, y in changing),
        max(x for x, _ in changing) + 1,
        max(y for _, y in changing) + 1,
    )


def label_evidence(image, font_path, left, label_top, total):
    expected_masks = {
        played: expected_text_mask(font_path, f"Rounds: {played}|{total}")
        for played in range(10)
    }
    numeral_region = played_numeral_region(expected_masks)
    numeral_scores = {played: 0.0 for played in expected_masks}
    full_scores = {played: 0.0 for played in expected_masks}
    for top in range(label_top - 4, label_top + 4):
        observed = observed_text_mask(image, left, top)
        observed_numeral = crop_mask(observed, numeral_region)
        for played, expected in expected_masks.items():
            numeral_scores[played] = max(
                numeral_scores[played],
                dice(observed_numeral, crop_mask(expected, numeral_region)),
            )
            # The full-label score remains an exact-format guard. It no longer
            # selects the played count because its mostly shared glyphs made
            # tiny rasterization differences outweigh the changing numeral.
            full_scores[played] = max(full_scores[played], dice(observed, expected))
    return numeral_scores, full_scores, numeral_region


def has_top_progress(image):
    # The live finite-round indicator has an opaque black 136x18 backing and
    # white glyphs. Requiring both avoids treating bright arena scenery as UI.
    dark = 0
    for y in range(2, 21):
        for x in range(571, 709):
            red, green, blue = pixel(image, x, y)
            dark += max(red, green, blue) <= 5
    glyphs = white_count(image, (575, 3, 706, 20))
    return dark >= 1700 and glyphs >= 75, dark, glyphs


def counter_padding_matches(image, left, backing_top, color, tolerance=0):
    right = left + LABEL_WIDTH
    return all(
        max(abs(actual - expected) for actual, expected in zip(pixel(image, x, y), color)) <= tolerance
        for y in range(backing_top, backing_top + BACKING_HEIGHT)
        for x in range(left - 8, right + 8)
        if y < backing_top + 4 or y >= backing_top + 36 or x < left or x >= right
    )


def has_counter_at(image, backing_top):
    left = (WIDTH - LABEL_WIDTH) // 2
    return (
        counter_padding_matches(image, left, backing_top, SUMMARY_HEADER)
        or counter_padding_matches(image, left, backing_top, (0, 0, 0), tolerance=5)
    ) and white_count(image, (left, backing_top + 4, left + LABEL_WIDTH, backing_top + 36)) >= 75


def has_non_final_counter(image):
    if has_counter_at(image, RETIRED_COUNTER_TOP):
        return True
    table_width = (PREDATOR_NAME_CHARACTERS + 26) * 16
    strip = final_images.round_status_geometry((WIDTH - table_width) // 2, table_width, PANEL_BOTTOM,
                                               "Rounds: 1|5", "Next in 6s")
    return round_status_evidence(image, strip)[0]


def round_status_evidence(image, strip):
    progress = "Rounds: 1|5"
    next_label = "Next in 6s"
    left = final_images.round_status_label_left(strip, progress)
    right = final_images.round_status_label_left(strip, next_label, right_half=True)
    return final_images.has_round_status_surface(
        image, strip, (left, left + LABEL_WIDTH), (right, right + len(next_label) * 16)
    ), left, right


def summary_state_evidence(image, played, total, font_path):
    """Return whether a frame has the complete expected summary semantics."""
    if total > 0 and played == total:
        # Completed games use the approved shared final shell, not the legacy
        # centered non-final strip or the live arena's top progress indicator.
        try:
            final_images.assert_shared_final_body(
                image, "final", players=3, teams=0, name_characters=PREDATOR_NAME_CHARACTERS
            )
            final_images.assert_final_status_strip(
                image, "final", font_path, 3, 0, played, total, name_characters=PREDATOR_NAME_CHARACTERS
            )
        except AssertionError as error:
            return False, str(error)
        return True, f"shared final shell, three result rows, Rounds: {played} | {total}, End of Game"
    bands = blue_strip_bands(image)
    non_final_limited = total > 0 and played < total
    expected_strip = PANEL_STRIP
    if bands != [expected_strip]:
        return False, f"score-strip bands={bands}, expected={[expected_strip]}"

    # A finite non-final summary has only the score-panel footer counter.
    # Unlimited summaries have no round progress in either location.
    top_progress, _, _ = has_top_progress(image)
    expected_top_progress = total > 0 and not non_final_limited
    if top_progress != expected_top_progress:
        return False, (
            f"top-progress shown={top_progress}, expected={expected_top_progress}"
        )

    label_diagnostic = "non-final counter not applicable"
    if non_final_limited:
        strip_bounds = blue_strip_bounds(image, expected_strip)
        if strip_bounds is None:
            return False, "SCORE strip horizontal bounds unavailable"
        strip = (strip_bounds[0], PANEL_BOTTOM - 48, strip_bounds[1], PANEL_BOTTOM - 12)
        surface, progress_left, next_left = round_status_evidence(image, strip)
        if not surface:
            return False, "full-width round-status strip is not opaque blue at the 12px panel inset"
        if has_counter_at(image, RETIRED_COUNTER_TOP):
            return False, "duplicate counter at the retired client-bottom placement"
        countdown = max(final_images.glyph_similarity(image, f"Next in {seconds}s", next_left, strip[1] + 2)
                        for seconds in range(1, 7))
        if countdown < 0.42:
            return False, f"right-half next-round countdown is missing: similarity={countdown:.3f}"
        numeral_scores, full_scores, region = label_evidence(
            image, font_path, progress_left, strip[1] + 2, total
        )
        winner = max(numeral_scores, key=numeral_scores.get)
        runner_up = max(
            (candidate for candidate in numeral_scores if candidate != winner),
            key=numeral_scores.get,
        )
        label_diagnostic = (
            f"played-numeral winner={winner} score={numeral_scores[winner]:.4f}, "
            f"runner-up={runner_up} score={numeral_scores[runner_up]:.4f}, "
            f"expected-full-label score={full_scores[played]:.4f}, "
            f"label-relative-region={region}, label-x={progress_left}"
        )
        if winner != played or numeral_scores[played] < 0.42:
            return False, (
                f"played-numeral winner={winner}, expected={played}, "
                f"scores={numeral_scores}, label-relative-region={region}, "
                f"label-x={progress_left}"
            )
        if full_scores[played] < 0.42:
            return False, (
                f"exact Rounds: {played}|{total} full-label score="
                f"{full_scores[played]:.4f}, scores={full_scores}, label-x={progress_left}"
            )
    elif has_non_final_counter(image):
        return False, "excluded unlimited summary retained the non-final counter"

    return True, f"complete expected summary semantic state; {label_diagnostic}"


def is_expected_summary_state(image, played, total, font_path):
    return summary_state_evidence(image, played, total, font_path)[0]


def assert_included(root, font_path, label, played, frames=("summary-early.png", "summary-late.png")):
    for frame in frames:
        image = pixels(os.path.join(root, label, frame))
        strip = only_blue_strip(image, f"{label}/{frame}")
        if strip != PANEL_STRIP:
            fail(f"{label}/{frame}: expected unobstructed score strip with no progress-row gap at rows 350..385, got {strip}")
        strip_bounds = blue_strip_bounds(image, strip)
        if strip_bounds is None:
            fail(f"{label}/{frame}: could not determine SCORE strip horizontal bounds")
        semantic_match, semantic_diagnostic = summary_state_evidence(
            image, played, 5, font_path
        )
        if not semantic_match:
            fail(
                f"{label}/{frame}: expected exact Rounds: {played}|5 and countdown in the in-panel strip; "
                f"semantic evidence: {semantic_diagnostic}"
            )
        if white_count(image, (550, 350, 730, 386)) < 250:
            fail(f"{label}/{frame}: SCORE heading is missing or obstructed")
        if white_count(image, (550, 387, 895, 417)) < 180:
            fail(f"{label}/{frame}: score-table title is missing or overlaps the heading")
        shown, dark, glyphs = has_top_progress(image)
        if shown:
            fail(f"{label}/{frame}: duplicate top-center progress remained (dark={dark}, glyphs={glyphs})")


def assert_excluded(root, label, relative_path, expect_top):
    image = pixels(os.path.join(root, relative_path))
    strip = only_blue_strip(image, label)
    if strip != PANEL_STRIP:
        fail(f"{label}: unchanged score strip expected at rows 350..385, got {strip}")
    shown, dark, glyphs = has_top_progress(image)
    if shown != expect_top:
        fail(f"{label}: top-center progress expectation failed (shown={shown}, dark={dark}, glyphs={glyphs})")
    if has_non_final_counter(image):
        fail(f"{label}: excluded summary retained the non-final counter")


def assert_first(root, font_path):
    assert_included(
        root,
        font_path,
        "first",
        1,
        ("winner-while-tab-held-early.png", "winner-while-tab-held-late.png"),
    )
    assert_excluded(root, "active-tab", "first/active-tab.png", True)

    for frame in ("next-round-first.png", "next-round-settled.png"):
        image = pixels(os.path.join(root, "first", frame))
        shown, dark, glyphs = has_top_progress(image)
        if not shown:
            fail(f"{frame}: next-round top progress was not restored (dark={dark}, glyphs={glyphs})")
        if blue_strip_bands(image):
            fail(f"{frame}: round-summary panel remained on the next-round frame")
        if has_non_final_counter(image):
            fail(f"{frame}: non-final counter remained on the next active round")


def main():
    if len(sys.argv) != 3:
        fail("usage: assertions.py TEST_ROOT FONT_PATH")
    root, font_path = sys.argv[1:]
    assert_first(root, font_path)
    for label, played in (("resumed", 3), ("penultimate", 4)):
        assert_included(root, font_path, label, played)
    for frame in ("summary-early.png", "summary-late.png"):
        matched, diagnostic = summary_state_evidence(
            pixels(os.path.join(root, "final", frame)), 5, 5, font_path)
        if not matched:
            fail(f"final/{frame}: {diagnostic}")
    assert_excluded(root, "unlimited", "unlimited/summary.png", False)

    print("round-summary-progress: all visual behavior assertions passed")


if __name__ == "__main__":
    main()
