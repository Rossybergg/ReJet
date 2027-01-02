# Tests and the release gate

## Every push: the quick check

```
python tools/quick_check.py
```

It takes about 15 seconds and needs nothing from the game: every public file is our own (no disc image, Xbox program, save or unknown kind of file), the loader builds, the unit tests pass and the discs' address table is current. It runs in two places:

- **On your PC before each push**, once switched on for the clone with `git config core.hooksPath tools/hooks`. It also looks at every file in the commits being pushed, since one deleted again later would still be public in the history, and builds in `build/check`, so a game being played from `build/loader` isn't in its way.
- **On GitHub** for every push and pull request (`.github/workflows/build.yml`), from a clean copy of what is public. That catches a file left out of a commit. Nothing of the game goes there and nothing built is uploaded, so GitHub can never play the game: the gate below does that.

A new kind of file fails until it is added to `KINDS` on purpose. The check can't tell whose picture a PNG is, so look at new images yourself.

## Before a release: the gate

Before any build goes to testers, run:

```
python tools/release_check.py
```

`tools/make_release.py` runs it too, and won't package a build that fails it. The gate takes about five minutes and opens a game window for four of them.

## What it checks

1. **Unit tests** (`rejet_tests.exe`, built with the loader from the files here). Each one guards against a bug we've actually had, or one that would be expensive to miss:

| Group | Guards against |
|---|---|
| texture conversion | scrambled textures (the per-axis unswizzle tables must equal the Xbox swizzle, for every shape); dark seams around 2D art (colour bleed into transparent texels); DXT1 transparency detection; HD texture names changing (`sample_hash` pinned to release 0.2.1's values); missed texture updates (the change check sees a one-word change; between whole checks, a glance sees art replaced and none waits over eight frames) |
| pixel shader constants | invisible graffiti: `SetPixelShader` loads the definition's own constants and `SetPixelShaderConstant` overwrites only mapped stages, as on the Xbox |
| widescreen | the projection widened twice (compounding); culling planes not widened (pop-in at the edges); 2D and other matrices touched; front-end screens widened instead of stretched (issue 3: the Garage's Graffiti and System pages) while gameplay cameras stay widened |
| disc images | setup failing on trimmed or full disc images (synthetic images at each partition offset, nested directories); non-images half-read |
| settings | hand-edited or old `rejet.ini` values out of range; settings not loading back as saved; the first start's recommended settings for each kind of machine (4K at 150%, ultrawide, 4:3, a Steam Deck docked or not, a language the game lacks), and players' saved settings never replaced |
| platform | the Steam Deck rule: Wine plus Steam's marker or the Deck's screen, never Windows |
| CRI ADX lock | the Steam Deck freezes (issue 2): the lock nests, "unlock all" frees it for others, any thread's unlock counts, it's released while its holder waits, and two threads are never inside at once. The Windows freeze (issue 4): ReJet's lock is the default everywhere, `AudioLock=0` in rejet.ini or `REJET_ADXLOCK=0` goes back, and the environment wins over the ini |
| HUD (Velocity) | trick names drawn as garbage (only ASCII and full-width letters convert; anything else is left to the game); boost arrows assuming 30 cans (caps run 20 to 35); the damage trail draining below the health or trailing a heal; speed segments past full; the score without thousands grouped; area names from other files than a stage's; objective lines keeping their markup, losing accents or showing Japanese as garbage; mission numbers from other files |
| scripted input | the release gate's route dropped whole for being too long (it held 128 presses and 4,096 characters; the route is about 820 and 9,300), and a too-long script ignored without a word |
| texture-stage state | Xbox texture-stage values mapped wrongly for Direct3D 9; texture transforms off for fixed-function draws (the graffiti stamp preview stuck on the first stamp) |
| boost targets | The clear boost taking other 128x128 render targets for the boost's (the graffiti editor's canvas below size L went invisible) |
| font metrics | HUD words scaled by GDI's capital height, which is wrong (half the em for every face: BOOST READY overflowed its plate) |
| debug menu | the unlock sequence missed or taken by accident; a mission number turned into the wrong file; saving allowed after a debug tool was used, or a save read refused; an area jump started outside play |
| REJET_* switches | a debugging switch read wrongly: unset taken for set, a value too long for its buffer taken as set, `=0` taken as on, a number's fallback used when it is set |
| the game's menu pictures | a damaged or unexpected packed file read past its end; the tile's plate drawn as part of the picture; a hole in a picture filled in |
| vertex programs | Garage icons losing their picture or tile (issue 3): programs with the XDK screen-space ending hand their depth to the GPU undivided, so it is rounded once |

   Then **the other discs' address table** (`gen_disc_maps.py --check`, no disc needed): it fails if the loader uses a game address the generated table lacks. That disc would get our PAL address instead: photo mode, added after the table was made, refused to start on the US disc (2026-12-22). Regenerate the table with the discs (`python tools/loader/gen_disc_maps.py`).

2. **A scripted run** of about three minutes: the logos, the title, a new game, then the debug menu's area jump to Dogenzaka Hill (`REJET_JUMP=110`) and skating there, a busy area where pop-in and frame time show. It uses fixed settings: 1080p 16:9 in a window, otherwise a PC's recommended settings (the ReJet HUD, 4x anti-aliasing, 16x texture filtering, Nearby draw distance) and an empty hard disk of its own (`tests/local/gate_appdata`, emptied every run), so it never sees or changes the player's saves; saving is blocked from the jump on. Frames are measured from 30 s, once the area has loaded. It fails on:
   - a crash, a fatal fault or a hang;
   - the scripted presses not reaching the game (until 2026-12-14 the route was longer than `REJET_INPUT` could hold, so the gate only ever saw the title's attract demo);
   - not reaching Dogenzaka Hill and 3D gameplay;
   - a D3D function or render state ReJet ignores that isn't listed in `baseline_unimplemented.txt` (a new code path reached it: look at it before adding it to the list);
   - performance worse than this machine's baseline: CPU time per frame (median and worst 1%), and stutters a minute;
   - under 85% of frames finished by the graphics card within 3 ms of when they're due (`logs/gpu_*.csv`): a steady 60 fps stuttered because they finished at uneven times (2026-12-29);
   - the music getting stuck (it froze a Steam Deck, 2026-12-23). A second run of 45 s, with its own game window, then stops and starts a sound at the worst moments (`REJET_ADXSTRESS=1`): it fails on any broken music buffer or stuck lock;
   - a stale Decomp Buddy listing (`.decompbuddy.json`): a supported disc it doesn't name, or an achievement count other than the run's ("achievements: N of M unlocked"). It said PAL only and 66 achievements after 0.10.0 (2026-12-22). Its headline features are a manual check (docs/TESTING.md).
3. **First-run setup**, as a new player gets it: a fresh folder with only `ReJet.exe` and `rejet.dll`, the disc image (the `.iso` in the repository root, or `--iso`) fed to the setup screen. It fails unless setup extracts the game, saves the folder in the settings and the game then boots. A release can play fine on this machine and still ship a broken setup, so this runs whenever the setup path (`setup.c`, `iso.c`, `settings.c`, `loader.c`) changed since the last release tag, or with `--setup`; it extracts the whole disc (about 2.5 GB, a few minutes) into a temporary folder that is deleted afterwards.

5. **The functional runs** (`tools/release_runs.py`, 2026-12-29): two at a time, about 5 minutes, each in a folder and hard disk of its own under `tests/local/runs`. `--skip-runs` leaves them out, and then no badges are written. One alone: `python tools/release_runs.py save` (or `us`, `memory`).
   - **The US disc** (`orig/us/game`): it boots, starts a new game and skates in Shibuya Terminal, with no crash and nothing newly unimplemented.
   - **A save, written and loaded again:** loads a real save, talks to Roboy in the Garage (the only way to save), saves over it, starts again and loads that. The story progress must be the same. The route is the user's own presses. It needs a save in `tests/local/gate_save/49470018` whose Game File 3 loads into the Garage; it stays private, like all game data.
   - **Memory:** three areas over and over; after the first lap a visit may add at most 5 MB. ReJet 0.10.1 ran out of memory in a long session.
   - Tried on a build broken on purpose: one that never freed graphics memory added 19 MB a visit, and one that wrote a damaged save couldn't load it. Both failed.

## The performance baseline

Performance only compares fairly on the same PC, so the baseline lives in `tests/local/perf_baseline.json`, which is git-ignored. Make one, or a new one after a change that is meant to cost time, with:

```
python tools/release_check.py --update-baseline
```

Run-to-run noise on one machine is large. On the development PC, the median CPU time per frame swings between about 3.8 and 4.9 ms on the Balanced power plan. So the gate allows 25% on the median and 30% on the worst 1%: it catches real regressions (3 ms more work per frame failed it), not small ones. For a precise comparison, record sessions with `REJET_PERFLOG=1` and compare them with `tools/perf_report.py` (docs/TESTING.md).

## The README badges

The badges at the top of the README come from [shields.io](https://shields.io). Release, downloads, open issues, last commit and licence are read live from GitHub. The gate can't run on GitHub (it needs the game), so two badges are files in this repository, which shields.io reads from `main`:

- `docs/badges/tests.json`: "unit tests: N passing", the checks counted by `rejet_tests.exe`;
- `docs/badges/release-check.json`: "release check: passed for X.Y.Z".

The release check rewrites both when a release version (no `-dev`) passes. They change only with a release, so they're committed with it and reach `main` in the release merge. When a new alpha branch starts, point the README's "last commit" badge at it (`feat%2Falpha8`, and so on).

## Adding a test

- Only add a test that would catch a real regression. Pin the bug it guards against in a comment, with the date.
- Use synthetic inputs. Nothing derived from the game goes in the repository: no textures, shaders or data from the disc.
- Test the pure parts. If the code to test is mixed with Direct3D or Windows UI code, move the pure part into its own file first (as `texconv.c`, `widescreen.c` and `iso.c` were).
- Make sure the test fails without the fix: reintroduce the bug and run it once.
