# Subsystem map

How the game is put together, mapped while bringing it up (2026-10-27) and corrected since where play-testing settled an open question. Addresses are VAs in `orig/Default.xbe` (PAL, SHA-1 in `config/xbe.sha1`). Decompiles come from `python tools/ghidra/export.py --decompile <list>` (output in `build/`, not committed).

## Layers

Game code (0x11000–0x13B010) never calls Direct3D and calls DirectSound only twice. It talks to an **engine layer** (0x14C25A–0x17CA26) made of COM-style C++ objects: interface GUIDs (for example 0x1E7080), slot 0 QueryInterface, slot 2 Release, constructors that set a vtable and zero their globals. The design, with "Gamepad %ld" device names, DirectInput-style joystick state and a renderer interface with 121 methods, looks like a PC (DirectX 8) engine ported to the Xbox, as Whacked!'s was.

| Global | What |
|---|---|
| `0x25860C` | the game's renderer interface pointer (vtable 0x1E6BA0) |
| `0x26B998` | the engine's own pointer to the same renderer (set in Initialize) |
| `0x25861C` | game-side graphics manager object (0x59C bytes, built in 0x121E0) |

## Renderer (vtable 0x1E6BA0, 121 slots, object 0xE4 bytes)

- Factory `0x14DA70` (malloc 0xE4, constructor `0x14D870`, then QueryInterface with GUID 0x1E7080). Constructor defaults: +0x40 near 0.5, +0x44 far 500.0, +0x48 FOV 0x4000, +0x60 aspect factor 1.0.
- Known slots (index: address):

  | Slot | Address | Role |
  |---|---|---|
  | 6 | 0x155DE0 | Initialize(desc): copies the display descriptor to +0xA8, picks the mode (0x157400) and depth format (0x157490), creates the device (0x157510), sets the default viewport (0x154C40) |
  | 10 | 0x155AB0 | Reset with a new resolution/format (calls 0x157510 with create = 0 → `D3DDevice_Reset`) |
  | 25 | 0x14DAF0 | Clear |
  | 26 / 27 | 0x154D00 / 0x154E80 | GetTransform / SetTransform; the projection (state 1) is cached at 0x26B7B8 (16 floats) |
  | 30 | 0x154890 | SetViewport(rect or full target) → `D3DDevice_SetViewport(0x26B790)`, then slot 31 with the current FOV/near/far |
  | 31 | 0x154A40 | **SetProjection(fov, near, far)**, see below |
  | 42 | 0x14DDF0 | SetRenderTarget |
  | 46 | 0x14DB40 | **Present**: FPS counter (0x155690), then `D3DDevice_Swap(0)` |
  | 47–53 | 0x14DC90–0x14DDC0 | SetVertexShader / DrawVerticesUP / DrawIndexedVerticesUP wrappers |
  | 62 | 0x150F50 | render-state block (every `SetRenderState_*` the engine uses) |
  | 81 | 0x150870 | SetTexture |
  | 119 / 120 | 0x14DBC0 / 0x14DB80 | Present variants (back-buffer readback, `Swap(4)`) |

- Other engine graphics functions: CreateTexture/VolumeTexture `0x1501B0`, vertex/index buffers `0x14DF60`, CreateVertexShader `0x14ECD0`, CreatePixelShader `0x154260`/`0x1542F0`, vertex-shader constant upload `0x14E610` (matrix sets by code: 1–7 = matrices from renderer slot 26 (+0x68), 0x100 = 5 constants from 0x26B608, 0x1000–0x6000 = single matrix rows), lights `0x1504D0`–`0x1506B0`, gamma `0x152BF0`/`0x152C30`.
- Draw entry points: `DrawVertices` 12 wrappers at 0x1565E0..., `DrawIndexedVertices` 4 at 0x156950–0x156A40 (each also calls `SetIndices`), stream source 0x156580.

## Graphics resources: made and freed

- The game makes textures, buffers and surfaces through D3D (`D3DDevice_Create*`), and lets them go with D3DResource_Release (0x193450): at the last one the original gives a surface's hold on its texture back, then frees at once, or later if the device still has the resource set (0x1932F0; the internal count is bits 0x780000 of Common).
- ReJet gives each resource's data its own `VirtualAlloc`. At the last Release it is queued, and freed on the render thread 120 frames later, 32 a frame, unless it is still set (`free_finished`, d3d.c), with its host texture (`tex_forget`) and render target (`rt_forget`). Only headers ReJet made are freed: each is followed by its own address, so one the game copied is never taken for one.
- An area change makes and lets go of about 1,700 resources (20 MB). The `memory:` lines in the log (docs/TESTING.md, "Logs") follow them; `tools/memory_tour.py` checks that they don't pile up.

## Video mode

- The game fills the display descriptor in **`0x5FA70`** (renderer setup, also loads `D:\Media\Font\TNRoman.bin`). Fields (dwords): [0] size 0x38, [1] parameter (window/handle), **[2] width 640, [3] height 480, [4] 16 bpp**, [5] 2 back buffers, [6] multisample 0 → `D3DMULTISAMPLE_NONE` (0x11), [7] 1, [8] 1, **[9] vsync 1**, [10] 500, [11] 0x1000, [12] from 0x14D5B0.
- `0x157400` matches the descriptor against `D3D_EnumAdapterModes`: for 16 bpp it picks format 0x11 (R5G6B5) or 0x1C; for 32 bpp 0x1E (X8R8G8B8). **JSRF renders a 640x480 16-bit back buffer.** Upscaling to a 32-bit host back buffer should help banding.
- `0x157510` builds the Xbox `D3DPRESENT_PARAMETERS` and calls `Direct3D_CreateDevice` (or `D3DDevice_Reset`). PresentationInterval = 1 when [9] is set, else immediate. Flags come from three XAPI queries (see "Console settings" below: `0x147DB8` XGetVideoStandard, `0x147DE1` XGetVideoFlags, `0x147DB0` XGetAVPack): interlaced/progressive for 640x480, and widescreen + progressive at 1280x720 or widescreen + interlaced at 1920x1080 if the dashboard allows them. Refresh is 60 Hz on PAL only with the PAL60 flag (0x40). The game asks for 640x480 only, so the HD branches look like unused engine code.

## Projection and viewport (for widescreen)

- Viewport globals: 0x26B790 x, 0x26B794 y, **0x26B798 width, 0x26B79C height**, 0x26B7A0/0x26B7A4 min/max Z.
- `0x154A40` (slot 31) SetProjection(this, fov, near, far):
  - fov is a **Sega-style angle** (0x10000 = 360°; the default 0x4000 = 90°); `0x14D120` turns it into a scale (+0x54, cot or tan of half the angle);
  - +0x58 = far / (far - near), +0x5C = 1 / far;
  - +0x50 = (viewport width / 2) / scale: the focal length in pixels, from the **width**;
  - screen-space globals at 0x26B7A8–0x26B7B4 (focal length, centre x, -aspect × focal, centre y) for the engine's own transforms;
  - then `0x1544F0` and the matrix builder `0x154920`.
- `0x154920` builds the projection at 0x234F58 and calls `SetTransform(PROJECTION)`. m11 (0x234F6C) = width / (height × aspect factor +0x60). m00 isn't written here (probably by `0x1544F0`, which slot 31 calls just before; to confirm). m22 = +0x58 × +0x54, m23 = +0x54, m32 = +0x4C - m22 × near.
- **Consequence:** the horizontal field of view is fixed and the vertical one follows the viewport shape, so a wider viewport gives **Vert-** (less visible above and below). Hor+ widescreen = hook slot 31 (or the scale +0x54) so the vertical view stays at its 4:3 value and the horizontal one widens. **As built:** ReJet divides the perspective projection's x scale when the game sets it (`D3DDevice_SetTransform`), and hooks slot 31 to widen the engine's view-frustum culling planes to match, so nothing pops in at the old edges (`loader/core/widescreen.c`, d3d.c).

## Frame loop and timing

- `0x123B0` is the game's per-frame function (update and draw, chosen by mode flags at +0x40..+0x4C). It reads `QueryPerformanceCounter` at start and end only to feed a profiler (`0x6F160`, totals at +0x87B8/+0x87C0). The other game QPC users (`0x25820`, `0x25910`, `0x262E0`) time async file loads (timeout 15,000,000 counts, 20 ms on the Xbox 733 MHz clock).
- `KeTickCount` is read only by XAPI (0x1481FD, GetTickCount).
- The renderer's FPS counter (`0x155690`) averages over 120 frames (+0x4 frames per second, +0x8 a second rate).
- **No game-side delta timer.** Logic advances one step per presented frame (vsync, interval ONE); confirmed in play, so a higher frame rate means interpolating frames ([HIGH_FRAME_RATE.md](HIGH_FRAME_RATE.md)). At 50 Hz the game would run at 5/6 speed, so ReJet always reports PAL60 and runs at 60.
- The XAPI `QueryPerformanceCounter` at 0x145FF0 must still be HLE'd on a 733.33 MHz clock (ReWhacked lesson): the file-load timeouts and profiler depend on it.
- **ADX vblank thread:** `0x13BC70` / `0x13BCE0` loop on `D3DDevice_BlockUntilVerticalBlank`, count vblanks (0x26586C), run the ADX server (`0x142900`) and a callback (0x265878). The thread is started by `0x13BDE0` with raised priority. The loader's vblank must tick steadily, or music and streams will stutter.
- **CRI ADX's lock (replaced by ReJet's, `loader/core/audio/adx_lock.c`).** The library has no real mutex. Lock (`0x13BB50`): if the count (`0x265860`) is 0, save the caller's priority (`0x2839B8`), raise the caller to 15 and resume a priority-2 spinner thread (`0x13BC30`, handle `0x2839A0`); then count++. Unlock (`0x13BB90`): count--; at 0, suspend the spinner and set the *calling* thread back to the saved priority. "Unlock all" (`0x144260`) loops "while my priority is 15, unlock" and returns how many; `0x144280` takes it back that many times. It relies on one CPU with strict priorities: nobody else runs while the holder is at 15.
  - **How it breaks:** if a second thread gets in while it's held (Linux ignores Windows priorities; Windows itself briefly boosts threads starved for a few seconds), the count and the saved priority mix up: a thread is left at 15 with nothing to unlock and loops in `0x144260` for ever. The picture stops, the music keeps playing, the ReJet menu won't open.
  - **How to recognise it in a log:** a `freeze: no frame for 5 s` dump with the game thread at `prio 15` and its backtrace starting `0014426A` (inside `0x144260`), and a `prio 2` thread at `eip 0013BC4x` (the spinner, running). Issue 2 (Steam Deck, 2026-12-06) and issue 4 (Windows, 2026-12-10) both looked exactly like this.
  - **ReJet's lock:** a real lock with the original's count (holder nests; an unlock from any thread counts), released around every Xbox thread wait and taken back after (`adx_wait_begin` / `adx_wait_end`, called from the kernel waits, `RtlEnterCriticalSection`, suspending itself and the vblank wait), and the spinner never runs. Under Wine since 0.6.0, on Windows too since 0.6.2. The log says `hle: CRI ADX lock replaced by a real lock` (or `keeps its original lock`), and a freeze dump adds `adx: lock held by thread ..., count ...`.
  - **Three more places rely on the same rule**, and froze a Steam Deck twice (2026-12-23): a nested lock (`0x13CF20` / `0x13CF40`) that skips the real one when its own count isn't 0, a buffer lock (`0x143FA0` / `0x143FC0`) that only counts, and the vblank turn (`0x1429C0`), guarded by a flag. All are ReJet's lock now, and the turn holds it from start to end.
  - **The game's own calls** need it too: "stop" (`0x13B150`) empties a stream's buffers before it takes any lock. If the vblank thread is holding a piece of that buffer, giving it back finds the positions reset, and the library stops for ever in `0x1403C0` (a jump to itself). Stop, pause (`0x13B530`), destroy (`0x13B630`), create (`0x13B730`) and start (`0x13B960`) now hold the lock from start to end; the game's other 14 entry points only read or set single values, or run before the threads start. A `Sleep(0)` outside the turn lets go of the lock, because stop waits that way for a file read that ends in the turn (`0x141010`).
  - **If it fails anyway**, the game goes on without the music: `0x1403C0` logs `adx: BUFFER INCONSISTENT` and returns; a lock not free after 5 s logs `adx: LOCK FAILED`, lets everyone through and tells the player to save and restart; and a music buffer with nothing new in it for a second goes quiet instead of looping.
  - **Nothing else in the game was found to rely on it** (checked 2026-12-23): the logs show five threads, the game's and CRI ADX's four; the vblank callback (`0x160470`) only adds 1 to a counter; the remaining thread-priority code is an engine thread class that is never started.
  - **Way back:** `[Audio] AudioLock=0` in `rejet.ini` (read only, for players) or `REJET_ADXLOCK=0` (wins over the ini). Test: `CRI ADX lock` in `tests/test_adx_lock.c`. The 0.6.2 change is the single commit "fix(audio): use ReJet's CRI ADX lock on Windows too", so `git revert` undoes it.
- `D3DDevice_SetVerticalBlankCallback` is called through `0x160480` (from the game manager constructor `0x121E0`, which clears it).

## Input (engine)

- Manager vtable 0x1E7E40 (constructor around 0x167620). Slot 7 `0x1672D0` Initialize: `XInitDevices` once, then 4 pad objects (0x480 bytes each, constructor `0x168840`). Device changes: `0x167470` (`XGetDeviceChanges` / `XGetDevices`).
- Pad vtable 0x1E94C8: slot 25 `0x167C50` **Poll**. It sends rumble with `XInputSetState` when the requested state (+0x47C) changes, calls `XInputPoll` + `XInputGetState`, and writes a DirectInput-style state:
  - sticks at +0x2D4 (lx), +0x2D8 (-ly), +0x2EC (rx), +0x2F0 (-ry), as signed 16-bit values;
  - 8 analog buttons as bytes at +0x304..+0x30B, rescaled from the 30–255 range to 0–255;
  - 4 digital buttons at +0x30C..+0x30F (0x80 when pressed): Start, Back, L3 and R3 (XInput bits 0x10–0x80);
  - the D-pad as a POV angle at +0x2F4 in hundredths of a degree (0 = up, 9000 = right, 18000 = down, 27000 = left, diagonals included, -1 = centred);
  - per-axis dead zones and ranges from 8 tables at +0x374.., previous state copied to +0x324.
- **Rumble (2026-12-15):** the game asks for it through `0x677F0` (manager at 0x2587CC), which does nothing unless its Vibration option (`0x1F5C50+0x2980` = `0x1F85D0`, default on) is set, then `0x679E0` sets the pad's property `0x1E7514` (strengths 0–10000) and Poll sends it. Callers: the hit reaction (`0x93890` → `0xA2510`) and the Options toggle (`0x775C0`/`0x777F0`) only. ReJet scales it in `hle_XInputSetState` (Controls > Rumble).
- **Which button does what (`input/bindkit.c`, 0.12):** the player's layout is applied where `xpp.c` fills the Xbox pad, so the game sees its own buttons and its menus follow. `[Buttons]` and `[Keys]` in rejet.ini. Two actions never share a button: one given to another is taken from the first, which then has none (0) until it's given another. ReJet's menu, photo mode and the start-up skips read the controller itself, so they never move. LB and RB (White and Black) aren't among the game's listed controls; they still reach it unless given something else to do.
- **The host's side (`input/pads.c`, 0.12):** one place reads controllers for the game, the menu, photo mode, setup and the skips. XInput pads as before; the rest through SDL 3 (`SDL3.dll`, loaded by hand, optional), read every 3 ms on ReJet's own thread. SDL names XInput's pads `XInput#<slot>`, which is how they are left out. Not under Proton, where Wine presents every pad as XInput. A controller keeps its player until it is unplugged (`padmap.c`). Off: `[Input] OtherControllers=0`.
- **The game's button pictures (`ui/btnart.c`, `ui/btnkit.c`, 0.12):** all found so far are parts of one 512x512 DXT texture, content name `ECD6A33B0D0BACCC` on both discs: a big A and B at (4,461) (the A is mapped on the dialogue box's turning disc), a small A B X Y at (3,312), L and R at (203,240) and (242,240). `tex.c` asks `btnart_want()` for it at each use; for any look but the Xbox's it uploads a copy twice the size with those tiles redrawn, kept for the next area load, and uploads again when the controller in use changes. Where the game draws the small ones and L and R hasn't been seen yet.
- Open `0x1677A0`: `XInputOpen(gamepad, port)`, capabilities, names the device ("Gamepad %ld", "Microsoft Xbox Standard game pad", wheel, arcade stick, ...).
- Game code calls `XGetDevices` directly (9 sites) to check what is plugged in, and `XMountMUA`/`XUnmountMU` for memory units (0x136FF0, 0x137020).

## Sound

- Engine sound object: `0x168F80` creates DirectSound (`DirectSoundCreate`, then downloads the effects image through 0x19EF7C and 0x19EF81), `0x169050` per-frame work (each voice's update, `CommitDeferredSettings`, `DirectSoundDoWork`), 3D voice parameters `0x16DF00` / `0x171BA0` (position, cones, distances, I3DL2), buffers `0x16D2A0` / `0x171820`, effect data `0x16C6E0` / `0x170CC0` / `0x172078`.
- CRI ADX drives its own DirectSound buffers (`0x141E50` creates, `0x1421D0` / `0x1424B0` lock and fill, `0x142280` reads the play position); decoding is ADX code in `.text`, so the loader only needs DSOUND. Its buffers are created with a size (65536 bytes, from 0x141F09), the engine's effects with none (0x16D92E, then SetBufferData): that is how the mixer holds effects, but not music, while the ReJet menu or photo mode is open.
- **Your own music (`audio/radio.c`, `audio/songkit.c`, 0.12):** the game's song keeps running unheard and the player's is mixed at its volume, so fades, the DJ's ducking and stops work as they always did. `adx_lock.c` sees each ADX file created and started, which tells the mixer which buffer is music and which file it plays; only songs are replaced, not voices or jingles (`songkit_replaced`). A thread decodes two seconds ahead: WAV by ReJet, the rest by Media Foundation, loaded when first needed. A file that won't play is skipped; with none left the game's music is back.
  - **Loudness:** ten stretches of each song are measured before it starts, and it is brought to the game's own level (about -11 dB, measured over its songs), never pushed far past full scale (`songkit_gain`).
  - **Now playing:** the game's sets are one file with several songs, so their names come from start times (`songkit_playing`). The pop-up waits for the gameplay HUD to have parts showing, so it stays off cutscenes and loading screens.
- **The menu's volumes** (2027-01-02): a CRI ADX player's buffer is music if its file is in `Z_ADX\BGM`, an effect in `Env`, else speech (`songkit_kind`); the engine's own buffers are effects. Skaters' voices (`Sounds\SE\pv_*.dat`) and passers-by (`se_pple.dat`) have banks of their own, and the first 256 bytes of a sound are enough to tell which bank it came from, should they ever need telling apart (compared file to file, not tried on sounds as they play).
- **3D sound** (2026-12-16): the engine's voice update (wrapper 0x16E000..0x16E4A0) hands DirectSound each 3D voice's position, distances and mode, deferred (apply 1), then commits once a frame (0x169091); the listener follows the camera. Its structures: the listener's 0x40 bytes (position +4, velocity +0x10, front +0x1C, top +0x28, distance factor +0x34, rolloff +0x38, Doppler +0x3C), a buffer's 0x4C (position +4, velocity +0x10, cone angles +0x1C, cone orientation +0x24, cone outside volume +0x30, min distance +0x34, max +0x38, mode +0x3C, distance factor +0x40, rolloff +0x44, Doppler +0x48). Seen in Chuo Street and Dogenzaka Hill: listener rolloff 0.2, buffers min 5 to 100 and max 80 to 1000 (or none). ReJet works out a distance gain and a left/right pan at each commit, as the Xbox's DirectSound library does (read from it, 2026-12-16: the distance attenuation at 0x1A1D4B is -2000 mB * log10(v), none while v < 1, v = rolloff * d / min short of max and 1 + rolloff * (max / min - 1) from it on, rolloff = the listener's (+0x38) times the buffer's (+0x44); its right vector is top x front, 0x1A1ADF, and a source on that side has a positive azimuth, 0x1A1C00; head-relative and disabled modes use the position as it is, 0x1A1BAF) (`audio/s3dkit.c`, tested), only for buffers created with DSBCAPS_CTRL3D (flags 00040110; the plain ones are 00040000), as the Xbox does. Cones and Doppler are not modelled. Before this every 3D sound played at full volume everywhere: the electric hum after Chuo Street's tank cutscene was heard all over the area (user, 2026-12-16). `REJET_NO3D=1` turns it off.
- **The menus' sounds** (2026-12-30) are in `Media\Sounds\SE\se_sys.dat`, counted from 0: 3 moves, 8 changes (left and right), 0 chooses, 2 goes back (and picks on the map). Found by matching what each button played on the title, file and map screens. The engine makes each buffer 11 ADPCM blocks longer than the wave. ReJet's menu plays the same ones from the player's own copy (`ui/uisound.c`), as loud as the game does while the rest is dimmed.
- **The echo of a place** (2027-01-02): as an area starts the game sends DirectSound its I3DL2 listener settings (`SetI3DL2Listener`, 0x16E705; twelve values, `ReverbEnv` in `audio/reverbkit.h`). Seen: the bottom of the sewers has an echo (room -1000, high notes -1000, decay 2.81 s with a ratio of 0.14, reflections 429 after 0.014 s, reverb 648 after another 0.021 s, diffusion 80, density 60), 99th Street none (room -10000); the other areas are not checked. Which sounds get it is the Xbox library's default, as the game never calls `SetMixBins` or `SetI3DL2Source` in those runs: a 3D buffer goes to outputs 6 to 10 (0x1BA8A4, chosen at 0x19F2F5), 10 being the echo, as loud as its distance leaves it (0x1A372D); a plain buffer goes to left and right only (0x1BA8CC), so music, voices and menu sounds have none. ReJet makes the echo itself (`audio/reverbkit.c`, tested: the levels, the delay and the time it takes to die away are the game's) rather than running the DSP effects image the game downloads at start-up, so its exact character differs from the console's. `REJET_NOREVERB=1` turns it off.

## Console settings, language and 50/60 Hz

XAPI wrappers around `ExQueryNonVolatileSetting`, named from their setting IDs:

| Address | Function | Setting |
|---|---|---|
| 0x147D8B | XGetLanguage | 7 |
| 0x147DE1 | XGetVideoFlags | 8 (bits >> 16 & 0x5F: widescreen 0x01, 720p 0x02, 1080i 0x04, 480p 0x08, PAL60 0x40) |
| 0x147E2D | XGetAudioFlags | 9 (used by the sound object) |
| 0x147DB8 | XGetVideoStandard | 0x103 (AV region >> 8: 1 NTSC-M, 2 NTSC-J, 3 PAL) |
| 0x147DB0 | XGetAVPack | `HalBootSMCVideoMode` (kernel data export; 1 = HDTV) |

- **Language:** the static initialiser `0x18B950` sets the game language at **0x258818** from the table at 0x1CD6E0, indexed by XGetLanguage. Game index: 0 Japanese, 1 English (also used for "not set"), 2 French, 3 German, 4 Spanish, 5 Italian, matching the `Jpn/Eng/Frn/Ger/Spa/Ita` file suffixes (for example `0x28010` picks `A:\Media\Ending\tex_<lang>.dat`). About 90 game functions read 0x258818. **A language option only needs the loader to answer setting 7.** ReJet's Game > Language does this (hal.c).
- **50/60 Hz:** the same initialiser writes a display mode at 0x25881C (0 = 60 Hz/HDTV, 1 = PAL60, 2 = PAL 50 Hz), but nothing else reads it. Device creation (`0x157510`) decides the refresh: **50 Hz when the video standard is PAL and the PAL60 flag is off, otherwise 60 Hz.** So the loader picks the mode through what it reports for settings 8 and 0x103: ReJet reports PAL with PAL60, so the game runs at 60 Hz at the right speed, with ADX timing unaffected.

## Z: cache (copy-on-read and background install)

- Cache manager: constructor `0x25CE0` (vtable 0x1C5A28, object 0x1920 bytes, created by `0x26520` from `0x12AB0`). It creates `Z:\Media` and a `Z:` copy of each content folder: Player, Enemy, People, Event, Event\Event, Event\TalkEvent, Misc, StgObj, Disp, Disp\charicon, Disp\map, Garage, Mission, Stage, Mark\DEFAULT and Cache. Each `D:\` path gets its drive letter swapped for `Z`.
- **Copy-on-read file loader:** `0x262E0` opens a `D:` file.
  - It first looks for an unfinished `Z:` copy (`name~`); if one is found, it deletes it and its target.
  - Then it opens the `Z:` copy if it exists, else the `D:` original.
  - `A:` paths (Title, Progress, Mark, Ending) are read from `D:` and never cached.
  - Files are opened with `0x60000000` (overlapped + no buffering) and read asynchronously into a buffer rounded up to the disk sector size.
  - `0x25910` polls the read with a 20 ms timeout. When the file came from `D:`, it writes the data to `Z:\...~` and then renames it to the real name.
  - `0x25820`/`0x258A0` run timed jobs from the tables at 0x1F1D08/0x1F1D90.
- **Background install:** `0x25550` is a state machine over **9 cache slots** (`D:\Media\Cache\Cache%02d.tbl` read by `0x267C0`, `DmCache%02d.tbl` by `0x268D0`). Each slot has a bitmap of copied files and a marker, `Z:\Media\Cache\JSRF_CACHE_COMPLETE%02d.CMP` (`0x25380` / `0x25400`). `JSRF_CACHE_COMPLETE.CMP` (`0x25460`, from `0x7C8C0`) marks the whole cache. `0x12740` (from `0x6F4D0`) writes `Z:\Media\Cache\JSRF_FATAL.ERR` on a fatal error.
- **Loader requirements** (ReWhacked lessons applied):
  - open host files with full sharing;
  - support overlapped `NtReadFile`/`NtWriteFile` with events (ReWhacked passes them to the host; check that completion reaches the game's event and APC);
  - **drop `FILE_NO_INTERMEDIATE_BUFFERING`** on host opens, or match Windows's alignment rules: the game's buffers are aligned for the Xbox, not necessarily for the host disk;
  - rename and delete on `Z:` (`name~` → `name`).
  - Unlike Whacked!, there is no file-time check on the cache.

## Camera

- **Matrix library** (MMATRIX section, 40 functions, 4,123 game calls): a Sega-style matrix stack.
  - The current matrix pointer is at 0x26B4C4, and the sine/cosine table at 0x26B464 (indexed by Sega angle >> 4).
  - Stack set-up is at `0x1BC150` (depth 16, from `0x5FA70`).
  - **`0x1BBA30` is LookAt(eye, target, roll)**, applied to the current matrix. It has 30 callers.
- Game code never calls the renderer's SetTransform: matrices from the stack reach the GPU as vertex-shader constants (`0x14E610`).
- **Camera classes:** 6 classes with 16-slot vtables at 0x1CB800, 0x1CB840, 0x1CB888, 0x1CB948, 0x1CB9D0 and 0x1CBA90 (constructors 0x50930, 0x50BE0, 0x51010, 0x514E0, 0x51720, 0x51C40). Each has an apply method (slot 3 or 6: `0x50AF0`, `0x50E50`, `0x511F0`, `0x514F0`, `0x518F0`, `0x51D70`). It runs when the draw pass (code 0x13) reaches it and:
  - calls SetRenderTarget (renderer slot 42) for the camera's target (+0xA4);
  - calls SetViewport (slot 30) with the rect at +0x84;
  - **calls SetProjection (slot 31) with the camera's angle at +0x74**, near 1.0, far 5000.0;
  - calls LookAt with the camera's eye/target data (+0x7C);
  - then draws its scene (+0x44).
- **For enhancements:**
  - Per-camera viewports are how split screen works.
  - +0x74 is where Hor+ widescreen and FOV options can act per camera (or globally on slot 31).
  - Modern camera control means changing eye/target before the LookAt in these apply methods.
  - The gameplay camera is its own class (below), not one of these six.
- **The gameplay camera (2026-12-15):** vtable `0x1CED08`; slot 2 (`0xA3150`) finishes each frame: it runs the mode's post step, then copies the eye (+0x20C) and target (+0x218) to +0x44 / +0x5C, which the draw handler (`0xA3200`, look-at `0xA3B00`) and the steering use, and works out the view's heading (+0x228).
  - Mode at +0x208; handler tables: enter `0x21B034`, update `0x21B070`, post `0x21B0AC`. Mode 3 follows the skater (post `0xA69A0` → `0xA6400`); modes 13 and 14 are the standing look-around (`0xA5260`).
  - Mode 3 is a tether (`0xA3C00`): the desired eye is 33–38 units from the skater (owner +0xCA4) along the line to the eye it kept (+0x1E4), and the eye and target (+0x1F0) move 20% of the way each frame. It ignores the skater's facing (owner +0xCC0).
  - Walls: the segment from target to eye against the geometry it gathered (+0xBC), `0x18230` (thiscall on the area's collision 0x236588, mask 0x33B7), then `0x19480` for the nearest hit.
  - The skater's dead-zoned right stick: `[[camera+0x24]+0x24]` +0x8CC (across), +0x8C8 (up and down). LT's recentre holds steering to the old heading (+0x234, set flag +0x238) until the stick is let go (`0xA8230`).

## Photo mode (2026-12-22)

The game's frame (0x123B0) updates its world in a block of calls from 0x12442 to 0x124D9: managers, then the object tree's update walk (0x11070 at 0x1248E: each object's vtable slot 1, children at +0x28, siblings at +0x30, skipped when +4 is negative), then more managers. Then 0x11CE0 walks the tree again calling slot 2, which finishes each object for the frame (the camera's finish, 0xA3150, runs here, and objects flagged 0x80000000 are deleted); drawing is a third walk (0x110A0, filtered by flags). Photo mode (`photo.c`):

- **The freeze:** the call at 0x1248E is replaced by NOPs, and the player's slot 2 (vtable 0x1CE7E8, slot at 0x1CE7F0, 0x81470: its movement and collision) by a method that does nothing. The player's position (owner +0xCA4) is written in that step from its matrix (0x8F910, called through 0x90EE0); with only the update walk skipped the skater kept moving. Skipping the whole block of managers stopped the skater moving too, but the skater wasn't drawn, and after leaving they fell out of the level. Both are put back on leaving.
- **The second pass while frozen (2027-01-02):** the call at 0x12517 goes to photo.c's own walk, which steps the camera alone. Some 100 kinds of object give the collision manager (0x236588) a shape in their update (slot 1), when they were drawn the frame before, and read the list of what touched it in slot 2; the list's nodes last one frame. With no update, a thing first drawn as the free camera turns to it reads a list from long ago: the crash at 0xB0320 (vtable 0x1CEFA0). The picture is the same either way: compared every 8 frames with the walks taking turns. The game's second passes for its own pauses (0x11D80, 0x11E20, 0x11EC0, 0x11F60) are untouched.
- **The camera:** photo mode's free camera (`photokit.c`, tested) is set in mode 3's post step (camera.c); in other modes (grinds, wall rides) camera.c puts the camera in mode 3 for the finish's call and back straight after. Entering keeps the game's eye and target, leaving puts them back.
- **Skate trails** (vtable 0x1C4FC0: update slot 1 0x14840 moves a ring of points, slot 3 0x146F0 draws a strip per ring with 0x14340): with photo mode's camera their far end follows its aim point, so their draw slot (0x1C4FCC) holds a method that does nothing (`ret 4`).
- **HUD:** the game's HUD methods aren't drawn (hud.c), nor its talk boxes (the message window 0xF8A40, the bubble 0xFE6E0 and the node holding them, 0x46540, which are outside the HUD module), nor ReJet's; the photo is saved from the back buffer before ReJet draws anything over it (d3d.c), as a 24-bit PNG through WIC.
- **Options** (`photokit.c`, tested): the field of view scales the game's own projection (SetProjection's fov, a binary angle with 0x10000 a turn; the game asks for 0x4000, 90°), capped at 0x7800 (169°). Wide asks 1.3 times and Fisheye 1.6 times on top. Roll, the fisheye's bend, the filter and the vignette are one ps_2_b pass in photo.c: the back buffer copied to a render-target texture and drawn back through the shader (turned and enlarged just enough to keep the corners, bent, coloured, darkened round the edges), read with a 9-tap Catmull-Rom filter so enlarged parts stay sharp. It runs before the photo is saved and before ReJet's overlays.

## Cutscenes (2026-12-15)

- The game plays a **cutscene** (a story scene, or the fly-over that opens an area) as a task object: vtable `0x1C5668`, update `0x23C20` at slot 4 (`0x1C5678`), the cutscene's number at +0x8C. It moves the camera with captions and narration while the flow waits. Entering an area, the flow (state 18, `0x52CA0`) starts its fly-over this way.
- It ends at the end of its path, or early on A or Start pressed (`0x258788` & 5), **but only if the cutscene's seen bit is set**: the progress object `0x1F5C50+0x34CC` = `0x1F911C`, one bit per cutscene. A first viewing can't be skipped in the original.
- Either way the end is `0x1E890`: it sets the seen bit, fades, frees the task and lets the flow go on.
- The active controller's buttons: held at `0x258780`, pressed this frame `0x258788`, let go `0x25878C` (copies per port at `0x258680 + port*0x40`).
- ReJet's hold-to-skip (`cutscene.c`) wraps slot 4 and uses the game's own skip, setting the seen bit first.

## The title screen's Start (2026-12-29)

- The title takes Start only in parts of its looping animation. Measured in frames with the graffiti warning skipped: ignored at 1020 to 1106, about 1300 to 1343 and about 1613; taken at about 1140 to 1226 and 1373 to 1523. Each press did reach the game, for one frame (`0x258688`). 0.10.3 does the same, so it's the game's own; not compared with an Xbox. Which code decides it isn't known. Scripted routes must try more than one moment.

The title is one display object (methods at 0x1CE6E8: update 0x7DF80, draw 0x7E2D0), drawn by the HUD tree walk:

- `+0x44` its state: 0 waits, 1 the logo flies in, 2 the logo alone (180 frames), 3 "Press Start" (420 frames), 4 the menu (600 frames), 5 the logo flies out, 6 the views of the city, 7 a row is chosen and the picture fades to black. Updates per state are at 0x212EC0, draws at 0x212EE8.
- `+0x4C` frames in the state; `+0x54` the chosen row (0 New Game, 1 Load Game, 2 VS Mode); `+0x5C` the logo's animation frame; `+0x74` not zero when there are saves (without any, the menu skips Load Game).
- The menu takes A or Start; it has no way back.
- **ReJet's menu** (`ui/titlekit.c`, `menu_title_draw`) is drawn just before the object's own draw, so the logo goes over it. For states 3 and 4 the object is drawn as state 1, which is the same logo without the words; the state is put back straight after. B sets state 3 with its clock at 0. The logo's black bars wait just outside a 4:3 picture, where a wide screen would show them over the band, so they are cut off while it's up.

## The file screen and Now Loading (2026-12-30)

The game's objects by number are pointers from `*(0x236580) + 0x98`. ReJet (`ui/loadscreens.c`) wraps the draw methods below (their vtable slots) and draws its own instead (`menu_files_draw`, `menu_loading_draw`); the game runs everything else.

- **Now Loading**, vtable 0x1CBCD0: drawn by slot 3 (0x66D10) while `+0x98` is 1, and by slot 15 (0x66E20) behind a message while `+0xA4` has bit 8. Bit 2 there means a black screen. The objects' paused draws (slot 15, `0xBEA40`) call slot 3, and their paused steps slot 1, so what comes next, such as the player select, already runs and takes buttons behind the message. ReJet's picture gives way to the player select there, and draws the message again on top.
- **The file screen**, object 0x12AF, vtable 0x1CBD20: `+0x98` its state (2 choosing; 3 to 7 working, with messages; 8 leaving), `+0xA4` 1 loading or 0 saving, `+0xA8` its page. The chosen row of a page is at `*(+0x33C) + page * 0x10 + 8`; whether a row can be picked at `*(+0x340 + page * 4) + row * 0x20 + 8`. `*(+0x678) + 0x1C` holds three records of 0x10 bytes: used, chapter, play time in seconds.
- Its pages, each drawn by slot 3 of its own object: 0 where to save (0x11EDF0; not seen with only a hard disk), 1 the files (0x11E6E0), 2 yes / no (0x11F4C0; 0 is yes, it starts on no).
- **The message box**, object 0x12B0, vtable 0x1CDC38, draw 0x6F4D0, its text at `+0xA0`. The save messages are at 0x2019F4, a table for each language: 0 loading, 5 saving, 8 loaded, 9 saved. Those four are said on ReJet's band on the file screen. Elsewhere those, a failure (1, 6, 7, 14) and a lost controller (10, 12, 13; its port at `+0x9C`) go on a band over whatever is up. Too little memory (3) and a problem with the disc (11, which ends the game) stay the game's box. On the PAL disc only, `+0xC8` is 2 when a controller is lost over another message.
- **The yes / no question**, vtable 0x1D2420, draw 0xFA480: its words at `+0x84` ("Are you ready?" from the briefing 0x111FF0, "Retry?" from the map 0x79530, "Continue?" 0x74EF0), a pointer at `+0x64` to the answer (0 yes, 1 no). Other callers ask in a speech bubble.

## The player select and the map (2026-12-30)

ReJet (`ui/gamemenus.c`) wraps these draw methods (vtable slots) and draws its own page with `ui/menu.c`; the game runs the rest. If any slot doesn't hold the method expected, none is wrapped.

- **The player select:** 0x12AD (vtable 0x1CB800, draw 0x50AF0) draws the skaters from the side into a texture; 0x12AE (vtable 0x1CB840, draw 0x50E50) the main view, then that texture as a leaning picture (corners at 0x1FFD60); vtable 0x1DC970 (draw 0x11B620) the page, names, emblems and stats.
- **The map:** the area 0x1154B0, the whole city 0x1141E0, its choices 0x113410 and in a mission 0x113DD0, the notebook 0x115A60, the change-skater grid 0x116470, the area's name 0xFDB60 (called through 0x226388), the objective that scrolls 0xFA1D0 (vtable 0x1D8390, its text at `+0x44`).
- **Recolouring it:** while `d3d_own_paint` is set, each plain lit draw is passed to `area_paint` or `city_paint` with its material colour, which is how the parts are told apart: ground 0.2, 0.7, 0.6; roofs 0, 0.5, 0.7; walls grey; tags 0.7, 0.4, 0; souls 0.6, 0.16, 0; other characters 0, 1, 1; targets 0.47, 0.38, 0.75; the player 0.86, 1, 0; the height lines 0.82, 1, 0; a race's route 0.84, 0, 0. Each mark has a darker rim, painted black. The map is drawn several times: shadow, outline, shell, ground, marks.
- **The briefing before a mission:** a page (vtable 0x1D65E0, draw 0x111D50; state `+0x7C`, 1 while it waits for A), its own 3D map (0x1D6620, draw 0x112EA0; area `+0x164`, what's on it `+0x184`), the scrolling line (0x1D23C0) and the kind of mission (0x1D2338, draw 0xF8810). The models are the pause map's.
- **The counts:** on the map object, all graffiti designs owned `+0x1B0` (the 20 a new game starts with included, so ReJet counts the souls itself), this area's `+0x1B4`, its tags sprayed `+0x1BC` and their percentage `+0x1C0`. How many there are isn't there: ReJet counts souls in the table at 0x1FE900 (the area's number is its place on the map + 2; 105 in all) and tags with 0x4DC00.

## The Garage's menus (2026-12-30)

ReJet (`ui/garagemenus.c`) wraps each page's draw method (slot 3 of its vtable; pass 0 or 8 unless said) and draws its own with `ui/menu.c`. If any slot doesn't hold the method expected, none is wrapped.

- **The pages:** the menu 0x11CA40 (slot 0x1DD2F4), System 0x120880 (0x1DE5EC), Options 0x11D8E0 (0x1DD554), Practice 0x11E110 (0x1DE17C), Sound 0x1201A0 (0x1DE4C4), Test Run 0x11D120 (0x1DD41C). The choice is at `+0x48`.
- **What can be chosen:** object 0x128A holds a list per page at `+0xB4 + 4 * list` (0 the menu, 3 Practice, 5 Sound, 6 Test Run, 0xD Options), 16 bytes an entry: `+0` its number, `+8` 1 if open, `+0xC` its value (Practice: 0 new, 1 done).
- **Options:** vibration `+0x50` (0 or 1), the music's volume `+0x54` and the effects' `+0x58` (floats, 0 to 1 in steps of 0.05).
- **Sound:** the track playing `+0x54`, state `+0x98` (2 and 3 while the record changes). 30 titles at 0x22BC50, artists at 0x22BCC8.
- **Graffiti's menu:** object 0x1DE2, draw 0x127A50 (slot 0x1DF85C, pass 9), state `+0x1C0` 4 or 8, choice `+0x1C4`. While `+0x1E0` isn't 0 a controller is lost (0x134F70; whose, at 0x2587C0): ReJet's page stays, with the band over it.
- **Pick graffiti:** draw 0x1255A0 (slot 0x1DF81C, pass 4), step 0x125AD0, state `+0x44` (2 the size, 3 the design, 4 "Is this what ya want?", 0x10 and 0x11 the design fading, 0x12 failed to load, 0x14 the camera moving in, 0x15 the page appearing). On object 0x1DE2: size `+0xB44` (0 to 4, 5 the player's own), place on the 7 x 4 grid `+0xB48` / `+0xB4C`, page of own ones `+0xB40`, Cancel under the cursor `+0x1138`, the design each size uses `+0x409C` and whether it's an own one `+0x4088`, own designs there `+0x90E` and their sizes `+0xA26`.
- **Edit graffiti** (choosing a saved design): a class of its own over the same wall (id 0x1DE5, vtable 0x1DE668): draw 0x1228E0 (slot 0x1DE674, pass 9), step 0x122350, state `+0x44` (2 the camera moving in, 3 the page appearing, 4 choosing, 5 reading, 6 and 7 the design fading in and out, 8 asked if it's the one, 9 leaving, 12 couldn't be read). It uses the same object 0x1DE2, with `+0xB44` at 5.
  - A byte for each model to draw is at `+0x31EE` and the models at `+0x2C78`. 0 to 6 and 0xA are the wall; 0x19 to 0x34 the designs the player has, so they say which those are. ReJet clears the rest while the game draws. The frame (9), the Back button (0x7B) and OK / Cancel (`+0x2510`, seven) are switched on by the draw itself, so an empty model stands in for them; text is left out by hiding object 0x1166.
  - The design on show is flat, its place and scale for each size at 0x22C4E4 (0x121450 draws it). ReJet moves it into its frame, and `d3d_own_flat` keeps its proportions on a wide screen. Names are at 0x22D9D8, 28 a size.

- **Creating graffiti:** draw 0x12BC50 (slot 0x1DF8AC, pass 9), step 0x129B50, state `+0x44` (1 the size, 2 the tools, 3 using one, 4 "leave?", 5 leaving), size `+0x48`, cursor `+0x50`, letters written `+0x12C`. The rest is on object 0x1DE2:
  - `+0x1C8` which tools (2 the main ones, 3 lettering, 4 saving), `+0x1CC` the one in use, `+0x1D4` the size page's step (5 appearing, 6 a message about free space).
  - Colour column and row `+0xB9C` / `+0xBA0` (floats; the 16 x 8 palette at 0x22E950, 3 bytes each) and as mixed `+0xB68`, nib `+0xBC0`, stamp `+0xBC4`, zoom `+0xB74`, view `+0x1084`. Answers under the cursor: leave `+0x1130`, erase all `+0x1134`, save `+0x1138`.
  - Lettering: 15 slots of 0x30 bytes from `+0xDA8` (code, -1 empty; mark `+4`; font `+6`; design `+8`), slot written to `+0x1108`, letter being changed `+0xDA4` (below 0 all). Keyboard page, column and row from `+0x10EC`; a key's code is `[0x22D31C + 4 * (page + 4 * n)]` with n from `[0x22CFB8 + 4 * (column + 18 * (row + 4 * page))]`.
  - Saving: step `+0x214` (0 and 3 choosing, 1 the question, 6 saving, 7 can't load, 9 no room), drawn at the same place as the Pick page's designs.
  - The tools' models are at `+0x2498` (128), the keyboard's at `+0x28DC` (70). ReJet puts empty ones in their place while the game draws, except the cursors over the canvas (0x13 to 0x15, 0x3E, 0x3F, 0x58 to 0x5C). The palette is drawn through the object at 0x25F990: one whose begin fails stands in, and the game skips it.

### Menu pictures

The tiles' pictures are flat models, not textures, so ReJet can draw them sharp at any size (`ui/pickit.c`). A packed file starts `MULT` or `NORM`, a count at `+4`, and from `+16` a chain of {data offset, next node, size (0 if empty), flag}, all relative to the file or list. Item 2 of `Media\Garage\Garage10.dat` is a list: 19 Jet Flag, 21 Jet Graffiti, 23 Jet Dash, 25 Jet Tech, 56 sound effects, 57 music, 58 vibration, 68 laptop, 69 head, 70 smiley, 71 arrow, 72 ear, 73 thumb, 76 tools, 77 folder. `Media\Mark\Wall.dat` is one list: 9 pick, 10 create, 11 edit. A model (`MDLB`) has one mesh with a part in black and a part in the tile's colour; ReJet keeps the black, without the tile's own plate.

The editor's are textures, all in `Media\Mark\tex_eng.dat`: a header of 32 bytes (the texture's id first, its width at `+0x14`, its format's low byte at `+0x18`: 5 DXT1, 6 DXT3), then plain DXT data. 0x38BE087E and 0x38BE087B are the tools (64-pixel cells), 0x398C844B the 64 stamps (32), 0x4FB8F88F the letters (26, 19 across). `pickit_enlarge` makes them larger with sharp edges. If they can't be read, the game's own editor is shown.

## VS Mode's menus (2026-12-30)

ReJet (`ui/versusmenus.c`) wraps the pages' draw methods and draws its own with `ui/menu.c`. PAL addresses.

- **Which page is up:** object 0x1DEB (vtable 0x1E43C0), +0x44: 1 the setup, 2 the character select, 3 each player's graffiti, 4 on to the match, 5 back to the title.
- **Setup**, object 0x1DE9 (vtable 0x1E4400, step 0x13ADE0, draw 0x13ACE0, which ignores its pass): +0x44 the step (0 mode, 1 mission, 2 stage, 3 joining, 4 enough have joined); +0x4C mode (0 battle, 1 practice); +0x50 mission (City Rush, Ball Hog, Flag, Graffiti Wars, Tagger's Tag); +0x54 stage 0 to 8; +0x58 how many joined; +0x5C teams; +0x60 a bit for each open stage; +0x298 connected controllers; +0x2B0 its state (10: no controller); +0x3B4 loaded; +0x3B8 who has joined. Stage names: 0x234050, 9 for each language.
  - **The draw method also does work:** through 0x138D30 it fills +0x60, and moving to the stage step searches those bits for an open stage without end. A replacement that doesn't call 0x138D30 freezes the game there.
- **Character select**, object 0x128A (vtable 0x1CE120, draw 0x718E0): +0x98 its state (2 choosing, 3 the question, 4 leaving, 10 a controller lost); 24 cells of 0x28 from +0xE8 (+0 the portrait's number, +8 unlocked); +0x4A8 to the cells' places; +0x4E0 the question's answer; +0x4E4 the four players' panels (vtable 0x1DC770: +0x4C cell, +0x50 confirmed, +0x54 shown, +0x88 to the stats, 7 for each skater). Panels, names (0x1DC7B0) and pictures (0x1CE0D8) are objects of their own.
- **Pause**, and the same menu after a match (vtable 0x1CE5D8, step 0x7B3B0, draw 0x7A450 in slot 15): +0x98 1 after a match; +0xD4 the choice (0 again, 1 back to the game, or to the title after a match, 2 the setup), +0xD8 the one it's moving to; +0xF0 its state (3 choosing, 4 moving, 5 closing, 7 a controller lost).
- **Countdown** (vtable 0x1D6178, step 0x10ECF0, draw 0x10F180), in story races too: +0x58 what it shows (0 the countdown; 1 GO and 2 OK, in the lessons, with only the first brightness used), +0xAC which of 3, 2, 1, GO, +0x8C their brightness, +0x9C how far each still has to shrink, +0xB0 its state (4 fading, 5 done).
- **The words at the end** (vtable 0x1D5930, step 0xFCC20, draw 0xFCD40): the object that also shows area and mission names. +0x54 what it says, +0x58 which of three methods draws it (table at 0x226388), +0x74 how far the words are in, +0x90 the bar behind them, +0x94 its state (6 leaving). Method 2 (0xFDDB0): 0 FINISH, 1 GAME OVER, 2 GAME SET, 3 YOU LOSE, 4 CLEARED, 5 PERFECT, 6 TIME OVER, 7 YOU WIN, 11 TIME UP, 12 COMPLETE, 13 and 14 the same for graffiti, 0x2C FINAL LAP. Method 0 (0xFDB60) has 0x28 to 0x2B, 1st to 4th.
- **The arrow to another area** (vtable 0x1D5B98, constructor 0x102CE0, step 0x103120, draw 0x102EB0): +0x54 whose, +0x58 its kind (0 a way out; 1 another arrow, also tilted, with the words 0x27: not seen in play yet), +0x5C the words' number (0xF for the first area, then in the map's order, 0x25 the Garage), +0x60 where it points to, +0x7C how far it's turned (65536 all the way round; 0 straight ahead of the camera), +0xA0 how far it's in, +0xA4 its state, +0xB0 a flag its sign sets, +0xAC the sign's id. The sign is an object of the class above (kinds 0xF to 0x25), which has the flag's address at +0x9C.
- **Retry after a lost mission** (vtable 0x1D62A0, draw 0x1100A0): only draws. The object that asks (0x74EF0, at +0x24) keeps the choice at +0xE0: 1 try again, 0 leave. +0x5C is the mission; 9 to 12 leave for the Garage, the rest for the title. Up and down change it, and there is no way back.
- **Kind of mission** (vtable 0x1D2338): +0x90 its picture: 0x12 City Rush, 0x13 Flag, 0x14 Graffiti Wars, 0x15 Tagger's Tag, 0x16 Ball Hog; others are left to the game.
- **Pictures:** `Garage\Garage11.dat`, second list: 0x497F556A has the portraits (90 x 90, 11 across), 0x565D4EAB the stages' pictures (267 x 153, 3 across, from y 482). Read from the player's disc, never shipped. The tiles are ReJet's own.
- **Each player's graffiti**, object 0x1DE7 (vtable 0x1E4110, draw 0x135580 in slot 3, pass 9): +0x64 the page's state (5 choosing, 7 and 8 done, 9 a controller lost, that port at +0x5C); +0x8C set if there are any own designs. For each player, 0x38 apart: +0x54C where they are (1 OK, 2 size, 4 design, 5 not playing, 6 ready), +0x558 the last design picked or -1, +0x55C 0 or more if playing, +0x560 the size (0 to 4 the game's designs, 5 to 9 own). 0x30 apart: +0x62C five own designs or -1, +0x644 the game's design for each size. Only Graffiti Wars uses all five sizes (0x135F40 returns -1); the others use SS.
  - **Their pictures:** the game's are small on one sheet (0x25C10(0x12, 1, 1, 4); where each size starts, its step and its size at 0x233310, 0x233338, 0x2332C0); own ones have handles at 0x265458, 5 for each player. 0x6E980 (on 0x259038) turns a handle into a place in the table of textures at 0x26B828 (count 0x26B830).

## The DJ's calls (2026-12-30)

- A call is a bubble object, class 0xFE240 (vtable 0x1D5970, draw 0xFE6E0), with a portrait (vtable 0x1D5A38, draw 0x1004A0, the speaker at `+0x4C`). A mission's spoken calls use another, vtable 0x1D58E8, draw 0xFBD40: state `+0x98` (3 to 5 while up), its bubble model `+0x94`, its words `+0xB8` (drawn by 0xFA1D0).
- Until 0.12 the ReJet HUD hid 0xFBD40, taken for the soul pickup's title, and dropped the portrait in races: draws of the item slot (0x10A590) were told by return addresses on the stack, and old ones left there matched. The slot's own draw method now marks its draws (`item_slot_draw`).
- A match's calls (VS Mode) are a third class, vtable 0x1D2460, constructor 0xFB500, step 0xFB750, draw 0xFAF20: the line's number at `+0x80`, its state at `+0x98`, a model with the box and the DJ's face at `+0x94` (no portrait child), where the words start at `+0xB0` / `+0xB4`, and the words made up from it at `+0xBC`, with the player's name in and the line breaks lost. The lines are a table at `*0x25F158`, 0x14 bytes each: the kind at +0 (2 with a name, 3 followed by a second line), the text at +0x10. On the NTSC-U disc its fields sit 4 bytes earlier, as a bubble's do.
- The portrait's picture number is at `+0x44` (19 is DJ Professor K), its animation frame at `+0x48`. The words (draw 0xF8A40) keep their pages in an array at `+0x50`, 0x114 bytes each, the current one at `+0x15C`; what's typed so far at `+0x54`; the state at `+0x170` (6 is a question); `+0x1A4` is set for a talk you press through. `+0x158` is the number of pages; a page's kind is at its `+0x100` (1 a question). A talk you press through waits in state 4, and so does the centre banner of someone joining (flag 0x40000000 at `+0x48`). The caption with the speaker's name is another words object, whose text starts `$x320$n$x`; the banner's button is a child of the banner's own parent.
- **A character's speech bubble** is the same class with 1 at `+0x80` (0 for a call). Its button is a child object (vtable 0x1D2338, model 0x69) whose id is at `+0x7C` while it shows. The words' fade is at `+0x1A0`, used in state 7.
- **On the NTSC-U disc** the bubble's fields past `+0x48` and its words' past `+0x170` sit 4 bytes earlier (`talk_field` in hud.c).
- **The markers over characters** share a class (vtable 0x1D5AC8, draw 0x1017A0, step table 0x226550), the kind at `+0x60`: 1 is the talk icon (model 0x7B). They show while a bit of the player's flags at `+0x16B0` is set: bit 31 for kind 0, 30 for kind 1, 29 for kind 2 (model 0xFE, START on a save point). Kind 0 is by a graffiti spot (model 0x39, only with a can or more): its picture is the design's size, 0 to 4 for SS to XL (5 counts as 2), at `+0xFC0` of the character, on both discs.

## Areas, stages and missions (2026-12-13, `REJET_STAGELOG`)

- Each area of the city is a **stage**, numbered as two digits packed in a DWORD (high word, low word): Stg12 is 0x00010002. Stage files are `Media\Stage\Stg%1d%1d_%s` (0x368E0 builds the name; a high digit of 4 or a low digit of 6 and up is a custom stage, from `A:\Media\Stage\Custom\`).
- Each area's story step is a **mission** (`Media\Mission\mssn%1d%1d%1d%1d.bin` / `.dat`; the `.bin` holds its text), packed the same way: mission 110 is 0x0001006E. The mission decides the stage: seen in play 110 (and 111 to 113) Dogenzaka Hill (stage 12), 120 Shibuya Terminal (10), 100 and 197 the Garage (00), 90 the title.
- The **world manager** (one object, vtable 0x1F1D08, 33 methods; 0x03B12370 in one run) loads them: slot 0 (0x30B20) starts loading mission N (+0x1A8), slot 3 (0x36720) stage N if not already in its loaded list (+0x1C4; current at +0x1D4), slot 4 (0x367E0) makes a loaded stage current. 0x25BB0(slot, arg) is the cdecl helper that calls slot `slot` (0x25B90 says whether the manager is still busy).
- A **game-flow object** exists per mission (a new one each time; class built by 0x4B0A0, 0x1070 bytes, mission high at +0x4C, low at +0x50, packed at +0x58) and steps a state machine at +0x5C, one handler per state from tables in .data (0x1FF578, 0x1FF938, 0x1FFB18; 119 states). States 0 (0x4B330) load the mission, 9 (0x4B410) the stage from the mission's data (+0x1040, its first DWORD), 11 (0x4B440) the switch; then 15 is play in the city, 63 in the Garage.
- **Leaving an area:** play code sets the next mission's low part at +0x54 and an exit state: 95 (0x541F0) fades to black, calls the factory 0x4F170(high +0x4C, low +0x54, 1), which builds the next flow object under a task from the manager at 0x236580, and waits in 96 until the fade ends; the Garage's exit, 103 (0x543C0), takes the low part from story variable 6 instead. 0x4F0F0 is the factory used at start-up. Seen: the Garage to Dogenzaka Hill 63, 103, 104; Dogenzaka Hill to the Garage 15, 95, 96.
- **Mission numbers:** the file's four digits are the high part's tens and ones, then the low part's tens and ones (0x30B80); the low part's hundreds digit is not in the name (moves within the story set it: 110, 100, 120 for files 0110, 0100, 0120; 97 and 90 don't). A debug-menu area jump does what an exit does: on the current flow object in play, +0x4C and +0x54 the target, state 95. (`flow.c` wraps the three state tables to follow the current flow object and to do it; it waits for a story mission, high part 1 or more, in play: the title's own mission 0090 reaches state 15 too, and an exit there froze the game. Some missions can't be entered cold: 0252 crashed loading after a jump from the Garage.)
- **Which missions belong to an area:** every mission of an area carries that area's data in its `.dat`, so an area's missions have `.dat` files of one size (Dogenzaka Hill's 14 are all the same). Grouping the disc's 311 mission files by `.dat` size gives 18 areas, plus 80-byte event scenes and one-off 3000s (`debugkit_areas`). Stage of each area's first mission, confirmed by jumping there: 0100 Garage 00, 0110 Dogenzaka Hill 12, 0120 Shibuya Terminal 10, 0230 Chuo Street 11, 0240 Rokkaku-dai Heights 20, 0250 99th Street 30, 0360 Tokyo Underground Sewage Facility 21, 0370 Bottom of the Sewage Facility 23, 0450 Hikage Street 13, 0460 Kibogaoka Hill 22, 0470 Skyscraper District and Pharaoh Park 34, 0480 Highway Zero 33, 0510 Future Site of Rokkaku Expo Stadium 32, 0660 Sky Dinosaurian Square 31, 0750 Fortified Residential Zone 24, 2600 Showa Park 50, 2610 Raden Park 51, 2620 Tsuzura Park 52. Stage 08 is a cutscene's set (the DJ's).

## Other discs (2026-12-17)

Every address in the loader is our PAL disc's. On another disc they are translated at run time (`loader/core/disc.h`): `GA(0x...)` where one is used, `PA(0x...)` where a table keeps one (and the code using the table calls `GA`), `XDK_*` names in the patch tables (translated in `hle.c`), and the fs: patches. `disc_find` picks the disc by its Default.xbe's SHA-1.

- `tools/discmap.py <pal.xbe> <other.xbe> <out.csv> --report` matches the two XBEs: each function by its code bytes with address operands masked (repeats and changed functions settled by their neighbours' shift; a changed function is trusted only up to its first difference), then data through the address operands of matched code (absolute, indexed tables, and call/jmp targets), by vote. Our own analysis of the user's own discs only.
- `tools/loader/gen_disc_maps.py` writes `loader/core/disc_maps.gen.c` with only the addresses the loader names, and stops if any is unmapped. `config/discmap_us.csv` holds the ones checked by hand, each with its reason. Adding an address to the loader means running the generator again (it needs `orig/us/default.xbe`, extracted from the user's US disc with `tools/xiso.py`).
- **US disc** (title 5345000A, region 1, the same Jet2.exe and XDK 4134 libraries): 8083 of 8234 functions match; all 283 loader addresses map (7 by hand). It boots and plays (Garage, scripted run, 2026-12-17); behind `REJET_OTHERDISCS=1` until the user's play-check, supported (setup accepts it) from alpha 10. The `experimental` flag (gen_disc_maps.py) stays for discs still being checked. Watch for: some game structures differ (the HUD's 3D title reads +0x94 where PAL reads +0x98), so struct offsets ReJet reads (HUD nodes, the progress object at 0x1F5C50) need checking on the US disc; saves are separate (UDATA\5345000A). Play-checked by the user (2026-12-22): play, the HUD, achievements, custom graffiti and photo mode. Photo mode first refused to start there: its addresses were added after the table was generated, so the US disc got PAL's (logged as `disc: no US address for PAL ...`). The release gate now checks the table (`gen_disc_maps.py --check`, tests/README.md).

## The graffiti you spray (2027-01-02)

- **The choice** is in the progress object (0x1F5C50), so saves keep it: the design at `+0x6F58` and whether it's the player's own at `+0x6FF8`, each indexed (size + 5 x (player + 4 x mode)) x 4; sizes 0 SS to 4 XL, mode 0 the story. Set by 0x3AF30 and 0x3AF80, read by 0x3AF60 and 0x3AFB0. The game's designs are size x 28 + number, own ones their GRAFFITI number - 1. 0x3A9F0 (size, number) says whether one is owned.
- **On entering an area** the game builds two 1024x1024 DXT3 sheets from the choices (0x2E1D0), by way of `Z:\Media\Mark\DEFAULT\JSRF_TEXS0.JTX` (SS to L) and `JSRF_TEXS1.JTX` (XL), and loads them as textures 0x102 and 0x103 of the manager at 0x259038. Each player has a strip 256 high; where a size goes in it is at 0x1F4240, in 128-pixel units. The designs are plain DXT3 in `Media\Mark\TEX\grf_<size>_<01 to 28>.prs`.
- **Every tag of a size is drawn from that one place,** so ReJet (`ui/tags.c`) changes a design in the middle of an area by putting its blocks there and setting the choice. Tags already sprayed change with it.
- **The map's list** (object 0x1167, step 0x79260): at `+0xA0` its count and the line chosen, at `+0xA4` 0x20 bytes a line (number, the page it leads to, whether it can be chosen). `+0x458` is the page open, `+0x454` the kind: 0 out in an area, 1 at a save point, 2 a test run. ReJet adds a line leading to page 7, which the game ignores, and runs that page itself.

## Custom graffiti (2026-12-22)

Each design from the Garage's graffiti editor is its own save, `UDATA\49470018\<id>\save.dat` (SaveMeta `Name=GRAFFITI001` and up, UTF-16 with a BOM). The name is `GRAFFITI` and the slot number + 1 as three digits (0x12D510); the graffiti menu looks at slots 1 to 280 (0x12FBA0) and keeps only whether each exists and its size. The folder `<id>` is what XCreateSaveGame (0x147A37) makes of the name (0x1476FC): each UTF-16 character folded into h = (h x 0x10000 + c) mod 0xFFFFFFFFFFC5, written as 12 hex digits (GRAFFITI001 is 85BE4CFBC301, the main save "JSRF Game Save Data" 99271B32E8BB). Layout, from our own saves:

| Offset | Bytes | What |
|---|---|---|
| 0x00 | 16 | Header: byte 0 the size (0 SS, 1 S, 2 M, 3 L, 4 XL), byte 1 a counter, then `JSRF` |
| 0x10 | 7 x 20 | One signature per part (XCalculateSignature, HMAC-SHA1 with ReJet's kernel keys, which come to a key of 16 zero bytes), header first |
| 0x9C | 2048 / 2048 / 3072 / 4096 / 8192 | The thumbnail the game's menus show (SS / S / M / L / XL): R5G6B5, 32x32, 32x32, 48x32, 64x32, 128x32, the paper's 0xC618 where empty |
| | w x h x 2 | The canvas read back from its render target (R5G6B5) |
| | w x h x 4 | The editor's picture (B8G8R8A8, straight alpha) |
| | w x h | The wall copy (DXT3) |
| | 720, 16 | Settings: 15 stamp slots of 48 bytes (no stamp is 0xFFFFFFFF, then x, y, 10, three zeros and the scale three times), then 0, 0, 0, 3. The editor's reset (0x122D80) puts the slots on a grid per size from the tables at 0x22C650 (positions) and 0x22C8A8 (scale: 0.7, 0.7, 0.6, 0.5, 0.3) |

Canvases: SS and S 128x128, M and L 512x256, XL 1024x256. **M uses only 384x256 of its canvas** (3:2, as its thumbnail): the editor's picture keeps the 512-wide rows with the design on the left, but the canvas readback and the wall copy are packed 384 wide (96 x 64 DXT3 blocks), the rest of those parts zero. Written 512 wide, M showed as lines on walls. The game checks every part's signature on load ("Unable to load GRAFFITI"); a part changed outside the game needs its signature written again.

The editor draws its canvas into an R5G6B5 render target every frame: the paper (a DXT1 sheet), then the strokes picture. On saving, it locks the target and reads it on the CPU: 0x12EA0E makes a pixel transparent if it is exactly 0xC618 (the paper's grey, 192,192,192, with each channel's low bits dropped) and opaque otherwise, and the wall copy is compressed from that. Stages use the wall copy only; the editor shows the picture. Choosing a design in the select menu builds the stage sheets from the wall copies into the Z: cache (`Media\Mark\DEFAULT`); saving over a design doesn't, so stages show the old one until it is chosen again (the original's own, KNOWN_BUGS).

**A new design from a picture** (`ui/graffiti.c`, `ui/graffkit.c`; Game > Custom graffiti): ReJet takes the first slot without a folder, starts the save as the editor's reset does (`graffkit_new_design`; the header's counter one past the newest design's), fits the picture to the design's used part (whole, or filling it), writes the editor's picture, the thumbnail, the canvas (the picture over the paper's grey, 0xC618 where see-through) and the wall copy as the editor would, and signs every part. Then the folder, `SaveMeta.xbx`, `save.dat` (through a temporary file) and a copy of another design's `SaveImage.xbx` (the dashboard's icon; optional). The player's designs are never written; Delete removes a design's folder. **The US disc** keeps its saves under its own title ID, `UDATA\5345000A` (ReJet takes the folder from the running XBE's certificate, `disc_title_id`), so each disc has its own designs; its save code is the same instruction for instruction (only addresses differ: the editor's reset, the slot scan, the save name, XCreateSaveGame and the three save writers), and the starting-value table is the same bytes. The signature key is the same too: ReJet's XboxSignatureKey is zero on every disc. The wall copy's DXT3 compressor tries, per 4x4 block, the colours' main axis, pairs of the block's own colours and least-squares refits, weighting colour by alpha; see-through pixels take their neighbours' colour first so edges don't darken when filtered.

ReJet's render targets are host textures, so a lock copies the host picture back into the target's Xbox memory first (`rt_read_back`, `pack_rt_pixels`), with 16-bit colour stored as the Xbox does. Before that (to 0.9.0) the game read empty memory and every design was a black box on walls; designs saved then need opening and saving again, and choosing again.
