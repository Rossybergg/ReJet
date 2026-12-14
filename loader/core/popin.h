/* Less building pop-in (alpha 8, docs/ROADMAP.md): the game draws only the scenery groups listed for the zone the
 * camera is in (FUN_0006B1C0, docs/KNOWN_BUGS.md). ReJet can add the lists of zones near the camera too, from the
 * outside: the game's own choice runs unchanged, then these add bits to its mask. */
#pragma once

/* A zone's volume, as the game keeps it: six planes, each a point and an outward normal (0x90 bytes). */
typedef struct {
    float point[6][3];
    float normal[6][3];
} PopinVolume;

/* The game's zone record (0x154 bytes): the volume, its sub-volumes and its scenery groups. */
#define POPIN_ZONE_SIZE 0x154u
#define POPIN_GROUPS 256 /* the mask's bits (8 DWORDs) */

/* Whether p is inside the volume, grown by `margin` on every side (0: the game's own test, FUN_0004AE80). */
int popin_inside(const PopinVolume *v, const float p[3], float margin);

/* Sets in mask the groups of every zone whose volume and one of its sub-volumes hold p, grown by margin (the game's
 * rule, with room). The zone records are read as the game keeps them (pointers as 32-bit values). Returns the number of
 * zones that matched. */
int popin_add_nearby(unsigned long mask[POPIN_GROUPS / 32], const unsigned char *zones, unsigned count, const float p[3],
                     float margin);

/* How far p is outside the volume: the largest distance past any of its planes (0 or less: inside). Normals are
 * taken as unit length. */
float popin_outside(const PopinVolume *v, const float p[3]);

/* How far p is from a zone, by the game's rule: outside its volume, or outside the nearest of its sub-volumes,
 * whichever is further. -1 for a zone without sub-volumes or groups (the game never picks one). */
float popin_zone_distance(const unsigned char *zone, const float p[3]);

/* Sets in mask the groups of the `nearest` zones closest to p (the game's own zone, at distance 0, first). Writes the
 * distances of up to `nd` of them, nearest first, to dist (for the log). Returns the zones added. */
int popin_add_nearest(unsigned long mask[POPIN_GROUPS / 32], const unsigned char *zones, unsigned count, const float p[3],
                      int nearest, float *dist, int nd);

/* The zones a setting adds: 0 (Original) none, 1 (Nearby) the 3 nearest, 2 (Far) the 6 nearest. */
int popin_zone_count(int level);

/* Items (spray cans and the like) have their own range, in FUN_00043EC0: hidden beyond `limit` units from the camera,
 * fading in from `fade_start`, alpha = (limit - depth) * scale. The game's is 500, 450 and 0.02; Nearby makes it 750,
 * Far 1000, fading over the last tenth. */
typedef struct {
    float limit, fade_start, scale;
} PopinItemRange;
PopinItemRange popin_item_range(int level);

/* Points the game's zone-picker calls at ReJet's (popin_game.c); returns the calls redirected. */
int popin_install(void);
