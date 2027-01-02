"""Draws the letters of ReJet's speech bubbles (loader/res/hud/talk_letters_*.png): the title menu's capitals (title_words.py)
with a thinner stroke, the small letters that go with them, and what English speech needs besides. No font: they're ReJet's
own. Also loader/core/ui/talk_letters.gen.h, where each letter is and how wide.

Usage: python tools/art/talk_letters.py   (needs Pillow)
"""
from PIL import Image

import title_words as tw

T = 0.15       # stroke, of a capital's height
TALL = 0.72    # a small letter's height, of a capital's
GAP, SPACE = 0.13, 0.45
HEIGHT, ROOM = 150, 1.36  # a capital's pixels (enough for 4K), and the strip's height of that: room for g, j, p, q and y
LETTERS = ["ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789-./", ",'\"!?:;()"]


def shapes():
    """As title_words.shapes: capitals, digits, small letters and punctuation. y 0 is a capital's top, 1 the line."""
    lines, fills = (dict(d) for d in tw.shapes(T))
    half, slant = T / 2, T * 1.3
    above = 1 - TALL                       # a small letter's top
    top, base = above + half, 1 - half     # its upper and lower strokes
    mid, low = above + TALL / 2, 1.27 - half
    bend, turn = .21, (mid - top) / 2      # its corners, and the s's
    w, r, left = 1.0, 1.0 - half, half

    def slash(x0, y0, x1, y1):
        return [(x0, y0), (x0 + slant, y0), (x1 + slant, y1), (x1, y1)]

    def dot(x, y):
        return [(x, y), (x + T, y), (x + T, y + T), (x, y + T)]

    def comma(y):
        return [(0, y), (T, y), (T, y + T), (T * .5, y + T * 1.9), (0, y + T * 1.9)]

    def tick(x):
        return [(x, 0), (x + T, 0), (x + T * .85, .3), (x + T * .15, .3)]

    # the capitals' diagonals, as thin as the rest
    fills.update({
        "N": [slash(0, 0, 1.25 - slant, 1)], "R": [slash(.55, .6, 1.2 - slant, 1)], "Q": [slash(.66, .55, 1.24 - slant, 1)],
        "V": [slash(0, 0, .625 - slant / 2, 1), slash(1.25 - slant, 0, .625 - slant / 2, 1)],
        "K": [slash(1.18 - slant, 0, .5, .5), slash(.5, .5, 1.2 - slant, 1)],
        "X": [slash(0, 0, 1.25 - slant, 1), slash(1.25 - slant, 0, 0, 1)], "Z": [slash(1.13 - slant, T * .9, .02, 1 - T * .9)],
    })
    bowl = [(w / 2, top), (r, top, bend), (r, base, bend), (left, base, bend), (left, top, bend), (w / 2, top)]
    lines.update({
        "a": (w, [[(.07, top), (r, top, bend), (r, 1)], [(r, mid + .02), (left, mid + .02, .15), (left, base, .15), (r, base)]]),
        "b": (w, [[(left, 0), (left, 1)], [(left, top), (r, top, bend), (r, base, bend), (left, base)]]),
        "c": (.92, [[(.92, top), (left, top, bend), (left, base, bend), (.92, base)]]),
        "d": (w, [[(r, 0), (r, 1)], [(r, top), (left, top, bend), (left, base, bend), (r, base)]]),
        "e": (w, [[(w - .04, base), (left, base, bend), (left, top, bend), (r, top, bend), (r, mid + .03, .03), (left, mid + .03)]]),
        "f": (.66, [[(.66, half), (.1 + half, half, bend), (.1 + half, 1)], [(0, top), (.6, top)]]),
        "g": (w, [[(r, top), (left, top, bend), (left, base, bend), (r, base)], [(r, above), (r, low, bend), (.07, low)]]),
        "h": (w, [[(left, 0), (left, 1)], [(left, top), (r, top, bend), (r, 1)]]),
        "i": (T, [[(left, above), (left, 1)]]),
        "j": (.42, [[(.42 - half, above), (.42 - half, low, .17), (0, low)]]),
        "k": (.98, [[(left, 0), (left, 1)]]),
        "l": (.42, [[(left, 0), (left, base, .17), (.42, base)]]),
        "m": (1.42, [[(left, above), (left, 1)], [(left, top), (1.42 - half, top, bend), (1.42 - half, 1)], [(.71, top), (.71, 1)]]),
        "n": (w, [[(left, above), (left, 1)], [(left, top), (r, top, bend), (r, 1)]]),
        "o": (w, [bowl]),
        "p": (w, [[(left, above), (left, 1.27)], [(left, top), (r, top, bend), (r, base, bend), (left, base)]]),
        "q": (w, [[(r, above), (r, 1.27)], [(r, top), (left, top, bend), (left, base, bend), (r, base)]]),
        "r": (.66, [[(left, 1), (left, top, bend), (.66, top)]]),
        "s": (.95, [[(.91, top), (left, top, turn), (left, mid, turn), (.95 - half, mid, turn), (.95 - half, base, turn), (.03, base)]]),
        "t": (.68, [[(.1 + half, .08), (.1 + half, base, bend), (.68, base)], [(0, top), (.64, top)]]),
        "u": (w, [[(left, above), (left, base, bend), (r, base, bend), (r, above)]]),
        "v": (1.02, []),
        "w": (1.42, [[(left, above), (left, base, bend), (1.42 - half, base, bend), (1.42 - half, above)], [(.71, above + .16), (.71, base)]]),
        "x": (1.02, []),
        "y": (w, [[(left, above), (left, base, bend), (r, base)], [(r, above), (r, low, bend), (.07, low)]]),
        "z": (.95, [[(.02, top), (.93, top)], [(.02, base), (.93, base)]]),
        "!": (T, [[(left, 0), (left, 1 - T * 1.75)]]),
        "?": (1.02, [[(.02, half), (1.02 - half, half, bend), (1.02 - half, .5, .2), (.5, .5, .05), (.5, 1 - T * 1.75)]]),
        ".": (T, []), ",": (T, []), ":": (T, []), ";": (T, []), "'": (T, []), '"': (T * 2.6, []),
        "/": (.8, []),
        "(": (.42, [[(.42, half), (left, half, .2), (left, base, .2), (.42, base)]]),
        ")": (.42, [[(0, half), (.42 - half, half, .2), (.42 - half, base, .2), (0, base)]]),
    })
    fills.update({
        "i": [dot(0, above - T * 1.75)], "j": [dot(.42 - T, above - T * 1.75)],
        "k": [slash(.95 - slant, above, T * .5, mid + .1), slash(.36, mid - .06, .98 - slant, 1)],
        "v": [slash(0, above, .51 - slant / 2, 1), slash(1.02 - slant, above, .51 - slant / 2, 1)],
        "x": [slash(0, above, 1.02 - slant, 1), slash(1.02 - slant, above, 0, 1)],
        "z": [slash(.93 - slant, above + T * .9, .02, 1 - T * .9)],
        "!": [dot(0, 1 - T)], "?": [dot(.5 - half, 1 - T)], ".": [dot(0, 1 - T)],
        ",": [comma(1 - T)], ":": [dot(0, above + T * .3), dot(0, 1 - T)], ";": [dot(0, above + T * .3), comma(1 - T)],
        "'": [tick(0)], '"': [tick(0), tick(T * 1.6)], "/": [slash(.8 - slant, 0, 0, 1)],
    })
    return lines, fills


def main():
    face, rows = shapes(), []
    cell = round(tw.CELL * HEIGHT * tw.SQUASH)
    cells = max(map(len, LETTERS))
    for n, letters in enumerate(LETTERS):
        strip = Image.new("RGBA", (cell * cells, round(HEIGHT * ROOM)), (255, 255, 255, 0))
        for i, c in enumerate(letters):
            strip.paste(tw.draw_word(c, face, T, HEIGHT, ROOM), (i * cell, 0))
            rows.append((c, n, i, face[0][c][0] * tw.SQUASH))
        strip.save(tw.OUT / f"talk_letters_{n + 1}.png", optimize=True)
    lines = ["/* Generated by tools/art/talk_letters.py. Do not edit. The speech bubbles' letters: which strip, which place in it, how wide.",
             " * Measures are of a capital's height; the strip is TALK_ROOM of it, with the line at 1. */",
             f"#define TALK_CELLS {cells}", f"#define TALK_CELL {cell / HEIGHT:.4f}f", f"#define TALK_ROOM {round(HEIGHT * ROOM) / HEIGHT:.4f}f",
             f"#define TALK_GAP {GAP * tw.SQUASH:.4f}f", f"#define TALK_SPACE {SPACE * tw.SQUASH:.4f}f",
             "static const struct { char c; unsigned char strip, cell; float w; } TALK_LETTERS[] = {"]
    lines += ["    {'%s', %d, %d, %.4ff}," % ("\\'" if c == "'" else c, n, i, w) for c, n, i, w in rows] + ["};", ""]
    (tw.OUT.parents[1] / "core/ui/talk_letters.gen.h").write_text("\n".join(lines), encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
