# Shimmering windows (fixed 2027-01-02, for 0.13.0)

**The fix: the depth test runs from far to near** (`d3d/depthkit.c`). The far plane is 0 and the near plane 1, so every
part of the test is turned round: the projection (z' = w - z, per fixed-function draw and at the end of each vertex
program), the compare functions, the clear values, the depth bias and screen-space vertices. The game's own state
values are kept as it set them.

- **Why it works (most likely):** a float near 1 has steps as coarse as the depth buffer's own, so working out the depth
  of a distant wall and of the window on it rounded differently from pixel to pixel. Near 0, where distant things now
  are, floats are far finer: two surfaces on one plane come out the same, and the later one wins everywhere.
- **Checked:** the user played Shibuya, Chuo Street and 99th Street and the shimmer was gone. `REJET_REVERSEDEPTH=0` goes
  back to the old way, for comparing. **Not yet checked:** the Steam Deck (issue 9), the US disc, and the patches on
  grind rails (KNOWN_BUGS.md).
- **Tried the same day:** a further near plane cuts into the skater, so it's out. Direct3D 9 silently ignores a viewport
  with MinZ above MaxZ, the simple way to turn depth round, which is why each part is turned by itself.

The research that led here, as it stood:

Distant windows, signs and wall panels flicker as the camera moves: half of a window shows, half doesn't, and it
changes from frame to frame. Seen in Chuo Street (the shop front under the blue pipe, the lit windows) and 99th
Street; probably what issue 9 saw on the Steam Deck. Listed in KNOWN_BUGS.md under the original game's own behaviour.

## What causes it

The game's own models. JSRF draws a building in several passes, one per texture, and some passes are windows, signs
and panels lying on a wall, either:

- **exactly on the wall's plane**: e.g. a wall triangle and a window triangle both at x = 3092.04443, overlapping, with
  different textures (some windows are wound the other way from the wall under them), or
- **a fraction of a unit in front**: e.g. panels at x = 3412.04 on a wall at 3412.24 (0.2 units), or 2952.07 on
  2952.04 (0.025).

Some of these details are separate models from their wall. With the game's 24-bit depth buffer, at a distance both
surfaces round to the same depth (within 1 to 3 steps of 6e-8), and the depth test (less or equal, written) lets
whichever rounds lower win each pixel. Hence the shimmer.

Found with the same-depth probe in bug captures (below), from captures in Chuo Street, 2026-12-16 and 17.

## Ruled out

- **Draw distance**: the same on Original, Nearby and Far.
- **Render-to-texture**: the earlier suspect was a stale, different scene.
- **The game's depth bias**: it sets ZBias once, to 0, and never uses the Xbox's polygon offset (no unmapped
  render-state methods logged).
- **A W-buffer**: ZEnable is only ever 1.
- **A more precise depth buffer on the Xbox**: the game asks for 24-bit fixed (Xbox format 0x2E, LIN_D24S8), the same
  precision ReJet uses.
- **ReJet's vertex-program depth**: both layers are fixed-function draws (`REJET_HIDEPATH=vs` leaves the shimmer;
  `REJET_XDKDEPTH=0` makes it look worse).
- **Mip levels and filtering**: textures have their full mip chains; the shimmer is depth, not texture aliasing.

## Is it the original's?

Very likely: the surfaces tie in the game's own data, on the Xbox's own depth format. Not proven: the Xbox's
rasteriser rounds differently from a PC's, so how visible it was on a real Xbox is unknown. Other projects report
"z-fighting at a distance" in JSRF too (a lead only: our own analysis is what counts).

## Tried

1. **A floating-point depth buffer** (more precision far away, reversed depth): not possible on Windows' Direct3D 9
   with what the game needs. On the user's PC (NVIDIA), D24FS8 (float with stencil) isn't offered; D32F_LOCKABLE is,
   but has no stencil (the game's shadows need it) and no anti-aliasing. Checked with a small CheckDeviceFormat
   program, 2026-12-16.
2. **Steady wall details** (branch `wip/steady-wall-details`, decalkit.c with 45 test checks): learn each pass's
   triangles in world space (over a few seconds, about 2 ms a frame), pair passes whose triangles lie on each other
   (either winding, within 0.5 units, overlapping), and pull the one on top forward with D3DRS_DEPTHBIAS (4 depth
   steps) and SLOPESCALEDEPTHBIAS (-1) per layer. On top = the nearer to the camera when offset, the later drawn when
   exactly on the plane. Lessons on the way:
   - the same model is drawn several times a frame in different places, so a pass's key must include its world matrix;
   - "later wins" alone made a sign in front of its wall shimmer (the wall got pulled into it);
   - learning everything at once stalled entering an area by a quarter of a second.
   **Result (user, Chuo Street, 2026-12-17): the window still shimmers.** Not yet known why: the pair may not be
   found (check a capture's `steady wall details: layer` lines against the probe's pairs at the window), or the bias
   may not take effect (check that D3D9's DEPTHBIAS is honoured on this driver; try a much larger bias to see whether
   anything changes at all).

## Next steps, as planned then (no longer needed)

1. On the wip branch, at the window: an F11 capture with the setting on. Does the window's pass have a layer? If not,
   why isn't it paired (its partner may be outside the 8-partner limit, or not FF/XYZ)?
2. Force a large bias (e.g. 100 steps) on every paired pass: if the window still flickers, the bias isn't applied (or
   not on this path); if it stops, the bias was too small.
3. Alternatives: draw paired passes with ZFUNC LESSEQUAL on a depth pre-pass, or write the depth of decal passes
   unchanged and test them with EQUAL plus the bias; on the Deck (DXVK), D24FS8 may be offered.

4. **For alpha 13, one last try** (the user, 2026-12-30: being close to a wall mostly cures it). That fits the cause: depth
   steps grow with the square of the distance. Try, in this order:
   - **a further near plane**: the steps shrink in proportion to how far out it is. It could settle the surfaces a fraction
     of a unit apart, but not the ones exactly on the wall's plane, and it mustn't cut into what's close to the camera;
   - **an "Insane" draw distance** that draws every scenery group. Original, Nearby and Far shimmer alike, so it isn't
     expected to change this, but it's cheap to try and may help pop-in;
   - steps 1 and 2 above, for the surfaces exactly on the plane.

## The probe in bug captures

`draws.txt` ends with "same-depth pairs": every 4 game pixels, each fixed-function 3D draw covering the point is
noted with its depth; pairs of draws within 1e-6 of each other are listed with how many points, how often the later
one is behind (loses), and the depth differences, then, for pairs with 4 or more points, the two triangles (model
space, with vertex numbers) at one such point. Two draws with mixed winners and differences of a step or two are
fighting.
