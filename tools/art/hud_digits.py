"""Draws the ReJet HUD's digits and the words beside them (loader/res/hud/hud_digits.png, hud_word_*.png) in the menus' lettering
(title_words.py), white with a smooth black outline, so they read over any part of the game.

The digits' strip has a cell each for 0 to 9, x, comma and full stop; menu.c measures each one's ink.
Usage: python tools/art/hud_digits.py   (needs Pillow)
"""
import math

from PIL import Image, ImageChops, ImageDraw

import title_words as tw

HEIGHT = 192                # pixels: enough for a 4K screen
OVER = 4                    # drawn this much larger, then scaled down
INK_TOP, INK_BOTTOM = .34, .95  # of the height, outline included (menu.c lines things up by these)
KEY = .062                  # the outline, of the height
# Each word's size beside a number of height 1 (menu.c's WORD_* too): words are drawn smaller than the digits, so their
# outline is thicker here by as much, and both come out the same on screen.
WORDS = {"tricks": ("TRICKS", .837), "pts": ("PTS", .608), "get": ("GET", .728)}
ORDINAL_SIZE = .564
ORDINALS = ["ST", "ND", "RD", "TH"]


def ink(text, height):
    """The letters' cover, `height` tall."""
    mask = tw.draw_word(text).getchannel("A")
    return mask.resize((round(mask.width * height / mask.height), height), Image.LANCZOS)


def comma(height):
    w = round(height * .26 * tw.SQUASH * 1.25)
    mask = Image.new("L", (w, round(height * 1.1)), 0)
    ImageDraw.Draw(mask).polygon([(0, height - w), (w, height - w), (w, height), (w * .45, height * 1.1), (w * .02, height * 1.1), (w * .3, height), (0, height)], fill=255)
    return mask


def outlined(size, parts, thickness=KEY):
    """White parts [(mask, x, y)] on one black outline. Clear pixels are black too, so no white bleeds in at the edges."""
    white = Image.new("L", (size[0] * OVER, size[1] * OVER), 0)
    for mask, x, y in parts:
        white.paste(mask, (round(x), round(y)), mask)
    r, cover = thickness * size[1] * OVER, white
    for ring in (r, r / 2):
        for k in range(48):
            a = k * math.pi / 24
            cover = ImageChops.lighter(cover, ImageChops.offset(white, round(ring * math.cos(a)), round(ring * math.sin(a))))
    white, cover = (m.resize(size, Image.BOX) for m in (white, cover))
    return Image.merge("RGBA", (white, white, white, cover))


def main():
    H, key = HEIGHT * OVER, KEY * HEIGHT * OVER
    top, bottom = INK_TOP * H + key, INK_BOTTOM * H - key
    tall, cell = round(bottom - top), round(HEIGHT * 2 / 3)
    parts = []
    for i, c in enumerate("0123456789x,."):
        mask = comma(tall) if c == "," else ink(c.upper(), round(tall * .82) if c == "x" else tall)
        y = top if c != "x" else bottom - mask.height
        parts.append((mask, (i + .5) * cell * OVER - mask.width / 2, y))
    outlined((cell * 13, HEIGHT), parts).save(tw.OUT / "hud_digits.png", optimize=True)

    for name, (text, size) in WORDS.items():  # the words fill their pictures, on the digits' baseline
        key = KEY / size * H
        tall = round(H * .964 - 2 * key)
        mask = ink(text, tall)
        outlined((math.ceil((mask.width + 2 * key) / OVER) + 2, HEIGHT), [(mask, key + OVER, H * .964 - key - tall)], KEY / size).save(tw.OUT / f"hud_word_{name}.png", optimize=True)
    key = KEY / ORDINAL_SIZE * H
    tall = round(H * .964 - 2 * key)
    x, parts = key + OVER, []
    for text in ORDINALS:
        mask = ink(text, tall)
        parts.append((mask, x, H * .964 - key - tall))
        x += mask.width + 2 * key + .12 * H
    outlined((math.ceil((x - .12 * H) / OVER) + 2, HEIGHT), parts, KEY / ORDINAL_SIZE).save(tw.OUT / "hud_word_ord.png", optimize=True)


if __name__ == "__main__":
    main()
