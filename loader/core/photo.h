/* Photo mode (docs/SUBSYSTEMS.md, "Photo mode"): the game stops still while it keeps drawing, a free camera looks
 * round the skater, the HUD goes, and photos are saved as PNG in Pictures\ReJet.
 *
 * The game's frame (0x123B0) runs two passes over its object tree: an update walk (0x11070, each object's vtable
 * slot 1, called from 0x1248E) and a second pass (0x11CE0, slot 2) that finishes each object. Photo mode
 * leaves out the update call, which stops people, traffic and effects, has the second pass step only the camera
 * (camera.c), where photo mode sets its eye, and holds the player's slot 2 (0x81470: its movement and collision, vtable
 * 0x1CE7E8) with a step that does nothing. Everything is still drawn. Leaving puts the calls, the slot and the game's
 * camera back. Only while skating (the follow camera, mode 3) and not in split screen. (Skipping the whole block of
 * managers round the walk also stopped the skater being drawn, and they fell out of the level afterwards.) */
#pragma once
#include "photokit.h" /* PHOTO_ROWS */

/* Asks to go into photo mode, or out of it (the ReJet menu's Game page, F8). Any thread. */
void photo_toggle(void);
/* Photo mode is on: the game stands still. */
int photo_active(void);
/* Photo mode is on or asked for (camera.c puts the camera through mode 3's step while it is). */
int photo_wanted(void);

/* The renderer's SetProjection (d3d.c): the field of view to use, given the game's (binary angle). */
int photo_fov(int game_fov);
/* The panel (menu.c): the selected row, and a row's name and value as shown. */
int photo_panel_row(void);
void photo_panel_text(int row, const char **name, char *value, unsigned n);

/* camera.c, on the game's thread, before the follow camera's own step: 1 when photo mode set the camera itself (the
 * game's step is then left out). `centre` is the skater's position. */
int photo_camera(unsigned char *cam, const float centre[3]);

/* Each frame from the ReJet menu's frame (menu.c), the game's thread: photo mode's buttons and keys. Returns what to
 * draw over the picture: 0 nothing, 1 the controls line. */
int photo_frame(int back_pressed);
/* Before ReJet draws anything over the frame (d3d.c): a photo asked for is saved now. */
void photo_device_reset(void);   /* before the device is reset */
void photo_before_overlay(void);
