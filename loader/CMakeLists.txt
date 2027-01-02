cmake_minimum_required(VERSION 3.24)
project(rejet_loader C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "rejet must be built 32-bit (x86)")
endif()

set(CMAKE_C_STANDARD 17)
add_compile_definitions(_CRT_SECURE_NO_WARNINGS)

# Static CRT so the loader has no runtime DLL dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# rejet.dll: all loader logic. x87 floating point for anything game-facing (CLAUDE.md).
# D3D: milestone 1 (device, Clear, Swap, resources). XPP and the DSOUND mixer from ReWhacked.
add_library(rejet SHARED
  core/loader.c
  core/emu_thread.c
  core/hle.c
  core/disc.c
  core/disc_maps.gen.c
  core/disckit.c
  core/env.c
  core/perf.c
  core/profile.c
  core/settings.c
  core/platform.c
  core/iso.c
  core/memdump.c
  core/memstats.c
  core/filewhole.c
  core/datadir.c
  core/widescreen.c
  core/popin.c
  core/popin_game.c
  core/fs_patches.gen.c
  core/kernel_imports.gen.c
  core/kernel/common.c
  core/kernel/dpc.c
  core/kernel/hal.c
  core/kernel/io.c
  core/kernel/ke.c
  core/kernel/mm.c
  core/kernel/ps.c
  core/kernel/rtl.c
  core/kernel/sync.c
  core/kernel/xc.c
  core/d3d/d3d.c
  core/d3d/capture.c
  core/d3d/gputime.c
  core/d3d/boost.c
  core/d3d/xstate.c
  core/d3d/psh.c
  core/d3d/ptrmap.c
  core/d3d/depthkit.c
  core/d3d/pacekit.c
  core/d3d/statecache.c
  core/d3d/smooth.c
  core/d3d/shadercache.c
  core/d3d/tex.c
  core/d3d/texconv.c
  core/d3d/vsh.c
  core/input/xpp.c
  core/input/pads.c
  core/input/padmap.c
  core/input/bindkit.c
  core/input/inputscript.c
  core/audio/dsound.c
  core/audio/adx_lock.c
  core/audio/reverbkit.c
  core/audio/s3dkit.c
  core/ui/menu.c
  core/ui/fonts.c
  core/ui/btnart.c
  core/ui/btnkit.c
  core/ui/titlekit.c
  core/input/padkit.c
  core/ui/hud.c
  core/ui/debugkit.c
  core/ui/fontmetrics.c
  core/ui/gametext.c
  core/stagetrace.c
  core/flow.c
  core/cutscene.c
  core/ui/loadscreens.c
  core/ui/gamemenus.c
  core/ui/garagemenus.c
  core/ui/versusmenus.c
  core/ui/pickit.c
  core/camera.c
  core/camkit.c
  core/photo.c
  core/photokit.c
  core/ui/achievements.c
  core/ui/uisound.c
  core/ui/achkit.c
  core/ui/graffiti.c
  core/ui/tags.c
  core/ui/graffkit.c
  core/audio/sfxbank.c
  core/audio/songkit.c
  core/audio/radio.c
  core/ui/hudkit.c
  core/ui/setup.c
  core/ui/softdraw.c
  res/rejet.rc)
# The resource script embeds the art (res/hud/*.png, fonts): rebuild it when any of them change, not only when
# rejet.rc does (a replaced menu icon was left out of a build, 2026-12-14).
file(GLOB REJET_RES_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/res/hud/* ${CMAKE_CURRENT_SOURCE_DIR}/res/fonts/* ${CMAKE_CURRENT_SOURCE_DIR}/res/*.png
     ${CMAKE_CURRENT_SOURCE_DIR}/res/*.ttf ${CMAKE_CURRENT_SOURCE_DIR}/res/*.otf)
set_source_files_properties(res/rejet.rc PROPERTIES OBJECT_DEPENDS "${REJET_RES_FILES}")
target_include_directories(rejet PRIVATE core ${CMAKE_CURRENT_SOURCE_DIR}/../include)
target_compile_options(rejet PRIVATE /W4 /arch:IA32)
target_link_libraries(rejet PRIVATE shell32 gdi32 comdlg32 windowscodecs d3d9 d3dcompiler xinput xaudio2 ole32 dbghelp psapi winmm dwmapi mfuuid)
# Symbols for the profiler (REJET_PROFILE) and crash logs: rejet.pdb next to the dll, never
# packaged. /PDBALTPATH keeps the build machine's path out of the dll.
target_compile_options(rejet PRIVATE /Zi)
target_link_options(rejet PRIVATE /LARGEADDRESSAWARE /DEBUG /OPT:REF /OPT:ICF /PDBALTPATH:%_PDB%)

# ReJet.exe (target ReJetLoader): tiny stub that owns 0x10000.. (see ReWhacked's docs/LOADER.md).
add_executable(ReJetLoader stub/stub.c res/loader.rc)
target_include_directories(ReJetLoader PRIVATE core)
set_target_properties(ReJetLoader PROPERTIES OUTPUT_NAME ReJet) # players see ReJet.exe
target_compile_options(ReJetLoader PRIVATE /W4 /GS-)
target_link_libraries(ReJetLoader PRIVATE rejet kernel32)
target_link_options(ReJetLoader PRIVATE
  /NODEFAULTLIB /ENTRY:start /SUBSYSTEM:WINDOWS
  /BASE:0x10000 /FIXED /DYNAMICBASE:NO /SAFESEH:NO /LARGEADDRESSAWARE)

# rejet_tests.exe: unit tests of the pure parts (tests/README.md), built with the loader and run
# by tools/release_check.py. Same compiler flags as rejet.dll.
add_executable(rejet_tests
  ../tests/main.c
  ../tests/test_texconv.c
  ../tests/test_psh.c
  ../tests/test_widescreen.c
  ../tests/test_popin.c
  ../tests/test_iso.c
  ../tests/test_settings.c
  ../tests/test_platform.c
  ../tests/test_adx_lock.c
  ../tests/test_vsh.c
  ../tests/test_achkit.c
  ../tests/test_graffkit.c
  ../tests/test_songkit.c
  core/audio/songkit.c
  ../tests/test_sfxbank.c
  core/audio/sfxbank.c
  ../tests/test_hudkit.c
  ../tests/test_env.c
  ../tests/test_boost.c
  core/d3d/boost.c
  ../tests/test_xstate.c
  ../tests/test_ptrmap.c
  ../tests/test_depthkit.c
  ../tests/test_pacekit.c
  ../tests/test_statecache.c
  ../tests/test_filewhole.c
  ../tests/test_datadir.c
  core/filewhole.c
  core/datadir.c
  core/d3d/ptrmap.c
  core/d3d/depthkit.c
  core/d3d/pacekit.c
  core/d3d/statecache.c
  ../tests/test_fontmetrics.c
  ../tests/test_debugkit.c
  ../tests/test_inputscript.c
  core/input/inputscript.c
  ../tests/test_reverbkit.c
  ../tests/test_s3dkit.c
  core/audio/reverbkit.c
  core/audio/s3dkit.c
  ../tests/test_padkit.c
  ../tests/test_padmap.c
  ../tests/test_btnkit.c
  ../tests/test_titlekit.c
  ../tests/test_pickit.c
  ../tests/test_softdraw.c
  core/ui/softdraw.c
  core/ui/pickit.c
  core/ui/btnkit.c
  core/ui/titlekit.c
  ../tests/test_bindkit.c
  core/input/bindkit.c
  core/input/padmap.c
  core/input/padkit.c
  ../tests/test_camkit.c
  ../tests/test_photokit.c
  core/photokit.c
  ../tests/test_disc.c
  core/disckit.c
  core/disc_maps.gen.c
  core/camkit.c
  core/ui/debugkit.c
  core/ui/fontmetrics.c
  core/d3d/xstate.c
  core/env.c
  core/d3d/texconv.c
  core/d3d/psh.c
  core/widescreen.c
  core/popin.c
  core/iso.c
  core/settings.c
  core/platform.c
  core/audio/adx_lock.c
  core/d3d/vsh.c
  core/ui/achkit.c
  core/ui/graffkit.c
  core/ui/hudkit.c)
target_include_directories(rejet_tests PRIVATE core ../tests ${CMAKE_CURRENT_SOURCE_DIR}/../include)
target_compile_options(rejet_tests PRIVATE /W4 /arch:IA32)
