"""Draws the words of ReJet's title menu, file screen and loading screen (loader/res/hud/title_*.png): white letters on transparent, no font.
Also the whole alphabet in the same letters (title_letters_1.png to _3.png, and loader/core/ui/letters.gen.h, how wide each is), for names.

The letters are ReJet's own, built from strokes in the logo's style: one thick line with rounded corners, upright.
Usage: python tools/art/title_words.py   (needs Pillow)
"""
import math
from pathlib import Path

from PIL import Image, ImageDraw

OUT = Path(__file__).resolve().parents[2] / "loader/res/hud"
WORDS = {"new_game": "NEW GAME", "load_game": "LOAD GAME", "vs_mode": "VS MODE", "press_start": "PRESS START",
         "save_game": "SAVE GAME", "now_loading": "NOW LOADING", "file_1": "FILE 1", "file_2": "FILE 2", "file_3": "FILE 3",
         "yes": "YES", "no": "NO"}
HEIGHT = 240  # pixels: enough for a 4K screen
OVER = 4      # drawn this much larger, then scaled down
T = 0.255     # stroke, of the letters' height
GAP, SPACE, SQUASH = 0.13, 0.6, 0.8


def shapes(T):
    """The letters for a stroke T thick: their centre lines, and the diagonals as filled shapes."""
    TOP, BOT, L, RAD = T / 2, 1 - T / 2, T / 2, 0.24
    MID = (.5 - TOP) / 2  # the S's corners: two of them share half the height
    R, X = 1.2 - T / 2, 1.5 - T / 2

    # Each letter: its width, then centre lines as (x, y[, corner radius]) points, for a letter 1 high.
    GLYPHS = {
        "N": (1.25, [[(L, 1), (L, 0)], [(R + .05, 1), (R + .05, 0)]]),
        "E": (1.15, [[(1.13, TOP), (L, TOP, RAD), (L, BOT, RAD), (1.13, BOT)], [(L, .5), (1.03, .5)]]),
        "W": (1.5, [[(L, 0), (L, BOT, RAD), (X, BOT, RAD), (X, 0)], [(.75, .3), (.75, BOT)]]),
        "G": (1.2, [[(1.17, TOP), (L, TOP, RAD), (L, BOT, RAD), (R, BOT, .12), (R, .52, 0), (.62, .52)]]),
        "A": (1.2, [[(L, 1), (L, TOP, RAD), (R, TOP, .12), (R, 1)], [(L, .6), (R, .6)]]),
        "M": (1.5, [[(L, 1), (L, TOP, .02), (X, TOP, RAD), (X, 1)], [(.75, TOP), (.75, 1)]]),
        "L": (1.08, [[(L, 0), (L, BOT, RAD), (1.08, BOT)]]),
        "O": (1.2, [[(.6, TOP), (R, TOP, RAD), (R, BOT, RAD), (L, BOT, RAD), (L, TOP, RAD), (.6, TOP)]]),
        "D": (1.2, [[(0, TOP), (R, TOP, .3), (R, BOT, .3), (0, BOT)], [(L, 0), (L, 1)]]),
        "V": (1.25, []),
        "S": (1.15, [[(1.13, TOP), (L, TOP, MID), (L, .5, MID), (1.15 - T / 2, .5, MID), (1.15 - T / 2, BOT, MID), (.02, BOT)]]),
        "P": (1.18, [[(L, 1), (L, TOP, .02), (R, TOP, RAD), (R, .62, RAD), (L, .62)]]),
        "R": (1.2, [[(L, 1), (L, TOP, .02), (R, TOP, RAD), (R, .6, RAD), (L, .6)]]),
        "T": (1.12, [[(0, TOP), (1.12, TOP)], [(.56, TOP), (.56, 1)]]),
        "I": (.255, [[(L, 0), (L, 1)]]),
        "F": (1.12, [[(1.12, TOP), (L, TOP, RAD), (L, 1)], [(L, .52), (1.0, .52)]]),
        "Y": (1.2, [[(L, 0), (L, .55, .2), (R, .55, .2), (R, 0)], [(.6, .5), (.6, 1)]]),
        "1": (.6, [[(0, TOP), (.6 - L, TOP, .02), (.6 - L, 1)]]),
        "2": (1.15, [[(.02, TOP), (1.15 - L, TOP, .18), (1.15 - L, .5, .18), (L, .5, .18), (L, BOT, .02), (1.15, BOT)]]),
        "3": (1.15, [[(.02, TOP), (1.15 - L, TOP, .18), (1.15 - L, BOT, .18), (.02, BOT)], [(.2, .5), (1.15 - L, .5)]]),
        "B": (1.2, [[(L, .5), (L, TOP, .02), (R - .05, TOP, .18), (R - .05, .5, .18), (L, .5)], [(L, .5), (R, .5, .18), (R, BOT, .18), (L, BOT, .02), (L, .5)]]),
        "C": (1.15, [[(1.13, TOP), (L, TOP, RAD), (L, BOT, RAD), (1.13, BOT)]]),
        "H": (1.2, [[(L, 0), (L, 1)], [(R, 0), (R, 1)], [(L, .5), (R, .5)]]),
        "J": (1.12, [[(1.12 - L, 0), (1.12 - L, BOT, RAD), (0, BOT)]]),
        "K": (1.2, [[(L, 0), (L, 1)], [(L, .5), (.62, .5)]]),
        "Q": (1.2, [[(.6, TOP), (R, TOP, RAD), (R, BOT, RAD), (L, BOT, RAD), (L, TOP, RAD), (.6, TOP)]]),
        "U": (1.2, [[(L, 0), (L, BOT, RAD), (R, BOT, RAD), (R, 0)]]),
        "X": (1.25, []),
        "Z": (1.15, [[(.02, TOP), (1.13, TOP)], [(.02, BOT), (1.13, BOT)]]),
        "0": (1.2, [[(.6, TOP), (R, TOP, RAD), (R, BOT, RAD), (L, BOT, RAD), (L, TOP, RAD), (.6, TOP)], [(.6, .42), (.6, .58)]]),
        "4": (1.2, [[(L, 0), (L, .6, .12), (1.2, .6)], [(.88, .3), (.88, 1)]]),
        "5": (1.15, [[(1.13, TOP), (L, TOP, .02), (L, .5, .02), (1.15 - L, .5, .18), (1.15 - L, BOT, .18), (.02, BOT)]]),
        "6": (1.15, [[(1.08, TOP), (L, TOP, .2), (L, BOT, .18), (1.15 - L, BOT, .18), (1.15 - L, .5, .18), (L, .5)]]),
        "7": (1.12, [[(0, TOP), (1.12 - L, TOP, .12), (1.12 - L, .42, .2), (.56, .62, .1), (.56, 1)]]),
        "8": (1.2, [[(.6, TOP), (R - .04, TOP, .18), (R - .04, .5, .18), (L + .04, .5, .18), (L + .04, TOP, .18), (.6, TOP)],
                    [(.6, .5), (R, .5, .18), (R, BOT, .18), (L, BOT, .18), (L, .5, .18), (.6, .5)]]),
        "9": (1.15, [[(1.15 - L, .5), (L, .5, .18), (L, TOP, .18), (1.15 - L, TOP, .18), (1.15 - L, BOT, .2), (.07, BOT)]]),
        "-": (.6, [[(0, .5), (.6, .5)]]),
        ".": (.255, []),
    }
    # Diagonals, as filled shapes.
    FILLS = {
        "N": [[(0, 0), (.3, 0), (1.25, 1), (.95, 1)]],
        "V": [[(0, 0), (.26, 0), (.625, .78), (.99, 0), (1.25, 0), (.76, 1), (.49, 1)]],
        "R": [[(.5, .62), (.8, .62), (1.2, 1), (.88, 1)]],
        "K": [[(.45, .5), (.86, 0), (1.18, 0), (.77, .5), (1.2, 1), (.88, 1)]],
        "Q": [[(.62, .55), (.9, .55), (1.24, 1), (.93, 1)]],
        "X": [[(0, 0), (.31, 0), (1.25, 1), (.94, 1)], [(1.25, 0), (.94, 0), (0, 1), (.31, 1)]],
        "Z": [[(.82, .2), (1.13, .2), (.33, .8), (.02, .8)]],
        ".": [[(0, .74), (.255, .74), (.255, 1), (0, 1)]],
    }
    return GLYPHS, FILLS


GLYPHS, FILLS = shapes(T)
LETTERS = ["ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "0123456789-."]  # a strip each
CELL = 1.56  # each letter's place in its strip, of the letters' height (before SQUASH): a gap to its right


def rounded(path):
    """The centre line with its corners turned into curves."""
    out = [path[0][:2]]
    for before, corner, after in zip(path, path[1:], path[2:]):
        q, r = corner[:2], max(corner[2] if len(corner) > 2 else 0, .001)
        ends = []
        for p in (before[:2], after[:2]):
            d = math.dist(p, q)
            ends.append((q[0] + (p[0] - q[0]) / d * r, q[1] + (p[1] - q[1]) / d * r))
        for k in range(25):
            w = k / 24
            out.append(tuple((1 - w) ** 2 * a + 2 * w * (1 - w) * b + w * w * c for a, b, c in zip(ends[0], q, ends[1])))
    return out + [path[-1][:2]]


def draw_word(text, face=(GLYPHS, FILLS), t=T, height=HEIGHT, room=1):
    """`height` is a capital's; `room` the picture's, of it, for what hangs below the line."""
    glyphs, fills = face
    h = height * OVER
    width = sum(SPACE if c == " " else glyphs[c][0] + GAP for c in text) - GAP
    im = Image.new("L", (round(width * h * SQUASH), round(height * room) * OVER), 0)
    d = ImageDraw.Draw(im)
    x = 0.0

    def poly(points):
        d.polygon([((x + a) * h * SQUASH, b * h) for a, b in points], fill=255)

    for c in text:
        if c == " ":
            x += SPACE
            continue
        w, paths = glyphs[c]
        for path in map(rounded, paths):
            for i, ((ax, ay), (bx, by)) in enumerate(zip(path, path[1:])):
                n = math.hypot(bx - ax, by - ay)
                if n < 1e-6:
                    continue
                nx, ny = -(by - ay) / n * t / 2, (bx - ax) / n * t / 2
                poly([(ax + nx, ay + ny), (bx + nx, by + ny), (bx - nx, by - ny), (ax - nx, ay - ny)])
                if i:  # a round joint between the pieces
                    poly([(ax + t / 2 * math.cos(k * math.pi / 12), ay + t / 2 * math.sin(k * math.pi / 12)) for k in range(24)])
        for shape in fills.get(c, []):
            poly(shape)
        x += w + GAP
    cover = im.resize((im.width // OVER, im.height // OVER), Image.LANCZOS)
    white = Image.new("L", cover.size, 255)
    return Image.merge("RGBA", (white, white, white, cover))


def draw_letters():
    """The strips, and the header with each letter's width (of its height), so words can be put together at run time."""
    rows = []
    for n, letters in enumerate(LETTERS):
        cell = round(CELL * HEIGHT * SQUASH)
        strip = Image.new("RGBA", (cell * max(map(len, LETTERS)), HEIGHT), (255, 255, 255, 0))
        for i, c in enumerate(letters):
            strip.paste(draw_word(c), (i * cell, 0))
            rows.append((c, n, i, GLYPHS[c][0] * SQUASH))
        strip.save(OUT / f"title_letters_{n + 1}.png", optimize=True)
    lines = ["/* Generated by tools/art/title_words.py. Do not edit. ReJet's letters: which strip, which place in it, how wide (of the height). */",
             f"#define LETTER_CELLS {max(map(len, LETTERS))}", f"#define LETTER_CELL {round(CELL * HEIGHT * SQUASH) / HEIGHT:.4f}f", f"#define LETTER_GAP {GAP * SQUASH:.4f}f", f"#define LETTER_SPACE {SPACE * SQUASH:.4f}f",
             "static const struct { char c; unsigned char strip, cell; float w; } LETTERS[] = {"]
    lines += [f"    {{'{c}', {n}, {i}, {w:.4f}f}}," for c, n, i, w in rows] + ["};", ""]
    (OUT.parents[1] / "core/ui/letters.gen.h").write_text("\n".join(lines), encoding="utf-8", newline="\n")


if __name__ == "__main__":
    for name, text in WORDS.items():
        out = OUT / f"title_{name}.png"
        draw_word(text).save(out, optimize=True)
        print(out.name)
    draw_letters()
