# Progress

## 2026-10-27 — Phase 0: project set up

- Repo created (ReJet, in `Development\JSRF`). Generic tools copied from ReWhacked and renamed: `xiso.py`, `xbeinfo.py`, `doctor.py`, the Ghidra headless scripts, the inventory scripts, `d3d_abi.py`, `vsh_decode.py`, `gen_kernel.py`, `include/xbox/`. The loader itself is copied in Phase 2, once JSRF addresses are known.
- Disc and XBE hashed (`config/`). `orig/Default.xbe` extracted. PAL, title 49470018 v1, XDK 4134, no XNET/XONLINE, CRI ADX audio in `.text`, no movie files. Details in CLAUDE.md.
- Lessons from ReWhacked: `docs/REWHACKED_LESSONS.md`.
- User decisions: copy and adapt ReWhacked's code (no shared library); stay independent of the existing NA-disc JSRF decompilation.

## 2026-10-27 — Phase 1 started: first headless Ghidra pass

- `python tools/ghidra/export.py --fresh` (kernel thunk address set to 0x1C4A20 for this XBE) runs clean. FixupFunctions: 5,967 → 8,388 functions (+1,684 from pointers, +735 orphan runs), as in ReWhacked.
- Exported: 8,280 functions (.text 7,259, DSOUND 408, D3D 294, XPP 222, MMATRIX 41), 396 vtables, 120 kernel thunks, 35,855 call rows (`build/`, not committed).
- XbSymbolDatabase named 445 functions (D3D 130, DSOUND 137, XPP 16, XGRPH 4, 158 in .text, CRT among them).
- Next: write `config/regions.csv` (`.text` boundaries: game, CRI ADX, XAPI, CRT) and run `tools/inventory/build_inventory.py`.

## 2026-10-27 — Phase 1: inventory v1 and XDK census

- `config/regions.csv` splits `.text` by origin (from XbSymbolDatabase names, CRI string references, call patterns and instruction mix):

  | Range | Origin | What |
  |---|---|---|
  | 0x11000–0x13B010 | game | game code; x87 floating point (22,874 x87 vs 5 SSE instructions) |
  | 0x13B010–0x145FF0 | adx | CRI ADX audio middleware |
  | 0x145FF0–0x14C25A | xdk | XAPILIB; kernel jmp stubs at the end |
  | 0x14C25A–0x17CA26 | engine | unnamed libraries linked after XAPI: hand-written **SSE** vector maths (1,835 SSE vs 865 x87), then blocks heavy in D3D, XPP and DSOUND calls; probably Smilebit's engine libraries |
  | 0x17CA26–0x187430 | crt | LIBCMT/LIBCPMT |
  | 0x187430–0x18D600 | game | EH unwind funclets and static initialisers/atexit thunks |

  The game/ADX and ADX/XAPI edges are approximate (to within a few functions).
- `python tools/inventory/build_inventory.py` → `config/functions.csv`, `config/xdk_census.csv`, `config/vtables.csv`, `docs/XDK_CENSUS.md`. Counts: game 5,132 · engine 1,260 · xdk 1,146 · adx 419 · crt 277 · in data sections 46. Vtables 396 (game 299, engine 79). Kernel: 104 of 120 thunk imports are called (1,187 sites). `config/kernel_imports.csv` is the ExportThunks output (same format as ReWhacked).
- **Key finding: game code never calls D3D or DSOUND itself** (2 DSOUND sites), and reaches XPP only for device lists and memory units. Graphics, sound and input go through the engine layer, which makes 356 calls into D3D (103 distinct functions, 100 named), 172 into DSOUND (53 distinct, 50 named) and 10 into XPP. ADX calls DSOUND 14 times. Game code calls MMATRIX (an XDK maths section, 40 unnamed functions) 4,123 times.
  - So the shim worklist is the engine layer's XDK calls, and the engine layer is the natural place for enhancement hooks (projection, viewport, present, input), much like ReWhacked's renderer vtable.
  - Unlike Whacked!, part of the code (the engine maths) is SSE: any later rewrite there must keep SSE semantics, not just `/arch:IA32`.
- Next (Phase 1 continued): name the engine layer's entry points (renderer, sound, input), and locate video mode / present parameters, projection and viewport, the controller poll, the game timer and the Z: cache install.

## 2026-10-27 — Phase 1: engine layer mapped (`docs/SUBSYSTEMS.md`)

- The engine layer is COM-style C++ (interface GUIDs, QueryInterface): a PC-style renderer (vtable 0x1E6BA0, 121 slots), an input manager and pads with DirectInput-style state, and a sound object over DSOUND.
- **Video:** the game asks for 640x480, **16-bit colour**, 2 back buffers, vsync (`0x5FA70`). Device creation `0x157510`; mode pick `0x157400`.
- **Projection:** renderer slot 31 `0x154A40` takes a Sega-style angle (0x4000 = 90°) and near/far; the horizontal FOV is fixed, so wider viewports would be Vert-. Hor+ = one hook on slot 31. Matrix builder `0x154920`, cached at 0x26B7B8.
- **Timing:** no game delta timer found; QPC is used for profiling and load timeouts only, so logic is probably one step per frame at vsync. The CRI ADX server runs on its own thread once per vblank (`0x13BC70`), so the loader's vblank must be steady. PAL 50 Hz would be slower unless PAL60.
- **Input:** pad poll `0x167C50` (pad vtable 0x1E94C8, slot 25), with rumble via `XInputSetState`.
- **Sound:** DirectSound create `0x168F80`, per-frame work `0x169050`, 3D voice parameters `0x16DF00`; ADX fills its own buffers.
- Next: Z: cache install, the camera, language and 50/60 Hz selection; then Phase 2 (copy and adapt the loader).

## 2026-10-27 — Phase 1 complete: cache, language, 50/60 Hz, camera

- **Console settings**, named from their setting IDs: XGetLanguage `0x147D8B`, XGetVideoFlags `0x147DE1`, XGetAudioFlags `0x147E2D`, XGetVideoStandard `0x147DB8`, XGetAVPack `0x147DB0`.
- **Language:** the game language is at 0x258818 (0 Jpn, 1 Eng, 2 Frn, 3 Ger, 4 Spa, 5 Ita), set at start-up from XGetLanguage. A launcher option is the loader's answer to setting 7.
- **50/60 Hz:** device creation picks 50 Hz only for PAL without the PAL60 flag, so the loader can default to 60 Hz by reporting PAL60. The effect on game and ADX speed is to be checked at runtime.
- **Z: cache:** copy-on-read through `0x262E0`/`0x25910` (async, overlapped + unbuffered opens, write to `name~` then rename) and a background installer `0x25550` over 9 slots with `JSRF_CACHE_COMPLETE%02d.CMP` markers. The loader needs overlapped I/O and full sharing, and must not use host unbuffered I/O.
- **Camera:** MMATRIX is a Sega-style matrix stack, with LookAt at `0x1BBA30`. Six camera classes (vtables 0x1CB800–0x1CBA90) each set the viewport, call SetProjection with their own angle (+0x74; near 1, far 5000) and call LookAt. These are the hooks for per-camera widescreen and modern camera controls. Which class is the gameplay camera is found at runtime.
- Details are in `docs/SUBSYSTEMS.md`. **Phase 1 is done.** Next: Phase 2, copy and adapt ReWhacked's loader.

## 2026-10-27 — Phase 2: loader copied and adapted

- Copied from ReWhacked: the stub exe (`loader/stub`, `/BASE:0x10000` reservation), `loader.c` (XBE mapping, chimera PE header, crash logging), `emu_thread.c` (fs:/TLS), the kernel (`kernel/*.c`), the HLE framework, `perf.c`, and the generators `gen_kernel.py` and `gen_fs_patches.py`. Not copied yet: the D3D, DSOUND, XPP and network shims, the game hooks and the launcher. Their patch tables assume XDK 4831 calling conventions and data layouts and come over one by one in Phase 3.
- Names: `ReJetLoader.exe`, `rejet.dll`, `rejet.ini`, `REJET_*` debug switches, `%LOCALAPPDATA%\rejet\hdd`.
- **New `tools/loader/gen_xdk_addrs.py`** → `loader/core/xdk_addrs.gen.h`: a `#define` for each of the 401 uniquely named library functions in `config/functions.csv`, so patch tables refer to `XDK_XAPILIB_QueryPerformanceCounter` rather than a bare number.
- `hle.c`: JSRF's XBE SHA-1; the QueryPerformanceCounter patch (XDK 4134's XAPI is `rdtsc` with a constant 733,333,333 frequency, as in 4831) and SetThreadPriority.
- `kernel/hal.c`: a PAL console (AV region PAL-I, game region "rest of world", which the XBE allows), the language from `[Console] Language` (default English) and the PAL60 video flag from `[Console] PAL60` (default on, so the game runs at 60 Hz).
- `kernel/io.c`, for JSRF's Z: cache: host opens drop `FILE_NO_INTERMEDIATE_BUFFERING` (the game's buffers are aligned for the Xbox, not the host disk), and `NtSetInformationFile` supports FileRenameInformation (Xbox ANSI path → host UTF-16 NT path), for its `name~` → `name` renames.
- `loader.c`: the code range used for backtraces and fault filtering now comes from the XBE (headers to the kernel thunk at the start of `.rdata`) instead of Whacked!'s constants.
- `gen_kernel.py` only notes kernel functions that the loader implements but this XBE doesn't import (21 that Whacked! needed). JSRF: 120 imports, 100 implemented, 10 stubbed, 10 data. `gen_fs_patches.py`: 24 `fs:` sites (XAPI, DSOUND, CRT, ADX and engine regions).
- Builds clean with `tools\loader\build.bat` (VS 2026, x86).
- `kernel/rtl.c`: JSRF's XAPI has **statically pre-initialised critical sections** (for example the thread-notify lock at 0x234848 starts with the kernel event header `0x00040001`, type 1, size 4), where Whacked!'s were all zero. The loader keeps its host lock pointer in that first dword, so it took the header for a pointer and Windows raised `C0000008` (invalid handle) on the first RtlEnterCriticalSection. Now zero or any unaligned value (malloc'd pointers are 8-byte aligned) means "not set up yet".

### Phase 2 result (2026-10-27)

`play.bat` (or `build\loader\ReJetLoader.exe %USERPROFILE%\GameData\JSRF\default.xbe [seconds]`, disc extracted with `tools\xiso.py extract-all`):
- all 11 sections mapped at their original addresses, 120/120 kernel thunks patched, TLS set up, 24 `fs:` sites redirected, 2 HLE patches;
- XAPI start-up completes: `T:`, `U:` and `Z:` mounted (`%LOCALAPPDATA%\rejet\hdd`), TitleMeta/TitleImage/SaveImage written, heaps allocated;
- the game's static initialiser reads the console settings (language 1 = English, AV region PAL-I, PAL60 video flag), and `AvSendTVEncoderOption` is called twice;
- the game reaches its **renderer setup** (`0x5FA70`; the 640x480, 16 bpp display descriptor is on the stack). Device creation fails because the original XDK D3D has no GPU, and the game then reads a null renderer pointer at `0x5FC12`. This is where Phase 3 starts: the D3D8 → Direct3D 9Ex shim.

### Next (Phase 3)
1. Port the D3D shim from ReWhacked for XDK 4134. Run `tools/loader/d3d_abi.py` on this XBE to derive each function's calling convention, find D3D's render-state and texture-state arrays and dirty flags, check the resource header layout, and use `XDK_D3D8_*` names in the patch table. First goal: the device creates, and Clear + Swap show a window.
2. Then the DSOUND mixer (ADX sits on top of it) and XPP → XInput, each re-checked the same way.
3. Run with `REJET_TRACE=1` after each step; the first unimplemented kernel call stops with a `KERNEL <ordinal>` line.

## 2026-10-27 — Phase 3 started: D3D shim milestone 1, XPP, and the DirectSound blocker

- **Why Phase 2 stopped (root cause):** XDK 4134's `D3D_GetAdapterModeCount` (0x19A2F0) and `EnumAdapterModes` ask the kernel for the AV capabilities (`AvSendTVEncoderOption` option 6) and keep only display modes whose refresh bits (mask 0xC00000) match. Our kernel answered 0, so there were no modes and the renderer never created a device. `kernel/hal.c` now answers `AV_PACK_SCART | AV_STANDARD_PAL_I | AV_FLAGS_60Hz` (50 Hz without PAL60).
- **D3D calling conventions:** `tools/loader/d3d_abi.py` (pointed at JSRF's D3D section) → `config/d3d_abi.csv`: the 103 D3D functions the engine calls, with argument bytes and register use. Almost all are stdcall. `SetRenderState_Simple` takes ecx/edx (NV2A method, value), and in 4134 it writes the push buffer (0x19BCC0) directly. Six end in a jump (`Clear` 24 bytes, `CreateImageSurface` 16, `LockBox` 20, `FrontFace` → `CullMode`, `Get2DSurfaceDesc`, `MmFreeContiguousMemory`). XDK 4134 uses out-parameters where 4831 returned pointers (`CreateTexture(..., ppTexture)` instead of `CreateTexture2`).
- **D3D data:** `D3D__pDevice` is 0x19E7A0. No `.text` code touches it or the push buffer, so patching every called D3D function is enough (no inline state writes to catch, unlike Whacked!'s state arrays).
- **`loader/core/d3d/d3d.c` (new, built from ReWhacked's):** window thread, Direct3D 9Ex device at the settings resolution (default 1280x960; 32-bit back buffer for the game's 16-bit one), stand-in Xbox device at 0x19E7A0, Clear, Swap, a vblank on a fixed 60/50 Hz grid that both the game thread and the ADX thread can wait on (callback under a lock), resources as Xbox-layout objects in game memory (textures, volume textures, image surfaces, vertex/index buffers, surface levels, locks), `D3DSurface_GetDesc`/`Get2DSurfaceDesc` (the original reads real-device fields), shader handles. **92 D3D patches**; render state, transforms, lights, viewport, textures, shaders and draws are typed stubs (exact argument bytes) that log their first call.
- **`loader/core/input/xpp.c`:** ReWhacked's XInput shim (4 ports, keyboard on port 1, `REJET_INPUT` scripted presses, `REJET_AUTOPRESS`), minus Whacked!'s modern controls. XDK 4134's XPP signatures match 4831's. Gamepad device type is 0x1BD320; the engine's `XInitDevices` is the jmp stub at 0x1BE0BA.
- `[Display] Width`, `Height`, `WindowScale`, `VSync` in `rejet.ini`.
- **Run result:** the window opens and the device is created (the game asks for 640x480, back buffer 0x11 (LIN_R5G6B5) x2, depth 0x2E (LIN_D24S8), 60 Hz, interval ONE). The renderer's Initialize finishes (render states, transforms, viewport, lights, gamma), input starts, and the engine creates its first textures (128x128, 512x512 R5G6B5) and vertex shaders. These are NV2A programs with the same `0x....2078` header as Whacked!'s, so ReWhacked's translator should apply.
- **Blocker: DirectSound.** The original `DirectSoundCreate` programs the APU (reads 0xFE801100). With an interim "no driver" patch (`hle.c`), the engine's sound object fails, the renderer setup (`0x5FA70`) returns that error, and the game tears its renderer down and returns to the dashboard (`XLaunchNewImage` → `HalReturnToFirmware(2)`). **JSRF won't start without DirectSound**, so no frame has been presented yet.
- Fix on the way: the engine releases with `while (Release() != 0)` loops, so `D3DDevice_Release` reports the last reference (it hung the thread before).

### Next
1. Port ReWhacked's DSOUND software mixer (`audio/dsound.c`, XAudio2) for XDK 4134: argument bytes for the 53 DSOUND functions the engine and ADX call (the same approach as `d3d_abi.py`), then replace the interim "no driver" patch. Goal: the game passes sound start-up and calls Swap (the window shows cleared frames).
2. Then bring over the D3D pieces in order: render state (`SetRenderState_Simple` NV2A method mapping), viewport and transforms, textures (`tex.c`), vertex programs (`vsh.c`), register combiners (`psh.c`), draws, including 4134's immediate-mode `Begin`/`SetVertexData*`/`End` and `SetTile`.

## 2026-10-27 — Phase 3: DirectSound mixer; the game runs to the title screen with music

- **`tools/loader/xdk_abi.py`** replaces `d3d_abi.py`: any XBE section (`python tools/loader/xdk_abi.py DSOUND`), read from the XBE header, following `jmp` stubs to their body (that also filled the 3 blank rows of `config/d3d_abi.csv`). `config/dsound_abi.csv`: the 53 DSOUND functions the engine and ADX call, all stdcall.
- **XDK 4134 DirectSound differences:** speaker routing is a mix-bin **mask** (DSBUFFERDESC field 4, `SetMixBins(DWORD)`), not 4831's DSMIXBINS pointer; buffers have `SetLoopRegion`; no streams or file media objects are used. ADX's buffer description (0x141E50): size 0x18, flags 0x400A0, 16-bit PCM 44.1 kHz stereo, mask 0. 0x19EF7C/0x19EF81 only return 0 (left as original); 0x19EFE3 takes DirectSound's internal lock (patched to a no-op).
- **`loader/core/audio/dsound.c`** (from ReWhacked's mixer): formats, Xbox ADPCM decoder, voices, buffers (create, lock/unlock, play/stop, position, frequency, volume, headroom, loop region, mask), the 48 kHz mixer with ReWhacked's limiter, XAudio2 output, `REJET_AUDIODUMP`/`REJET_NOAUDIO`/`REJET_VOLUME`. 3D positioning, listener, effects (`GetEffectData` returns zeros, `SetEffectData`), envelopes, filters and LFOs are typed no-ops. `[Audio] Volume`, `MuteInBackground` in `rejet.ini`.
- **Kernel/XAPI:** `NtUserIoApcDispatcher` (ordinal 232) implemented: XAPI passes it as the APC routine of overlapped reads (`ReadFileEx`), so Windows calls it; it calls the caller's completion routine with the error, byte count and OVERLAPPED. `GetThreadPriority` and `SetThreadPriorityBoost` go straight to the host (like ReWhacked's `SetThreadPriority`; the XAPI versions need `ObReferenceObjectByHandle`).
- **CRI ADX assumes one CPU (found with a new thread dump, below).** Its lock (0x13BB50) raises the caller to priority 15 and resumes a priority-2 spinner thread (0x13BC30) so that nothing at priority 1 or below runs; unlock (0x13BB90) suspends it again. Two consequences on a PC:
  1. **Every Xbox thread now runs on one host core** (`emu_thread.c`: the highest core of the process; `REJET_XBOXCPU=<n>` or `=all`), so Windows' priority scheduling stands in for the Xbox's. Host threads (window, D3D, mixer, XAudio2) use the other cores.
  2. **Threads are never created suspended on the host** (`kernel/ps.c`). ADX's spinner was created suspended, resumed, and suspended again while Windows was still starting it, so it sat suspended *holding the loader lock*: XAudio2's mastering voice took ~10 s to appear and `ExitProcess` hung until ADX resumed the spinner. Now the thread starts, reports from our code, and is suspended there (suspend count 1) if the Xbox asked for a suspended thread.
- The vblank wait (`d3d.c`) now sleeps on a per-thread high-resolution waitable timer instead of spinning with `Sleep(0)` (2.6 instead of 58 CPU-seconds in 20 s).
- **Diagnostics:** `loader.c` writes a thread dump (loader-lock owner, each thread's priority, instruction pointer as module+offset, XBE backtrace) on timeout and after `REJET_HANGDUMP=<seconds>`.
- **Run result (no picture yet: draws are still stubs):**
  - start-up completes; the game presents at a steady 60 Hz (frame N at vblank N) and exits cleanly;
  - it loads fonts, the sound DSP image, system sounds, the save area on `U:`, the title logo and stage 10; the Z: copy-on-read cache works (writes `name~`, renames);
  - with scripted presses (`REJET_INPUT='12:start,15:start,17:a,19:a,21:start,24:a'`) it loads Beat, Gum and Yoyo and opens `Z_ADX\BGM\title.adx`; ADX plays a looping 16-bit 44.1 kHz stereo buffer, and **the title music is audible**: the recorded mix (`REJET_AUDIODUMP=1`) is silent until 32 s, then RMS 1600 → 4200 as the track fades in, peak 0.6.

### Next
1. Render state: `SetRenderState_Simple` (NV2A methods, ReWhacked's mapping) and the `SetRenderState_*`/`SetTextureState_*` functions; viewport and transforms.
2. Textures (`tex.c`: swizzled, DXT and linear formats; the game uses DXT1/DXT2-3 (0x0C/0x0E), X8R8G8B8 and R5G6B5) and `SetTexture`.
3. Vertex programs (`vsh.c`; the game's programs have the same NV2A `0x....2078` header as Whacked!'s), register combiners (`psh.c`), streams, indices, and the draws, including 4134's immediate mode (`Begin`/`SetVertexData*`/`End`) and `SetTile`/`GetTile`.
4. Engine sound effects: the engine creates its ADPCM buffers with 0 bytes and fills them later (no plays seen yet); check once menus can be navigated with a picture.

## 2026-10-27 — Phase 3: rendering; the title screen and attract mode draw in 3D

- **D3D state in XDK 4134 (same model as Whacked!):** the engine writes D3D's state arrays inline and calls D3D only for the rest. Texture state `TextureState[4][32]` at **0x19E9A0** (4831 indices; TexCoordIndex at 0x19EA10 and ColorKeyColor at 0x19EA18 confirm it), dirty flags 0x19E998, render-state array 0x19EBA0, `D3D__IndexData` **0x19E994** (the engine computes DrawIndexedVertices' index pointer from it). `SetRenderState_Simple` passes the whole NV2A method word (count bits included, 0x0004035C), so only the low bits are mapped.
- `SetVertexShaderConstant(Register, pData, Count)` takes D3D register numbers and registers (it adds 0x60 itself: c0 is NV2A 96); 4831 had NV2A numbers and dword counts.
- **Ported from ReWhacked:** `vsh.c` (NV2A vertex programs → HLSL), `psh.c` (register combiners → HLSL), `tex.c` (swizzled, DXT, linear, volume, cube textures), `shadercache.c` (`%LOCALAPPDATA%\rejet\shadercache`), and in `d3d.c`: vertex/pixel shader creation and binding, constants, `prepare_draw`, NV2A render-state mapping, the 1-argument render states, texture-stage state from the array, viewport with scissor (split screen), transforms (kept for GetTransform, passed to the host for fixed-function draws), lights and materials, SetTexture, streams, indices, and the draws (`DrawVertices`, `DrawIndexedVertices`, `DrawVerticesUP`, `DrawIndexedVerticesUP`, quads → triangles, XYZRHW scaled to the render resolution). Screenshots: F12 → `Screenshots\`, `REJET_SHOTS=<frames>`; `REJET_DUMPVS=1` dumps programs and declarations. HD texture packs are stubbed (`hdtex.h`).
- **Vertex declarations:** JSRF uses `D3DVSDT_PBYTE4` (0x44) for vertex colours, which ReWhacked's parser didn't know (every program's declaration failed). `vsh_declaration` now maps the Xbox types with a D3D9 equivalent: FLOAT1-4, D3DCOLOR, PBYTE4 (UBYTE4N), SHORT2/4, NORMSHORT2/4; others are logged.
- **Result (1280x960):**
  - the SEGA logo and the anti-graffiti notice draw correctly (30 fps on those screens);
  - the **title screen draws in full 3D** (the city with characters, the JSRF logo and copyright) and the **attract mode** shows a cel-shaded skater with outlines, motion lines, "PLEASE PRESS START TO BEGIN" and the logo, at a full **60 fps** (600 frames in 605 vblanks, about 270,000 draws per 10 s);
  - 254 vertex programs created; no render-state method unmapped; no draws skipped; about 10% of draws untextured (to check).
- Still stubs: immediate mode (`Begin`/`SetVertexData2f`/`SetVertexData4f`/`End`, used by the engine at 0x151E4E, probably fades or overlays), render-to-texture (draws into other targets are skipped; none seen yet on these screens), `SetTile`/`GetTile`, gamma, the multisample/z-bias/line-width render states, `CopyRects`.

### Next
1. Immediate mode (Begin/SetVertexData/End) so fades and overlays draw; then render-to-texture (the engine's 512x512 and 128x128 R5G6B5 targets).
2. Play into a stage (scripted input) and fix what shows up; compare with xemu or real hardware screenshots where unsure.
3. Then Phase 4 enhancements (launcher, widescreen via renderer slot 31, modern camera).

## 2026-10-27 — Phase 3: immediate mode, render-to-texture; **playable in the Garage**

- **Immediate mode** (`Begin`/`SetVertexData2f`/`SetVertexData4f`/`End`): the engine draws full-screen fades (0x151DA0: a strip with diffuse colour and stencil) and debug text (0x1522B0) this way, with FVF 0x1C4 (XYZRHW, diffuse, specular, 1 texcoord). Registers are the Xbox D3DVSDE numbers (0 position, 2 normal, 3 diffuse, 4 specular, 9-12 texcoords); -1 sets the position and emits the vertex. `d3d.c` keeps the current register values, collects vertices, packs them in the current FVF's layout at `End` and draws them like `DrawVerticesUP`. With the fades drawn, the logo screens run at 60 fps instead of 30.
- **Render-to-texture:** each Xbox texture used as a target gets a host render-target texture at the render scale with its own D24S8 depth surface (found by data address; bound by `prepare_draw` wherever the game samples that texture, with texel scaling for linear formats). Clear, viewport/scissor, pre-transformed vertices and the 2D screen constant now use the current target's size and scale. **Not exercised yet:** no render target was set anywhere in the logos, title, attract mode, opening cutscene or Garage.
- **`tools/contact_sheet.py`**: a labelled contact sheet of `shot_NNNNN.bmp` files (standard library only), for checking scripted runs at a glance.
- **Playing (scripted input, 1280x960, 60 fps throughout, no errors):**
  - Start on the title screen starts a new game: the opening event in the **GG's Garage** (letterboxed 3D cutscene with speech bubbles: "This is the GG's Garage. Hey, where's our pizza?");
  - A advances the dialogue, then **gameplay**: Yoyo skates around the Garage with the HUD (health, spray cans, boost gauge), jumps, lands a "Method" trick that scores, and **grinds rails** with speed lines; the camera follows correctly;
  - script used: `REJET_INPUT` with Start at 36-42 s, A every 1.5 s from 45 s, then chained `ls_up`/`ls_left`/`ls_right` presses (0.2 s each) to hold the stick.
- **Known visual gaps:** no ground shadow under the characters, and the cel outlines look thin or missing; about 30 untextured draws per frame in the Garage (to check what they are); gamma ramps, tiling (`SetTile`/`GetTile`), z-bias, line width and multisample render states are still stubs; immediate mode with a vertex program isn't handled (not used so far).

### Next
1. Character shadows and outlines: find how the engine draws them (stencil, render target, or a texture pass) and what is missing.
2. Explore further by script (leave the Garage into Shibuya-cho) and fix what shows up.
3. Phase 4: a launcher and the enhancements (widescreen via renderer slot 31 and the camera angle at +0x74, modern camera, MSAA/anisotropy from ReWhacked).

## 2026-10-27 — Shadows and outlines: investigation (in progress, uncommitted)

- Added `REJET_DRAWLOG=<frame>` (per-draw shader, texture, blend, alpha test, depth, stencil, cull), a log of the first frame in which each vertex program counts stencil, and FrontFace recording (FrontFace is never called in play).
- **JSRF shadows are stencil shadow volumes:** volumes drawn twice (back faces INCRSAT, front faces DECRSAT, depth GREATEREQUAL, no colour), then a full-screen black quad at alpha 0.5 (immediate mode, FVF 0x1C4, stencil LESSEQUAL 1). Environment volumes use fixed-function FVF 0x42; vertex program 31 draws volumes too (seen only at frame ~2316, not in the Garage).
- Fixes so far: pre-transformed (XYZRHW) z is divided by the 24-bit depth scale (the quad was behind the scene); fixed-function stages with no texture read white (D3D9 gave alpha 0 and the quad vanished). With these, the quad covers the screen and the stencil marks the environment's shadow regions; volume geometry is in the right place (checked in wireframe).
- Host vsync is now off by default: with it on, Present waited two monitor refreshes and halved the frame rate in unattended runs.
- **Still open:** no visible shadow under the player in the Garage (no character volume drawn there: find how the character shadow is drawn); outlines (vertex program 29 inverted hull, untextured) not yet checked after the white-texture fix. `REJET_SHADOWDEBUG` (1/2/3) in d3d.c is a temporary debugging block to remove when done.

### 2026-10-27 — after the user's first play test (10 minutes, performs well)

- **Reported:** speech bubbles hidden behind the cutscene bars; boosting turns the screen grey and red; white instead of black cel outlines on some faces.
- **Empty texture stages, corrected:** a fixed-function stage with no texture whose operation reads the texture is now switched off (the colour passes through), instead of binding a white texture. White made the untextured outline hulls white; opaque black blacked out the cutscene sky strip (a 257-vertex untextured strip with vertex colours); D3D9's default made the shadow quad and sky vanish. "Switched off" fits all of them.
- **Pre-transformed z is 0..1 after all:** the earlier "depth-buffer units" scaling squeezed every 2D element to ~0 and hid the speech bubbles behind the letterbox bars; removed. (The shadow quad at z = 0.5 passes LEQUAL in front of nearly everything; it was never hidden by depth.)
- **CopyRects implemented** (GPU StretchRect from the back buffer or a render target into a render-target texture): the play test created the 512x512 and 128x128 targets, used by the boost effect; the copy was a stub. Not yet verified (the boost can't be reached by script yet).
- Verified by script: cutscene bubbles readable over the bars, Garage gameplay at 60 fps. Waiting on the user's retest of the boost and the outlines.

### 2026-10-27 — second play test: open issues for next session

- **Fixed and confirmed by the user:** speech bubbles over the cutscene bars.
- **Still broken: boost** (10 cans + B): the screen goes grey and red until the boost ends. The play log shows `CopyRects` is **never called**; the game renders into its two render textures itself (512x512 and 128x128, format 0x11 LIN_R5G6B5, at data 0x0D830000 / 0x0D9B0000; host 1024x1024 / 256x256) and draws with them. Suspects, in order: texcoord scaling when sampling a linear render target (we set 1/size; check the vertex program's texcoords and VSH_C_TEXSCALE), the per-target viewport/scissor/screen constants during the off-screen pass, `SetTile`/`GetTile` (still stubs; Xbox tiling of render-target memory), and R5G6B5 having no alpha. Next: `REJET_DRAWLOG` on a boost frame (needs a save near cans) and `REJET_SHOTS`.
- **New: map screen is solid white** (Start in the main area). Not investigated yet; check its draws with `REJET_DRAWLOG` (possibly a render target, a texture format, or the empty-stage rule).
- **Outlines:** the user didn't report white face outlines this time (the empty-stage rule fixed them, to confirm).
- **Saves:** the user will play manually to make a save past the training, so tests can start from it. Saves live in `%LOCALAPPDATA%\rejet\hdd\Partition1\UDATA\49470018\` (only TitleMeta/TitleImage/SaveImage there so far). Keep that folder; don't point test runs at a fresh `LOCALAPPDATA`.
- Play-session logs kept: `build\loader\loader_user_session.log` and `loader_user_session2.log` (git-ignored).

## 2026-10-28 — Testing tools; boost and map screen

- **Testing tools for manual play** (`docs/TESTING.md`): F12 screenshot, F11 bug capture (screen, every draw with its state, render targets as images, clears, the vertices of small draws, materials and lights, the Xbox render-state array), F10 log marker; the previous session's log is kept in `logs\`. F10 arrives as WM_SYSKEYDOWN (handled now).
- **Boost:** the user's capture showed the 512x512 render target held the right picture; the full-screen composite (fixed-function FVF 0x1C4, BLENDTEXTUREALPHA) used texel coordinates for the linear texture. Fixed-function draws now scale texcoords of linear / render-target stages on the CPU (`fix_ff_vertices`). User: the boost "looks much better" but darkened. The composite blends the new frame over the previous one (speed trails on the Xbox, per the user's reference video); with D3DSWAPEFFECT_DISCARD the previous frame was lost. The swap effect is now COPY. **To confirm by the user.**
- **Map screen fixed** (reproduced by script: Start in the Garage, `REJET_CAPTURE_AT`): it is drawn with fixed-function lighting and materials, which D3D applies lazily from its render-state array at 0x19EBA0 (XDK order: LIGHTING 92, SPECULARENABLE 93, LOCALVIEWER 94, COLORVERTEX 95, material sources 100-103, AMBIENT 105; fog start/end at 84/85 and max point size 64.0 at 113 confirm it). These are applied per fixed-function draw now. Lit draws without normals (the counter panel and icons) get D3D9's ambient-only black; the NV2A keeps the last normal, so they are drawn unlit with the material's fully lit colour as the texture factor. Matches the user's reference photo (the counter dot is orange on the Xbox too, checked by the user).
- **Seen, not a regression:** a large white shape covers the lower part of the screen in the intro fly-through (frame ~2400); same with the previous commit. To check against the original.

## 2026-10-28 — The ReJet menu (Phase 4 starts)

- **In-game ReJet menu** (`loader/core/ui/menu.c`), the user's choice over a ReWhacked-style launcher, built in-house (no outside libraries): F1 or Back + Start on any controller pauses the game (the game thread stays in Swap and the menu redraws over a frozen copy of the frame; music continues at 35%). JSRF-style look: GDI font atlas (Arial Black italic), lime/pink parallelograms, one texture, device state saved and restored with a state block. Pages: Resume, Report a bug, Display, Audio, Game, Controls, Quit. Controllers are read directly with XInput (d-pad/stick with repeat, A, B, Start); the keyboard through the window thread's messages (arrows, Enter, Esc, F1; typed text for the bug note). While the menu is open, and until its buttons are released, the game sees idle controllers; while Back is held, Start goes to the menu only.
- **Settings are saved** to `rejet.ini` on every change (`settings_save`). New: Fullscreen (borderless), Anisotropy, ShowFPS. Live: window size, full screen, texture filtering, FPS counter, volume, mute in background. On the next start: resolution, VSync, language. The PAL60 setting is gone: the console always reports 60 Hz.
- **Report a bug** writes the category and note into the next bug capture (`note.txt`). On-screen messages confirm F10 markers, F11 captures and F12 screenshots.
- ReJet is now **DPI aware** (sharp on scaled displays; the window size accounts for display scaling), and the bars around the picture are repainted black after a resize (full screen showed stale frames there).
- Verified by script (keys posted to the window, screen grabs): menu pages, settings saved, bug report capture with its note, live full screen and window size. Not verified: controller navigation (no controller on the test machine): the user's play test.
- **Boost, the user's capture with vertex data:** the composite is drawn at alpha 0x8C (55%) over a back buffer cleared to black, which is the darkening; the scene was drawn into the 128x128 target this frame while the composite samples the 512x512 one. Captures now log render-target switches and CopyRects, to see how the 512x512 target is filled. Swap effect COPY didn't help (to revert with MSAA).
- `docs/ENHANCEMENTS.md`: what's done and the candidate list.

### 2026-10-28 — Menu animations, logo, live resolution

- **Live resolution and VSync** (`change_display` in d3d.c): `ResetEx` with the new back-buffer size and presentation interval; D3D9Ex keeps textures, shaders and buffers, so only the device state ReJet set (render states through `rs()`, transforms, material, lights, the current target) is put back, and the render-target textures are recreated at the new scale. Verified by script: 1280x960 → 1440x1080 → 960x720 → 1280x960 from the menu, the game drawing normally afterwards.
- **Window size is now its own setting** (`WindowHeight` in rejet.ini, 4:3, fitted to the screen's work area), independent of the resolution: before, it was a percentage of the resolution, so the user saw the window grow while the picture stayed at the same internal resolution.
- **Menu animations:** slides in from the sides and out again on close (the frozen frame darkens and brightens with it), page changes stagger the rows in from the direction of travel, the selection bar glides between rows, changed values nudge, the page name drops in, diagonal stripes drift behind, messages slide in.
- **ReJet logo** (the user's art, `loader/res/rejet_logo.png`, built into rejet.dll as resource `REJET_LOGO`; a `rejet_logo.png` next to the exe overrides it): decoded with WIC, transparent edges trimmed, box-filtered into the font atlas at the drawn size, shown in the title strip, which now sizes itself to the longest page name.

### 2026-10-28 — Widescreen, cleaner 2D at high resolution

- **Widescreen (Hor+)**, a new Aspect setting (4:3 / 16:10 / 16:9 / 21:9), live. The game's projection fixes the horizontal field of view (m00 = 1, m11 = 1.333 for 4:3); ReJet divides m00 by k = render aspect / (4:3) in place as the matrix passes through SetTransform (the engine keeps it in its own memory and builds its vertex-program constants from it), recognising an already-patched matrix, and re-patches the remembered matrix on a display change. The 640x480 screen space is stretched over the wide back buffer, so 3D keeps its proportions with more visible at the sides; 2D (HUD, bubbles) stretches. Cutscene bars span the width. Resolution is now chosen by height, the width following the aspect; the window takes the aspect's shape. Verified at 1920x1080 in the Garage and a cutscene, and switching 16:9 -> 16:10 live.
- **Dark seams around 2D art** (the user's report): DXT1's transparent texels decode to black, so bilinear filtering above 640x480 blended black into the edges of alpha-blended art. DXT textures with transparency are now decoded to A8R8G8B8 at upload and their transparent texels take the average colour of their opaque neighbours (a few texels deep); alpha is unchanged. Opaque DXT1 stays compressed.
- **Coloured lines along text boxes** ("Please press Start", cyan): the art comes from atlases (that texture holds the press-start text above the cyan title-menu panel); above 640x480 a quad's outermost pixels sample half a texel past its edge. Draws by vertex programs whose texcoord 0 is a straight copy of an input (vsh.c records it, e.g. program 116: `mov oT0.xy, v2`) now get each quad's texture coordinates pulled in by half a texel (single quads and non-indexed quad batches; a copy is drawn). Verified: the two 1-pixel lines at the quad's top and bottom are gone. Captures log `inset:` lines.
- **Menu text artifacts:** glyphs leaned into their neighbours in the font atlas (italic overhang, filtering); cells now have margins and gaps. The menu's title strip, footer and stripes run to the screen edges on wide screens.

### 2026-10-28 — Alpha preparation: widescreen 2D and culling, first-run setup, project page

- **Widescreen 2D** (the user: dialogue text running out of its box, the game's menus misaligned): UI drawn in screen pixels stretched with the screen while UI drawn through the projection got Hor+. Now 2D keeps 4:3 proportions in the middle, where projected UI lands (`squeeze_2d`): pre-transformed vertices squeezed on the CPU, 2D vertex programs through c[197], fixed-function geometry under an orthographic projection through a narrowed host projection; draws spanning the whole width (fades, cutscene bars, boost and shadow overlays) stay stretched. Verified at 16:9: speech bubbles and text agree, the map screen's labels and counters line up, 4:3 unchanged.
- **Edge pop-in:** the renderer's SetProjection (vtable 0x1E6BA0 slot 31, 0x154A40, stdcall this/fov/near/far) derives the horizontal culling planes 0x26B740..4C (1/cos, -tan, 1/cos, tan of fov/2) from the 4:3 angle; it is hooked through its vtable entry (its only reference) and the planes are widened by k after it runs. Widening the angle itself instead was tried and rejected: the engine's screen-space vertical (0x26B7B0 = -aspect x focal) and the matrix (1 / (aspect x tan)) use the aspect factor in opposite ways, which moved speech bubbles behind the cutscene bars. The map screen shows labels it culled before. Pop-in during play still to be confirmed by the user.
- **First-run setup** (`loader/core/ui/setup.c`; the user's request for ReWhacked's launcher workflow): run without arguments, ReJet uses `[Game] Folder` from rejet.ini, else `Game\` next to the exe, else shows a setup window (GDI, the menu's style and logo; mouse, keyboard, controller): choose the disc image (XDVDFS reader in C: trimmed or full images, XGD1-3 partition offsets) or an extracted folder; Default.xbe is checked against the supported SHA-1; images are extracted to `Game\` with progress, free-space check and cancel. Verified from an empty folder with the user's image: 3505 files, 2.4 GB, the same file list as `tools/xiso.py`, identical default.xbe, the game then started. The ReJet menu's Game page shows the folder and can ask again at the next start. `build.bat` finds Visual Studio with vswhere.
- **README rewritten as the project page** (description, screenshots in `docs/images/`, features, getting started, controls, known issues, bug reports, building, how it works, credits). Not pushed anywhere.

### 2026-10-28 — Versions and release packages

- **Semantic versioning** (the user): `VERSION` (0.1.0, the first alpha); `tools/loader/gen_version.py` (run by build.bat) writes `version.gen.h` (git-ignored) with the version and the build string `<version>+<commit>[-dirty]`. Shown in the ReJet menu (bottom right), the startup message, the setup screen, the window title (version); written in the first line of `loader.log` (with the Windows build), in captures' `info.txt` and bug-report `note.txt`; and in the Windows version resources of both files (`loader/res/version.rc`).
- **Release packages:** `python tools/make_release.py` builds and writes `dist/ReJet-<version>/` and the zip (ReJetLoader.exe, rejet.dll, a player readme from `docs/release/README.txt`; anything else is refused), from a clean tree unless `--allow-dirty`. Tested from an empty folder: first-run setup from the user's image, then the game, with the version in the log and menu.

### 2026-10-28 — 0.2.0: alpha polish (the user's UX review)

- **Presentation:** window title "ReJet - Jet Set Radio Future" (no key list); a ReJet icon made from the logo's R on the menu's lime badge (`tools/art/make_icon.ps1` -> `loader/res/rejet.ico`, 16-256 px) for the exe, the game and the setup windows; the exe is now **ReJet.exe** (the user renamed it while testing); a start-up splash drawn by the menu renderer (logo on the lime band, moving stripe, version) from the first frame until the game has drawn on 10 frames in a row (min 1.5 s), fading into the SEGA logo; the welcome message waits for it. (A first measurement claimed 6.5 s of black at start-up; that sampled too sparsely and read the dark SEGA screen as blank. The real black gap is about a second.)
- **Setup screen text** rewritten in a friendlier voice, errors included (PAL release named as "the European (PAL) Xbox release").
- **Display page:** "Internal resolution"; plainer help lines; VSync explained by tearing vs responsiveness; Window size greyed and skipped while full screen is on.
- **Texture filtering verified:** 16x shows the Garage floor's tile grid sharply into the distance where "Original" blurs it; the effect is mostly on surfaces at a shallow angle. It is not anti-aliasing (MSAA is planned).
- **Controller button icons:** drawn into the menu's atlas at its scale (circle, pill and d-pad shapes with smooth edges, tinted: A/B/X/Y in Xbox colours, LB/RB/LT/RT pills, Menu and View symbols), used in the hint bar when a controller is connected (keyboard keys otherwise; `REJET_PAD_ICONS=1` forces them for tests) and on the Controls page next to the keyboard keys.
- **High frame rate:** investigated and written up in `docs/HIGH_FRAME_RATE.md` (logic is frame-locked; a smooth-motion mode would mean interpolating draws between 60 Hz updates; recommended later as an experimental spike).
- `make_release.py` assembles packages in `dist/.stage` and only refreshes the program files in `dist/ReJet-<version>/`, which may be a test install with game files and settings (the old version deleted that folder first).

### 2026-10-28 — 0.2.1: licence, public-repo check, README

- **Licence: GPL-3.0** (the user's choice): the official text from gnu.org as `LICENSE` (SHA-256 3972dc97...b36986, the standard file); release zips carry it as `LICENSE.txt`.
- **Public-repo scan:** no personal paths, names or e-mail addresses in the 103 tracked files or the history (commit metadata aside: the author name, for the user to decide on); no game data (generated files and config hold addresses, hashes and metadata only). The supplied logo copy in the root is git-ignored.
- **README rewritten** in a conversational voice: what ReJet is, screenshots, requirements, which game version (the European PAL Xbox release only, checked automatically), getting started, controls, the ReJet menu, what's new, what's planned, known issues, bug reports, building, licence, credits.
- **Issue templates** (`.github/ISSUE_TEMPLATE/`): a bug-report form that walks people through Report a bug in the ReJet menu, then attaching the zipped capture and loader.log, with the ReJet version, category, PC and an own-copy check; an idea form; blank issues off. (The user lifted the `.github/` edit rule in `.claude/settings.json` for this.)

### 2026-10-29 — Alpha 2, phase 1: performance baseline and fixes

Plan for the next alpha in `docs/ROADMAP.md` (baseline and release gate, then anti-aliasing and presentation, then the menu).

- **Recording tools:** `REJET_PERFLOG=1` (a CSV row per frame, plus per-thread CPU in slow frames and a fixed-work probe of the core's speed), `tools/perf_report.py`, and `REJET_PROFILE=1` (`loader/core/profile.c`, a sampling profiler of the game thread). rejet.dll now has a PDB (`/PDBALTPATH:%_PDB%`: only the file name is embedded, no build path).
- **Baseline (the user's 9-minute session, 2560x1440 full screen, 240 Hz display):** 19 stutters a minute (frames on screen for two vblanks or more) and 3 loading stalls of 0.2-0.45 s.
- **Causes found:** (1) frames that finished a fraction of a millisecond after their vblank waited a whole extra one; in those frames the core ran 2-3x slower (the probe: 77 instead of 33 us), from CPU clock and power-state changes on a lightly loaded PC (Balanced power plan), not one core (same on cores 4 and 15) or ReJet's own threads. (2) Texture change checks took a third of each frame's CPU: a 64-bit hash (`_allmul` calls in a 32-bit build) over every texture every frame. (3) Texture uploads: dynamic video-memory textures cost the driver 2-3 ms each to create and lock, and swizzled textures were copied a texel at a time with the address worked out bit by bit.
- **Fixes:** Swap keeps a steady cadence: a frame late by less than a vblank is shown at once and the next is due at the following vblank (`wait_swap`), so lateness costs no frame; a 32-bit quick hash for the per-frame check (the 64-bit one stays as the HD-texture name); uploads through a system-memory staging texture and `UpdateTexture` into static textures; per-axis swizzle tables; the colour bleed without divisions; the overrides folder checked once instead of on every file open; host threads kept off the Xbox core and its hyperthread sibling (CPU sets); no EcoQoS power throttling.
- **Result (scripted Garage route, 2.8 min):** 1-3 stutters a minute (from 19), time on screen per frame p99.9 18.7-22 ms (from 33.5), work per frame median 3.8 ms (from 4.6), the loading stall 0.28 s (from 0.46). Needs the user's play session to confirm.
- **Also:** `SetRenderState_ZBias` implemented (the likely cause of sprayed graffiti not showing, to test); the start-up hint stays 8 s and shows the Back and Start button icons with a controller connected; the window's title-bar icon (loaded from rejet.dll: the exe's resources are overwritten by the XBE image).
- **The user's play session after the fixes (2.8 min, same settings):** 9 frames on screen for over 1.5 vblanks, of which 3 were loading and 2 the user's own F11 captures, so about 1.4 gameplay stutters a minute (from 19); on-screen p99.9 24.1 ms (from 33.5). Graffiti still doesn't show (see KNOWN_BUGS).

### 2026-10-29 — Sprayed graffiti now shows

- **Cause:** pixel-shader (register combiner) constants. On the Xbox, `SetPixelShader` loads the definition's own constants into the GPU every time (0x19A6A0 pushes method 0x0A60 with PSConstant0/1 and copies the 57 definition dwords into the render-state array), and `SetPixelShaderConstant(reg)` then overwrites only the stages whose C0/C1/final-combiner mapping names that register. ReJet instead used its saved register for every mapped stage, even registers the game never sets. The graffiti layer (vertex program 125 + combiner 8, the 1024x1024 tag sheet that the game builds in `Z:\Media\Mark\DEFAULT\JSRF_TEXS*.JTX`) blends four samples of the sheet with weights from dot products against c0, c2 and c5; its stage 2 is mapped to register 2, which the game never sets, and the others to registers the game sets to zero, so every weight was zero and every tag fully transparent.
- **Fix:** `g_ps_live` in d3d.c holds the active shader's 18 constants: reset from the definition on `SetPixelShader` (`psh_constants` with no user registers) and patched by `SetPixelShaderConstant` through the mappings (`psh_set_constant`). Confirmed by the user in play; the scripted route renders as before. Other combiner effects with unset mapped registers may look different (more correct) now.
- **Ruled out on the way:** depth bias (ZBias, now implemented anyway; the game sets 0), CPU writes into textures (none, with every word checked), multi-texture decals, render-to-texture, the graffiti cache files (valid), vertex program 125's inputs and translation (worked through by hand with captured constants and vertices).
- **Debugging tools added:** captures now list every texture stage, each vertex program's declaration and constants c96-c135, each combiner's mappings and final constants, `SetPixelShaderConstant` calls, and the first 8 vertices of every draw; `REJET_DUMPHLSL`, `REJET_TEXFULL`; each unapplied render state is named in the log.

### 2026-10-29 — Alpha 2, phase 1b: the release gate

- **`tools/release_check.py`** (run by `make_release.py`, which refuses to package if it fails): builds, runs the unit tests, then a 175 s scripted route (logos, title, new game, opening cutscene, Garage) with fixed settings, and fails on a crash or fatal fault, a hang, not reaching 3D gameplay, an unimplemented D3D function or render state not listed in `tests/baseline_unimplemented.txt`, or performance worse than this machine's baseline (`tests/local/perf_baseline.json`, git-ignored; `--update-baseline`).
- **Unit tests** (`rejet_tests.exe`, `tests/`): texture conversion, pixel shader constants, widescreen maths, disc images, settings; each pinned to a real or costly bug (tests/README.md). Synthetic inputs only. Pure code was moved out to make it testable: `d3d/texconv.c` (from tex.c), `widescreen.c` (from d3d.c), `iso.c` (from ui/setup.c).
- **Verified that the checks bite:** reintroducing the widescreen compounding bug failed 3 checks; breaking the constant mapping failed 21; 3 ms of extra work per frame failed the performance check (median 6.7 ms against a limit of 6.1).
- **Limits:** run-to-run noise is large (median work 3.8 to 4.9 ms on the same build, Balanced power plan), so the tolerances are 25-30% and small regressions pass. Screenshot comparison and shader-translator tests are not done yet (ROADMAP.md).
- **Manual checklist** for what automation can't judge: docs/TESTING.md.

### 2026-10-29 — Alpha 2, phase 2: anti-aliasing (MSAA)

- **Anti-aliasing** setting (`[Display] Antialiasing` = 1 off, the default, or 2, 4, 8; the ReJet menu's Display page, applied live through the device reset). With it on, the game's back buffer and depth are a multisampled colour and depth surface (`msaa_setup` in d3d.c), resolved into the device's back buffer at Swap (before screenshots, captures, the menu and Present) and before the game copies the screen (CopyRects, the boost effect). The sample count steps down to what the graphics card supports. Render-to-texture targets stay single-sampled.
- **Checked:** the same scripted frame off and at 4x: stair-stepped outlines become smooth; the attract mode's frame-blended speed trails still work (the multisampled back buffer keeps its contents like the COPY swap effect did). Cost on the development PC (RTX 4070 Ti, 2560x1440): none measurable at 4x or 8x (60 fps, CPU work per frame unchanged). Release check passes with it off.
- **Menu fix (the user's report):** with anti-aliasing on, the ReJet menu's background stripes turned solid and saturated. `draw_frozen` (ui/menu.c) drew the frozen game frame into the current render target, which with MSAA is the game's multisampled surface, not the back buffer; the frozen frame never reached the screen and the menu's translucent layers piled up frame after frame. It now targets the back buffer like the rest of the menu (checked: the stripes stay faint after seconds open at 4x).

### 2026-10-29 — Alpha 2, phase 2: frame pacing on the display

- **Why:** ReJet's fixed 60 Hz clock drifts against the monitor's own refresh (often 59.94 Hz), so a 60 Hz display showed one frame twice and skipped the next every few seconds, and a 240 Hz one held frames for 3 or 5 refreshes instead of 4.
- **Now** (`pacing_sync` in d3d.c): twice a second ReJet reads the compositor's refresh period and last vblank (`DwmGetCompositionTimingInfo`). When the refresh is a whole multiple of 60 Hz (within 0.3 Hz), the vblank grid runs at the display's rate (every k-th refresh) and in its phase, each frame due half a refresh before a display vblank; the phase is nudged at most 0.2 ms a frame, and a new period keeps the vblank count continuous (the game and CRI ADX count vblanks). The grid is now fractional (`g_vb_start`, `g_vb_period`). Other rates (144, 165 Hz) keep the 60 Hz grid. `REJET_PACING=60` forces it.
- **Checked** on the development PC's 240 Hz display: locks at once ("239.987 Hz, every 4 refreshes"), phase error about 0.002 ms after a minute. No cost: the same build with pacing off and on measured the same (median work 5.01 ms both). The phase within the refresh made no measurable difference either (0.1, 0.5 and 0.9 of a refresh tried). Not yet checked on a 60 Hz display, or for audio over a long session at 59.94 Hz.

### 2026-10-29 — Alpha 2, phase 2: Alt+Enter

- **Alt+Enter** switches full screen (borderless) on and off from the keyboard, saved like the menu's setting; the game no longer sees that Enter as Start.

### 2026-10-29 — Alpha 2, phase 2: HUD at the edges (parked), seam fix, warning skip, debugging tools

- **HUD at the screen edges: parked.** HUD draws can be told apart by the game code above them: every HUD piece is drawn under the HUD layer (return address 0x1367B on the stack), and menus, the map, character select and speech bubbles under another (0x1269B / 0x1386F), from captures of each. Squeezing the HUD around the right edge worked for the screen-space pieces, but the game also draws HUD pieces as orthographic and perspective 3D (the spray can), through 3D vertex programs (the icon by the can count), and the trick display partly through the shared sprite list (no different from cutscene text), so each way needed its own fix and centre pieces stretched. ReJet's own HUD is the better path (docs/ENHANCEMENTS.md); the experiment's code was removed in 0.4.0, after a shifted defaults list had switched it on in fresh installs.
- **Fix: a seam along the cutscene bars with anti-aliasing on.** Screen-space quads with edges on pixel boundaries (where Direct3D 9 puts pixel centres) left the top row and left column half covered; with MSAA they move half a pixel up and left.
- **The graffiti warning can be skipped** with Start or A (any controller, or Enter/Space/Z), like the logos: ReJet recognises the warning's picture by its texture name (C2BC81234870958A, `tex_name`) and stops waiting for vblanks until it is gone, so the game's own frame-counted timer runs out at once. `REJET_SKIPWARNING=1` skips it without a press.
- **Debugging tools:** captures list each draw's game callers, texture name and, for 2D and HUD draws, the widescreen squeeze; `REJET_MEMDUMP` and `tools/memdiff.py` find game values from how they change between F10 markers (the can count: 0 -> 7 -> 6 matched; its address moves between sessions, so the cheat needs a pointer path, not done).


## 2026-10-29 to 10-30 — Alphas 3 to 5 (0.3.0, 0.4.2, 0.5.0)

Summarised from the old alpha plan when it became docs/ROADMAP.md (2026-12-07); the HUD work is written up in docs/HUD.md.

- **0.3.0 (alpha 3):** the alpha 2 plan as released: performance baseline and release gate, MSAA, frame pacing, Alt+Enter, and the Garage-style ReJet menu (design notes in docs/MENU_DESIGN.md), with first-run setup, the start-up hint, the icon, real controls and the pointer hidden in play.
- **0.4.2 (alpha 4):** the ReJet HUD (menu: HUD Classic / ReJet): health, cans and the boost sign, speed meter, score, trick combos, "N TRICKS", tags done / total, the race timer, and one centred "GET No. N" for a graffiti soul in place of the game's 3D title (0xFBD40) and popup (0x1054D0). The spray / tag gauge (0x107300) stays the game's: it's drawn in the 3D scene and scales cleanly (user).
- **0.5.0 (alpha 5, "a good long play"):**
  - Screens that didn't fit widescreen (the loading screen, character select, the pause menu with the map) are 3D sets built for 4:3. Their frames are now the original 4:3 picture stretched to fill (the user's choice), recognised by their code on the stack when they set the camera (the menu block 0x110000-0x11FFFF; Now Loading's FUN_00066D10). The start-up intro fly-through comes from the same code and is stretched too.
  - Boosting looked slow: not a cost (every frame on time). The boost picture changed only every other frame (the scene alternates between two render targets) and ghosted over the last one. Fixed behind Display > Boost trails, off by default (docs/ENHANCEMENTS.md).
  - Also fixed: character select's scenery floating (fixed-function draws ignored a partial viewport), and camera jerks in gameplay (the menu check matched stale stack values).
  - The game is extracted once to `%LOCALAPPDATA%\rejet\Game`, beside the saves, so new versions skip setup.

## 2026-11-01 — 0.5.1: first-time setup on a fresh PC

- **Reported** (a tester's first install of 0.5.0): choosing the disc image said there wasn't enough space with about 100 GB free; extracting by hand and choosing the folder worked.
- **Cause:** setup checked free space on `%LOCALAPPDATA%\rejet\Game` before creating it. On a PC that has never run ReJet, neither that folder nor `rejet` exists, `GetDiskFreeSpaceExW` fails for a missing folder, and the free space stayed 0. Never seen here because this PC already has `rejet` (the saves), and the gate extracted into a folder that existed.
- **Fix:** create the folders first; if the space still can't be measured, log it and extract anyway (a full disk fails clearly while writing). The message names the folder.
- **Test:** the gate's setup step now extracts into `tmp\rejet\Game`, two missing levels like a fresh PC. Checked by hand: 3505 files (2406 MB) extracted, the game boots.

## 2026-12-06 — Steam Deck (issue 2), recommended settings

- **Reported** (issue 2, a Steam Deck through Proton): freezes with the music still playing (once after beating Hayashi, as the DJ K cutscene starts), frame rate dipping to 40, a crash on every quit, and crackling background music (seen on the user's own Deck).
- **Diagnostics:** the log names Wine/Proton and a Steam Deck (`platform.c`); a freeze watchdog writes every thread's position when no frame comes for 5 s; quitting ends the process with `TerminateProcess` (`loader_exit`), since `ExitProcess` unloaded DLLs under the running game thread on Proton.
- **Frame rate:** measured on the Deck over the same scripted route: 0.5.1 42.0 fps (777 stutters a minute); this build with 0.5.1's 1280x960 window 42.3; with the Deck's own 1280x800 full screen 59.8 (1.1 a minute). A window taller than the screen was the whole cost; keeping host threads off the Xbox core by hard affinity under Wine made no difference (kept, cheap).
- **Freeze:** CRI ADX's lock is made of thread priorities (`audio/adx_lock.c`), which Linux doesn't enforce. Three Deck freeze dumps, three causes: two threads inside at once (the original; the game thread looped in 0x144260 "unlock while my priority is 15"); a first real lock that ignored other threads' unlocks (ruled out by the next dump); and a holder waiting (the vblank thread asleep for a vblank holding it). Under Wine the lock is now real, keeps the original's count, and is released around every Xbox thread wait, which is how the priority lock behaved. Its spinner never runs, which ended the crackle (it took the shared core from the music decoder). Verified on the Deck through the whole DJ K cutscene. Windows keeps the original (`REJET_ADXLOCK=1` tries it).
- **Recommended settings on a first start** (`settings_recommended`): full screen at the display's resolution and shape, ReJet HUD, 16x filtering, 4x MSAA, Windows' language; a Deck gets 1280x800, no MSAA, 2x filtering and a "Steam Deck detected" message. Display > Use recommended / original settings; a "native" resolution entry.
- **Released as 0.6.0 (alpha 6: Steam Deck compatibility).** The HUD and release-check backlog moved to alpha 7 (docs/ROADMAP.md).

## 2026-12-07 — Issue 3: the Garage's Graffiti and System pages

- **Reported** (issue 3, a Steam Deck; reproduced on PC): in widescreen the Graffiti and System pages showed as a 4:3 panel with black sides, and the hovered icon turned all cyan (or all black after moving off).
- **Size:** those pages set their camera from FUN_00120880 and FUN_00120B50, just past the menu block, so they were widened like gameplay. They're now stretched like the other front-end screens (`ws_is_menu_code`, test `menu_code`).
- **Icons:** each icon is three flat layers, black art in front of a coloured tile in front of a black backing, under 2 depth steps apart at that camera distance (captures now list each draw's model-space z range and the vertex-program constants that changed). Our vertex-program epilogue divided depth by w in the shader and multiplied it back for Direct3D 9, rounding twice; that flipped whole layers. Programs with the XDK epilogue now give the clip-space depth to the GPU, which divides once (`vsh.c`, test `xdk_depth_one_divide`; `REJET_XDKDEPTH=0` goes back). Checked by the user: every icon right, hovered or not, and no new flicker in a stage.
- **Found on the way:** the graffiti editor's canvas is invisible below size L (docs/KNOWN_BUGS.md); alpha 7 gets a full walk through the graffiti area and a look at camera clipping.
- **Steam Deck:** checked on the user's Deck: the page size is right and two of the three Graffiti icons hold, but the middle one still loses its picture while hovered (Proton/DXVK rounds differently). Released anyway (user): the proper fix, precise depth, is in alpha 7.
- **Released as 0.6.1** (a patch to alpha 6), from `hotfix/0.6.1` off main.

## 2026-12-12 — Issue 4: a freeze on Windows

- **Reported** (issue 4, a Windows 11 PC with an AMD card): the game froze in Shibuya Terminal after about 33 minutes, the music still playing, the ReJet menu unreachable.
- **Freeze dump:** the same as issue 2 on the Deck: the game thread at priority 15 looping in 0x144260 ("unlock while my priority is 15"), called from an ADX path at 0x141230, and CRI ADX's priority-2 spinner (0x13BC30) running, which it does only while its lock counts as held. Windows mostly enforces the priorities that lock relies on, but it briefly boosts threads that have been starved for a few seconds, which can let a second thread in; the count and saved priority then mix up as on Linux.
- **Fix:** ReJet's real lock (`audio/adx_lock.c`, used under Proton since 0.6.0) is now the default on Windows too. It can be turned off without a new build: `[Audio] AudioLock=0` in `rejet.ini` (read, never written), or `REJET_ADXLOCK=0`, which wins over the ini (`adx_lock_choose`, test `on_by_default_with_a_way_back`). The log says which lock is in use, and with the real lock the freeze dump now names its holder on Windows too.
- **Kept if testers confirm** (user): if the freezes continue, revert the commit or ship `AudioLock=0` as the default.

## 2026-12-13 — Alpha 7: refactor, the ReJet HUD, the graffiti canvas

- **Refactor** (no change in behaviour; unit tests, a play-check of F9 to F12 and the release gate pass): every `REJET_*` switch is read through `env.c`, and the screenshots, markers and bug captures moved from `d3d.c` into `d3d/capture.c`. `d3d.h` declares what the renderer offers the rest of the loader.
- **The ReJet HUD** is the new default ("Velocity" design); the earlier one is now *Refined* (docs/HUD.md).
- **Graffiti editor canvas invisible below size L** (found 2026-12-07): the editor draws its canvas into a 128x128 render target at sizes SS to M (512x512 at L and XL), then lays it on the wall with a 3D quad. Boost trails off took every 128x128 target for the boost's small one: drawing into it went through the 512x512 target, and any draw sampling it onto the screen was skipped as the boost's blur overlay. Captures showed the paint in the target and the quad on screen at the same depth as size L's. Now only while a boost is on (`boost_small_target`, d3d/boost.c; test `boost targets`); the editor never runs during one. Checked in play by the user: SS to M show the canvas, and the boost looks as before.
- **Captures** now give each 3D fixed-function draw's first vertices on screen (game pixels) and their depth, which ruled out the canvas being hidden behind the wall.
- **Graffiti walk-through** (alpha 7 item 2, the user): every size, every tool, saving and spraying the result in play work. One bug: the stamp tool's preview stayed on the first stamp while the D-pad changed the stamp. The preview is a fixed-function draw that picks its stamp from a sheet with a texture matrix, and ReJet turned texture transforms off for every draw (right for vertex programs, which transform their own coordinates). Fixed-function draws now use the game's flags (`xbox_texture_transform`, d3d/xstate.c, with the stage-state mappers moved there; test `texture-stage state`). Captures give each draw's transform flags. Checked in play by the user.
- **Area objectives in the ReJet HUD** (alpha 7, the user's idea): the centre banner is text from the mission files, five languages each, typed out by the message window. The ReJet HUD leaves it out and types the same line, in the player's language, on a strip under the area name until the next mission loads (`hudkit_message_text`, tests in "HUD (Velocity)"; Latin-1 added to the small HUD font). Found with a new research switch, `REJET_TEXTLOG`, that logs every string the game prints and the code that printed it. Checked in play by the user (Dogenzaka to Shibuya Terminal); still to check that a completed objective goes away when no new one follows.
- **HUD polish** (the user, play-checked at 2560x1440 and the Steam Deck's 1280x800): the tags counter has ReJet's own tag marker (a ring over a stepped arrow, a nod to the game's 3D marker, drawn from scratch) and no word after the count; all cyan when the area is done. The paint row is 85% of its first size, tucked under the health bar, with a small BOOST READY plate under the arrows only when a boost is ready. Outlined lettering is drawn at 12 points around a circle (4 left notched diagonals).
- **Words sized to digits:** GDI's capital height (`otmsCapEmHeight`) is half the em for every face, so scaled words came out 1.4x too big (BOOST READY overflowed its plate); it's now measured from H's outline (`ui/fontmetrics.c`, test group "font metrics").
- **Objective vs announcements:** the centre banner also announces a character joining you, which the HUD took for the objective and hid. A banner is now the objective only if its text starts a string of the mission's `.bin` (the game opens the `.dat` next, which has no text), decided once 5 letters are typed. While a talk box (the DJ's call) shows, the area and objective strips slide out of its way.
- **Debug menu** (the user's idea, play-checked): LB, RB, LB, RB, Y (or typing `rejet`) in the ReJet menu unlocks a Debug page. **Area / Go to area** jumps to any of the city's 18 areas (found from the mission files: an area's missions share its data, so their `.dat` files share a size), **Mission** to any mission, **Area info** shows the stage, mission and flow state and why a jump is waiting, **Cancel jump** drops one. The jump sets the game-flow object's next mission and its exit state (95), as an area exit does (`flow.c`). It waits until a story mission is in play (jumping from the title, mission 0090, froze the game). Some missions can't be jumped to cold: 0252 crashed loading after a jump from the Garage. Once a debug tool is used, saving is refused (the game says it couldn't save) until ReJet closes; nothing is stored, so a restart saves normally (both play-checked).
- **Every area named** with the jump: 18 stages (list in ROADMAP); the four longest names show in full in the entry intro and shortened on the strip that stays.
- **Strips out of a talk box's way, at any width:** the area and objective strips slid a fixed distance, so a long one, or any on a widescreen (whose left edge is left of the canvas' 0), peeked out from behind a call; they now slide their own width past the screen's edge, and stay away through every phase of the box (a line starting, closing).

## 2026-12-13 — 0.7.1 (alpha 7 hotfix): two HUD bugs from the alpha 7 video

- **A long objective cut off at its wrap:** the game wraps a long banner line by typing `$n` and the next line's position where the mission file has a space, so the typed text stopped matching the file, the ReJet strip froze at the wrap and the game's own banner finished the line. The match now treats the wrap as that space. Tests: 14 new checks in the HUD group (invented text), which fail without the fix. The odd English ("Trace Combo as the same way as he did without falling down.") is the PAL disc's own text, byte for byte.
- **Tag counter flicking in the police fight:** spraying the police shows the game's "N/M" tag popup counting them, and ReJet took its numbers for the area's, so the counter flicked between the area's 35/35 and the fight's 6/21. The popup now updates the counter only when its total is the area's (`hudkit_tag_popup_is_area`). Tests: 4 new checks, 3 of which fail with the old behaviour.
- Both play-checked by the user (the combo challenge and the police fight in Shibuya Terminal), released as 0.7.1.

## 2026-12-14 — Alpha 8: a picture that doesn't fill the screen (issue 5)

- When the picture doesn't fill the window (16:9 or 4:3 on the Deck's 16:10 screen, 21:9 or 4:3 on a 16:9 monitor), Present now shows a window-sized frame: an additional swap chain the size of the window, cleared black, with the game's back buffer copied into its middle (linear filter). Before, it presented the render-sized back buffer with a destination rectangle, which ran in slow motion under Proton, and the bars were painted with GDI, which never reached DXVK's swap chain, so they kept old screens. When the picture fills the window, the old path is unchanged. If the swap chain can't be made, it falls back to the rectangle and logs it. The swap chain is released before ResetEx.
- The fit maths moved to `ws_fit` (widescreen.c) with tests: Deck 16:9 and 4:3, 16:10 scaled, 16:9 on 16:9, 16:9 on an ultrawide, minimised. Three checks fail with the old behaviour (always the rectangle).
- Play-checked on PC (user): 21:9, 16:10 and 4:3 at 2560x1440 with 8x anti-aliasing: black bars, the ReJet menu, boost trails and F12 fine; 600 frames in 600 refreshes. Checked on the Deck (user, Proton 11.0): 4:3, 21:9 and 16:9 at 720p all took the window-sized frame, the bars stayed black, and 16:9 1280x720 held 600 frames in 600 refreshes down Dogenzaka Hill (anti-aliasing off in that run; the original report's slowdown came from 16:9 alone).

## 2026-12-14 — Alpha 8: the versus setup screen in widescreen

- In widescreen, the versus setup screen (mode, mission, entry, stage, team) had its full-screen frame stretched but its text, icon tiles and the half-transparent boxes that dim the panels not reached yet squeezed to 4:3 in the middle, so the boxes covered the icons. At 4:3 it was fine (user).
- Menus are recognised by the code that sets their camera (ws_is_menu_code), but this screen sets none of its own: the cameras in its frames come from shared code (0x135BF7, 0x137E71; a capture now lists who set each projection). Its code, 0x1383D0-0x13B010 (FUN_0013ADE0, FUN_0013ACE0 and the panels they draw; nothing outside calls into it), is now `ws_is_flat_menu_code`, and a 2D draw that would be squeezed is stretched instead when one of its nearest three game-code callers is in it (d3d.c, drawn_by_flat_menu). Tests: 7 checks, 3 fail without it.
- Play-checked (user): the setup screen lines up in widescreen. A practice race (City Rush) then showed the ReJet HUD issues listed under alpha 8 item 2 in ROADMAP.

## 2026-12-14 — Alpha 8: the ReJet HUD in races

- A practice race showed the area banner over the race's position, the game's old lap and position, and no item slot: ReJet had hidden the game's slot along with the rest of the HUD it redraws.
- The area banner now hides while a race timer shows (`hudkit_area_strip_shown`). The ReJet HUD draws the race position (yellow, with ST/ND/RD/TH) and a LAP strip with pips top left, and an item tile under the paint row with the game's spin; the game's lap, position and slot are hidden (docs/HUD.md has their nodes and the item numbers). New pictograms: test tube and a can with "x1" (ComfyUI, user's pick).
- Showing the game's item slot brought back the picture flicking between full width and 4:3: stale menu-code addresses on ReJet's own stack while it drew a game HUD piece made it look like a menu. Menu code no longer counts while a HUD piece draws (`ws_counts_as_menu`).
- Tests: area strip, item slot, item icon, ordinals, HUD piece cameras; each fails without its fix. Play-checked (user): position from 1ST, lap 1 to 3, items matched against the Classic HUD (item 1 still unseen).

## 2026-12-14 — Alpha 8: split screen in widescreen

- Two-player versus in widescreen: the Classic HUD looked half widescreen, half 4:3 (user). 2D kept at 4:3 proportions was squeezed around the whole screen's centre, so the right player's HUD was pulled toward the middle. Each viewport's 2D is now squeezed around its own centre and clipped to its own middle 4:3 (`ws_2d_pivot`, `ws_2d_band`; the 2D vertex-program epilogue takes the pivot in c[197].y); 2D spanning a whole viewport stays stretched. Tests fail with the old centre.
- The ReJet HUDs only know player 1, so split screen falls back to Classic (`hud_style_now`, `d3d_split_screen`) until the split-screen ReJet HUD (now in alpha 8, ROADMAP).
- In split screen the game walks each player's HUD tree through the single-player walker in turn (the race position alternates 1, 2 within a frame); the per-viewport walkers' slots are empty for most pieces.
- Play-checked (user): the Classic HUD lines up in both halves.

## 2026-12-14 — Alpha 8: the ReJet HUD in split screen

- Each player now has their own ReJet HUD in their half, at 80% size: their values come from their own walk of the HUD tree, told apart by the viewport the game set (`hudkit_hud_slot`). A tree the game also walks over the whole screen is kept apart (player 1's cans and health had shown in player 2's half). The race time sits under each player's lap strip, as the centre timer covered player 2's lap.
- Player 1's item slot is drawn only through a deferred 3D list outside the HUD walk (0x5F0D0, 0x1080A0, 0x46EF0), so it showed the game's icon. Draws whose nearest real callers include the slot are dropped while the ReJet HUD is on (`drawn_by_item_slot`, return addresses only), and a player whose slot isn't seen gets their item from stat 0xC with ReJet's own spin (`hudkit_item_from_stat`).
- The versus "can x20" icon is the game's boost-ready icon (item 0, play-checked by the user): ReJet's arrows and BOOST READY show it, no tile. The can x20 pictogram (ComfyUI, edited from the x1 can, user's pick) is a frame of the spin.
- Bug captures also save `screen_hud.bmp`, the screen with the ReJet HUD on it (user: F1 captures should show the HUD).
- Tests: viewport players, the shared slot, the item slot's code range, items from the stat; each fails without its fix. Play-checked (user): both halves, timers, items.

## 2026-12-14 — Alpha 8: the 4:3 flicker in Flag

- In Flag (versus and practice) the picture flicked between widescreen and 4:3 every few seconds (user): menu-code values on the stack within the nearest callers made gameplay's camera look like a menu screen's. Most were not return addresses at all; the rest were return addresses left over from finished calls (0x11E4C7, after a call to the getter 0x67B40).
- Menu detection now takes only return addresses (`ws_after_call`), and each must come from a call into the function holding the next one down (`ws_call_links`). Versus Flag went from about 20 hits a match to none; practice Flag has 2 left in about 40 s, through calls via a pointer (KNOWN_BUGS). Menus, Now Loading and Garage pages are still found.
- Tests: return addresses and linked calls, each failing without its fix. Play-checked (user): versus and practice Flag, single player. The split-screen ReJet HUD entry leaves KNOWN_BUGS (done earlier today).

## 2026-12-14 — Alpha 8: less building pop-in

- Issue 6: groups of buildings appear at once. FUN_0006B1C0 (this 0x212408, the camera's position) takes the first zone whose volume and one of its sub-volumes hold the camera (FUN_0004AE80: (plane point - p) . outward normal >= 0 for all six planes) and sets that zone's scenery groups in the mask at 0x212410. Zones are 0x154 bytes: the volume (6 points, 6 normals), sub-volumes at +0x90/+0x94, group ids at +0x98/+0x9C.
- New setting, Display > Draw distance (Original, Nearby, Far): the 11 calls to the picker are pointed at ReJet's, which runs the game's pick unchanged, then adds the groups of the 3 or 6 nearest zones. A first try grew each zone by a margin from its size; plane points gave tiny sizes, so nothing was added, and the normals had been read the wrong way round. The log checks ReJet's test against the game's pick (they match, bar moments in two overlapping zones).
- In Dogenzaka Hill Far draws 16 to 23 groups where the game draws 9 to 11; Nearby 13. Play-checked (user): the reported pop-in is gone on both; no misdrawn effects seen. Recommended: Nearby on PC, Original on the Deck until measured; Use original settings sets Original.
- Tests: the plane test, distances, nearest zones, the setting's defaults; each fails without its fix.

## 2026-12-14 — Alpha 8: items pop in later too

- Spray cans still popped in (user). Two captures (before and after they appeared) showed the item draw 0x44640 only in the second. It checks each item's zone group in the same mask (0x6B460) and its own range in FUN_00043EC0: the item's depth past 500 units hides it, from 450 it fades (alpha (500 - depth) * 0.02). Those constants (0x1CB2E8, 0x1CB2E4, 0x1CB2E0) are shared with other code, so the 8 calls to 0x43EC0 (from 0x44640, 0x44B80, 0x44D20) go through ReJet, which sets the setting's range for the check alone and restores the game's: Nearby 750, Far 1000, fading over the last tenth.
- Tests: the ranges, failing without the change. Play-checked (user): "much better".

## 2026-12-14 — Alpha 8: Draw distance on the Steam Deck

- Measured on the Deck (user): Far tanks the frame rate (20 to 30 fps); Nearby is better but still drops frames when turning 180 (45 to 60 fps). Draw distance stays Original on the Deck, by default and in the recommended settings (as built); players can still turn it on.

## 2026-12-14 — Alpha 8: menu tidy-up

- The Display page had grown to 12 items. Split (agreed with the user): **Display** keeps the screen (the two presets, internal resolution, aspect ratio, window size, full screen, VSync, Show FPS); a new **Graphics** page has how it looks and what it costs (anti-aliasing, texture filtering, draw distance). Anything on trial goes at the bottom of Graphics marked "(experimental)" until it's proven. The Game page stays as it is (HUD, language, game files).
- **Boost trails removed** (the user: keep ReJet's): the boost always shows ReJet's clear picture; `[Display] BoostTrails` in old rejet.ini files is ignored.
- Help lines tidied: the presets say what they change (the recommended one listed only "all of ReJet's improvements").
- **Long help lines scroll** across their strip (the user's idea): wait 1.5 s, scroll to the end, wait, scroll back, repeat; restarts on each new item (`hudkit_marquee`, tested). Glyphs are cut at the strip's edges (`g_clip_x0/1` in `quad_px`).
- Page titles are named by page (`[PAGE_GRAPHICS] = "GRAPHICS"`): the new page first crashed ReJet, its title missing from a list kept in order.

## 2026-12-14 — Alpha 8: menu polish (from the user's screenshots)

- **Fixes:** Report a bug moved next to Quit (it sat second, after Resume); the Game files path is cut at a folder with "..." (`hudkit_path_cut`, tested), not mid-word; values on rows that aren't selected sit in solid pale tags (half-white over the ink outline read as muddy grey); a setting marked "*" says why in its help line (`hudkit_help_line`, tested); the "Change" hint shows only on pages with values to change.
- **Icons:** Game is a disc (the gamepad read as Controls) and Audio a plain speaker (the user's picks from ComfyUI options).
- **Design, closer to JSRF's tilted panels:** the selected row leans like the page tag; pages of up to 5 rows use taller rows and a larger font (`FONT_BIG`, Bahnschrift SemiBold Condensed 44) instead of sitting small at the top; the value and page arrows are small chevrons like the pause page's.
- **Build:** the resource script now rebuilds when any embedded art changes (a replaced icon was left out of a build).
- Looked at and dropped: refreshing the paused game picture after Graphics changes (too small to see the difference; the user).

## 2026-12-14 — Alpha 8: the release gate plays a real area

- **The gate's scripted presses never reached the game.** Its route (462 presses, 5,354 characters) was longer than `REJET_INPUT` could hold (128 and 4,096), and a switch too long to read is ignored, so since the gate was written (2026-10-29) every run sat on the title's attract demo. The reader is now `input/inputscript.c` (2,048 presses, 16,384 characters, tested in "scripted input"), a too-long script is logged, and the gate fails unless the log shows the whole script arrived.
- **`REJET_JUMP=<mission>`**: the debug menu's area jump at start, carried out once the game is in play; saving is blocked from the jump on (blocking at start stopped the game writing its title files, and it quit). The flow hooks it needs are installed for it (they waited for the debug menu or `REJET_STAGELOG`).
- **The gate's run:** Start and A through the logos and title, New Game, the jump to Dogenzaka Hill (on it by about 20 s), A through the area's tutorial dialogue, then skating; frames measured from 50 s. Timed from `REJET_SHOTS` screenshots. It runs on an empty hard disk of its own (`tests/local/gate_appdata`, emptied each run), never the player's saves, with a PC's recommended settings (ReJet HUD, 4x anti-aliasing, 16x filtering, Nearby draw distance; the user). New checks: the script reached the game; Dogenzaka Hill loaded. A failed run no longer saves a baseline.
- New baseline on the development PC: work median 4.31 ms, worst 1% 7.42 ms, no stutters, up to 706 draws a frame (the attract demo reached 170).

## 2026-12-14 — Alpha 8: more debug tools, and Restart ReJet

- **Player tools** (Debug > Player, HUD, logs): Full health, Full cans and No damage, through the game's own stat setter (FUN_00109060; its getter, FUN_00108F00, was already read by the HUD). Stat 1 is health and stat 0 its maximum (110 and 110 at a new game's start), stat 5 the cans held and stat 4 their cap (30). They run on the game's thread when the player's health node draws; what to write is decided in `debugkit_player_fix` (tests in "debug menu"). Checked from the log with `REJET_PLAYERTOOLS=cans`: cans 0 to 30, and the game's own item stat went to "boost ready" by itself. Using one blocks saving, as the area jump does.
- **HUD test:** one ReJet HUD state at a time, looping (`hudkit_test_state`, tests in "HUD (Velocity)"): boost ready, health draining, the area name, an objective typing in, a call, the item icons, a combo, a soul, an area done, a race. The game isn't touched. First play-check: nothing showed, since the HUD isn't drawn while the menu is open and the states were stepped through there; the picked state is now drawn over the paused game behind the menu too. `REJET_HUDTEST=<n>` turns one on from the start.
- **Logs switched while playing:** the HUD, area and text logs were start-up switches only; their hooks now go in the first time they're switched on from the menu (the game is paused then, so no game code is part-way through the patched bytes), and off stops the lines.
- **Restart ReJet** (the Quit page): a way back to the title after a wrong pick. An area jump to the title's mission (0090) isn't one: it loads the title's backdrop area but no title menu, with the player standing on the overpass (tried 2026-12-14). So ReJet starts a new copy of itself as it closes; the new one waits for the old one's process to end before opening its log and window. Saving works again after it.

## 2026-12-14 — Alpha 8: one font everywhere, even rows, and Back opens the menu

- **The Deck's menu text overflowed its boxes** (the user's Steam screenshots): Proton has no Bahnschrift, so the text fell back to a wider face. ReJet now ships its own font, **Barlow** (SIL Open Font License, `loader/res/fonts/OFL.txt`), embedded in rejet.dll and loaded privately (`ui/fonts.c`, `AddFontMemResourceEx`): Barlow Bold for titles, Barlow Condensed SemiBold for rows, Barlow Medium for small text, picked by the user from a side-by-side render (Condensed matched Bahnschrift's width). A face that doesn't load is logged (`menu: font ... not found`).
- **Text centred on its capitals** (`font_centre_shift`, tests in "font metrics"): Barlow sits its capitals lower in the line than Bahnschrift, which put text visibly low. The start-up banner, the FPS tag, the debug tags and the page tab placed text a fixed distance from their tops; they centre it now.
- **One row height on every page:** short pages used bigger rows (and a bigger font); now every page uses the same, and a page with more rows than fit scrolls, with arrows (`hudkit_list_first`, tests in "HUD (Velocity)"). Values use the small font, centred in their tags.
- **The ReJet menu's controller button is Back on its own** (was Back + Start; `input/padkit.c`, tests in "menu button"). Back + Start brought up Steam's on-screen keyboard on a PC, where people add ReJet to their Steam library (the user, 2026-12-14). The game never reads Back: a hardware watch on the pad's Back byte through the logos, title, new game, tutorial and map, with Back pressed every 1.5 s, found only the controller poll itself touching it (0x167C50: its copy to the previous state and its clear). ReJet keeps the button and the game never sees it; Back or Start closes the menu.

## 2026-12-14 — Alpha 8: achievements

- **ReJet's own achievements** (the user's idea; docs/ACHIEVEMENTS.md): 66, for every area's tags and souls, the 21 characters you unlock (named from the game's own table; none for the 3 you start with, the user: "they shouldn't be achievements if they are available from the start") and all 24, the 9 chapters, and four combos. Counted from a save's progress too, kept per install in `achievements.ini`, with a banner (Game > Achievement pop-ups, off under Use original settings) and an Achievements page with each one's description and progress.
- **Found:** the game's progress object at 0x1F5C50 (what a save slot loads into), its characters (+0x14), owned graffiti (+0xF8), story mission (+0x08), the soul-to-area table (0x1FE900) and the save file's per-slot scrambling. Tags come from the HUD's count, as the user suggested.
- **Fixed on the way:** `flow_status` read the mission from a flow object the game may already have freed (a crash in the first scripted run once achievements asked for it in play); it keeps the mission as the flow's update runs.
- Tests: the list, area mapping, names, unlocks from invented tables, story-only skill and tags, the file; tag progress saved when it changes (the first play-check kept 22 of 24). Play-checked (user, PC): a chapter-1 save unlocked Unlock Beat and First soul at once, Shibuya Terminal counted 22 to 24 of 35 tags, Times 8 came in play.
- **Then, from the user's play-checks:** the trophy wall page (layout A of three proposed), a trophy icon for the tile (option 3 of eight), tile names that shrink to fit, the banner moved from the corner toast to the right side in the objective strip's style (the toast went unnoticed in play), locked tiles pale instead of a dark wash that read as missing art, and the overall count out of the panel. The unlock sound is the radio DJ's "goal" call from the game's own sound banks (`se_djk.dat`, Xbox WAVs after a "NORM" header), after the user turned down four made-up ones: read at start-up from the player's game and mixed on a voice of ReJet's own. Play-checked (user, PC): the wall, the banner and the sound.
- **Checked:** a save whose Dogenzaka Hill tags were all done unlocked "King of the Hill" on entering it (the HUD counting 16 of 16), as intended: an area finished before achievements existed counts on the next visit.
- **Wording:** every title and description rewritten by the user (Graffiti, Graffiti Souls, Characters, Story, Skill: "All City", "King of the Hill", "The Future Is Now" ...), written out in the table instead of built from area and character names; the file's keys are unchanged, so nothing earned is lost.
- **Chapters** now count once the next chapter has started, not at their own closing missions, which may begin before the ending is won (the user's choice); the last at its closing missions (0994-0997).
- **The file is checked** (the user's request): `achievements.ini` ends with a checksum of its lines. A file edited by hand, or without the checksum, is emptied and rebuilt from the save (only the Skill ones need earning again); no file at all is rebuilt the same way, checked with a scripted run without one. It stops casual edits, not someone reading the open source.

## 2026-12-15 — Alpha 9: the player's shadow, and achievement icons

- **The player's ground shadow** (missing since 2026-10-27): the characters' shadow volumes are drawn by vertex program 31, which writes a position and no colour, with the alpha test on. ReJet's HLSL left unwritten colours at 0, so alpha 0 failed the test and the volumes never reached the stencil. NV2A leaves them at (0, 0, 0, 1); `vsh.c` now does the same. Found with a wireframe of program 31's draws (the volumes were there, in place) and the alpha test switched off by hand. Test: "vertex programs" (fails without the fix). Play-checked (user, PC): the shadow under the player in Dogenzaka. The temporary `REJET_SHADOWDEBUG` block in d3d.c is gone.
- **An icon for each achievement** (the user's request; docs/ACHIEVEMENTS.md): 66 flat black pictograms, made with the local ComfyUI to per-icon specs and picked by the user, on the wall, the panel and the banner. The menu's sprite texture now goes up to 4096 when its sprites don't fit 2048 at a large window's scale. Test: every achievement's icon is listed in `rejet.rc` and on disk (fails with one missing). Checked: the banner with its icon in a scripted run; play-checked (user, PC): the wall and panel.

## 2026-12-15 — Alpha 9: HUD size, rumble, skipping cutscenes, the right-stick camera

- **HUD size** (Game page, `[Game] HudSize`, 50 to 150%): the ReJet HUD is drawn with the whole screen as its view at the chosen scale, so it keeps to the screen's edges; the soul pickup keeps its place on screen. Split screen's HUDs take 80% of it. Test: the setting's default and clamping. Play-checked (user, PC).
- **Rumble** (Controls page, `[Game] Rumble`, Off to 100%): `xpp.c` keeps the motor speeds the game asks for and sends them scaled, only when they change, and stopped while the ReJet menu is open. The game asks for rumble in two places only: when the skater is hit (`0x93890` → `0xA2510`) and when its own Vibration option is switched on (`0x775C0`/`0x777F0`); both go through `0x677F0`, which checks that option (`0x1F85D0`, on by default). Found when the user reported no rumble in normal skating. Test: the scaling (padkit). Checked: the user's play session logged the game's request reaching the controller.
- **Hold Start to skip cutscenes** (`cutscene.c`; SUBSYSTEMS, Cutscenes): after 0.6 s of Start (or Enter) held during a cutscene (a story scene, or the fly-over that opens an area), ReJet sets its "seen" bit and shows the cutscene's update a Start press for that one call, so the game's own skip ends it, its own way. A prompt with a filling bar shows at the bottom right while a cutscene plays. Its setting was dropped at the user's request: not holding the button is the original. Test: the hold counter (padkit). Checked: a scripted run on Chuo Street (`REJET_JUMP=230`) skipped at frame 1636 instead of about 1830; play-checked (user, PC). Seen once: one hold skipped two cutscenes that play back to back.
- **Right-stick camera** (Controls page, `[Game] Camera`, `CameraSpeed`, `CameraRecentre`, `CameraInvertX`, `CameraInvertY`; `camera.c`, `camkit.c`; SUBSYSTEMS, Camera): the skating camera (mode 3) is a tether that trails the skater and never moves by itself. ReJet wraps mode 3's post step: before it, the right stick turns the tether round the skater, so the game keeps the camera where it's put and out of walls; after it, the tilt goes on the eye for the frame only (kept out of walls with the game's own segment test, `0x18230`/`0x19480`). Auto recentre swings the tether behind, setting the game's own steering lock (as LT does) so a held direction keeps its course. First tries: an offset that eased back after 1.5 s, then a quicker follow behind the skater; the user found both fought them, so the camera now stays put. Off by default (the user). Tests: "right-stick camera" (turn, tilt, clamp, stick). Checked: scripted runs on Chuo Street with `rs_*` presses; play-checked (user, PC: "much better").
- **Code review fixes** (2026-12-15): one Start hold skipped two cutscenes that follow each other, so a hold now skips one and Start must be let go for the next (`padkit_skip`, tested). Rumble kept going while the ReJet menu was open, since the paused game doesn't poll; the menu now stops it as it opens and restarts it as it closes (`xpp_rumble_refresh`), and closing a controller stops its motors. Auto recentre set the game's steering lock on nearly every frame of a curve; it now sets it once a swing (`camkit_recentre_lock`, tested). A camera at the address of one freed with the last area now starts untilted. The skip prompt is hidden for a cutscene the skip can't handle (a number past the seen bits).

## 2026-12-16 — Alpha 10: the RJ icon

- **New app icon** (the user's art and choice): ReJet.exe, the game window and the taskbar now show the RJ emblem (`loader/res/rejet_emblem.png`, the user's concept art with only its background removed) instead of the R on a badge. `tools/art/make_icon.ps1` fits the emblem to each icon size, 16 to 256 px; the same emblem at every size, though the white outline and orange tabs blur at 16 to 24 px.

## 2026-12-16 — Alpha 10: the warning skip in Game Mode, 3D sound

- **The graffiti warning skips in the Deck's Game Mode** (issue 9): Start or A skipped it by not waiting for the screen, but every skipped frame was still shown, and in Game Mode showing a frame waits for the screen, so 600 frames still took about 670 refreshes. Skipped frames are no longer shown (`padkit_warning`, tested); on the Deck it now takes 10 refreshes. Checked by the user in Game Mode.
- **3D sound** (SUBSYSTEMS, "Sound"): positioned sounds fade with distance and pan, from the game's own positions, distances and listener (`audio/s3dkit.c`, 23 checks). Before, they all played at full volume from everywhere. Play-checked by the user in Chuo Street.
- **Debugging the shimmer** (KNOWN_BUGS): `REJET_HIDEPATH` hides one drawing path; ZEnable's values are logged.

## 2026-12-17 — Alpha 10: the shimmering windows, researched and parked

- **Cause found** (docs/SHIMMER.md): the game's models put windows, signs and panels on their wall's plane or a fraction of a unit in front, so distant ones tie in the 24-bit depth buffer. Very likely the original's own (KNOWN_BUGS). Bug captures now list the draws meeting at the same depth, with their triangles.
- **Tried and parked:** a floating-point depth buffer (not offered with stencil by Direct3D 9 on NVIDIA), and a depth bias for decals found from the models (`wip/steady-wall-details`): play-checked in Chuo Street, the window still shimmered.

## 2026-12-17 — Alpha 10: the US disc boots

- **Per-disc addresses** (docs/SUBSYSTEMS.md, "Other discs"): `tools/discmap.py` matches our PAL XBE with another disc's, `tools/loader/gen_disc_maps.py` writes the loader's table, and every address in the loader goes through `GA`/`PA`. The US disc boots and plays into the Garage behind `REJET_OTHERDISCS=1`; PAL is unchanged.

## 2026-12-17 — Alpha 10: two HUD regressions fixed

- **Race timer missing in single-player races** (since the split-screen HUD, 2026-12-14): a single-player race draws three HUD trees, which ReJet took for players sharing the screen, so it drew the split HUD, whose timer sits by the lap counter that single-player races don't have. Trees count as players only in split screen now (`hudkit_player_count`). Play-checked by the user.
- **The trick multiplier vanished after x1:** +0x11C of the combo popup was read as the total's fade, but it reaches 1 early in every combo, so the total replaced points x multiplier from the second trick. The total now shows only as the popup fades out (`hudkit_combo_total_shown`). The multiplier reaches x16 (Y after x8). Play-checked by the user.
- **An area's graffiti achievement could unlock early:** entering an area sets the stage at once, but its tag spots are walked twice a second, so for a moment the last area's count (complete, perhaps) was filed under the new one. Counts walked before entering are now ignored. The tank fight itself was ruled out: the game keeps the tanks in their own counters (logged in play, 2026-12-17). The user's unlock wasn't reproduced; this is the cause found in the code.
- **Achievements: x16 and the area order** (the user's choices): "Maxed Out" now asks for the top x16 multiplier (seen in play), and the x8 one, its condition unchanged, is "8 Ball" (67 achievements). Its icon is the x8 one with a 16 in ReJet's HUD digits. Each area's graffiti and souls are listed in story order, Dogenzaka Hill first. The PAL and US discs share one achievement list.
- **Running on Empty** (the user's idea: winning a race is needed anyway, winning without boosting takes skill): a skill achievement for a race won without boosting (68 achievements). A race is followed from its timer starting to the story mission's end states, which tell a win from a loss (logged in Dogenzaka Hill's race, 2026-12-22); boosting is the game drawing its boost effect. Play-checked by the user: a boosted win unlocks nothing, a clean win unlocks it. Its icon, a fuel gauge on empty, is the user's pick.
