# Graphics settings

**Display > Use recommended settings** picks these for your PC or Steam Deck. **Display > Use original settings** brings back the Xbox look.

![Graphics settings](../images/rejet-graphics.png)

| Setting | What it does |
|---|---|
| **Display > Internal resolution** | How sharp the game is drawn, up to 4K |
| **Display > Aspect ratio** | 4:3, or widescreen with a wider view |
| **Graphics > Anti-aliasing** | Smoother edges |
| **Graphics > Texture filtering** | Sharper textures at an angle |
| **Graphics > Draw distance** | How far away buildings and items appear |
| **Graphics > High frame rate mode** | Up to 120 FPS for smoother motion (experimental) |

If the game runs slowly, turn off High frame rate mode if you use it, then lower draw distance, then anti-aliasing, then resolution.

## Draw distance

The original Xbox game can show noticeable building pop-in as you move between areas within a level. ReJet offers three settings under **Graphics > Draw distance**:

| Setting | Description |
|---|---|
| **Original** | Preserves the original Xbox draw distance. Default on Steam Deck. |
| **Nearby** | Draws more of the surrounding environment and makes items visible from further away. Recommended on PC. |
| **Far** | Extends the draw distance further, at a greater performance cost. |

On Steam Deck, Nearby can dip to around 45 FPS during quick turns, while Far has been observed dropping to 20–30 FPS. Original is recommended if maintaining 60 FPS is your priority.

## High frame rate mode

Jet Set Radio Future moves everything 60 times a second, and running it faster would speed up the whole game. This mode keeps the game at its own speed and draws an extra picture between every two of its frames, so motion looks smoother.

It's experimental and off by default. Turn it on under **Graphics > High frame rate mode (experimental)**.

- **You need a display running at 120 Hz or faster.** 120 and 240 Hz give the most even motion. If yours can go that fast but ReJet says it's at 60 Hz, change the rate in Windows' display settings.
- **It needs a faster PC,** as every scene is drawn twice. If your PC can't keep up, ReJet goes back to 60 FPS for ten seconds and then tries again.
- **Controls react slightly later,** by about 8 milliseconds.
- **Some things still move at 60 FPS,** including sparks, spray and other effects. Split screen and ReJet's own menu stay at 60 too.
- **You may see the odd flicker.** If you do, [tell me where](../../README.md#found-a-bug).

## Comparisons

The following comparisons show the same frame of the intro fly-through with original and enhanced rendering settings, enlarged 2x to highlight the differences.

### Anti-aliasing

Smooths jagged edges on rails, buildings and character outlines.

![Original rendering compared with 8x MSAA](../images/compare-antialiasing.png)

### Texture filtering

Keeps textures sharp when viewed at an angle, particularly on roads and rooftops.

![Original rendering compared with 16x anisotropic filtering](../images/compare-filtering.png)
