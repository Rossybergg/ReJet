"""Draws the words of ReJet's title menu, file screen and loading screen (loader/res/hud/title_*.png): white letters on transparent, no font.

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
}
# Diagonals, as filled shapes.
FILLS = {
    "N": [[(0, 0), (.3, 0), (1.25, 1), (.95, 1)]],
    "V": [[(0, 0), (.26, 0), (.625, .78), (.99, 0), (1.25, 0), (.76, 1), (.49, 1)]],
    "R": [[(.5, .62), (.8, .62), (1.2, 1), (.88, 1)]],
}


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


def draw_word(text):
    h = HEIGHT * OVER
    width = sum(SPACE if c == " " else GLYPHS[c][0] + GAP for c in text) - GAP
    im = Image.new("L", (round(width * h * SQUASH), h), 0)
    d = ImageDraw.Draw(im)
    x = 0.0

    def poly(points):
        d.polygon([((x + a) * h * SQUASH, b * h) for a, b in points], fill=255)

    for c in text:
        if c == " ":
            x += SPACE
            continue
        w, paths = GLYPHS[c]
        for path in map(rounded, paths):
            for i, ((ax, ay), (bx, by)) in enumerate(zip(path, path[1:])):
                n = math.hypot(bx - ax, by - ay)
                if n < 1e-6:
                    continue
                nx, ny = -(by - ay) / n * T / 2, (bx - ax) / n * T / 2
                poly([(ax + nx, ay + ny), (bx + nx, by + ny), (bx - nx, by - ny), (ax - nx, ay - ny)])
                if i:  # a round joint between the pieces
                    poly([(ax + T / 2 * math.cos(k * math.pi / 12), ay + T / 2 * math.sin(k * math.pi / 12)) for k in range(24)])
        for shape in FILLS.get(c, []):
            poly(shape)
        x += w + GAP
    cover = im.resize((im.width // OVER, HEIGHT), Image.LANCZOS)
    white = Image.new("L", cover.size, 255)
    return Image.merge("RGBA", (white, white, white, cover))


if __name__ == "__main__":
    for name, text in WORDS.items():
        out = OUT / f"title_{name}.png"
        draw_word(text).save(out, optimize=True)
        print(out.name)
