/* The pure parts of the Velocity HUD (hudkit.c): no Direct3D, so the unit tests can run them. */
#pragma once

/* A trick name from the game's string tables as plain ASCII: the European tables are ASCII with a
 * few Shift-JIS full-width letters, digits and spaces (the trick "Farside X" uses a full-width X).
 * Returns 1 if all of it converted; 0 for anything else (the Japanese tables), and then the game
 * draws the name itself. */
int hudkit_trick_ascii(const unsigned char *s, char *out, int cap);

/* A line from the game's message window as one line of plain text: its markup ($xNNN position, $n line break,
 * $cN colour, $r $e $a and other one-letter codes) dropped, a line break a space, spaces collapsed and trimmed.
 * The European languages are ASCII and Latin-1; a Shift-JIS byte (0x80-0x9F, the Japanese text) refuses the line.
 * Returns 1 if there is text left; 0 otherwise, or if it does not fit (never cut). */
int hudkit_message_text(const unsigned char *s, char *out, int cap);

/* A caller's words for ReJet's call strip, from the page the game is typing out (`page`: all of it; `typed`: as far as it
 * has got; the markup of hudkit_message_text). `text` gets the page's plain text with '\n' for its line breaks, `marked`
 * a 1 for each letter the game colours (what to press or do: $c with anything but 1), and `shown` how many letters are
 * typed. Knowing the whole page lets the strip lay it out before it's typed. Returns the letters in all: 0 if there are
 * none, for Japanese text, or if it doesn't fit in `cap`. */
int hudkit_call_text(const unsigned char *page, const unsigned char *typed, char *text, unsigned char *marked, int cap, int *shown);

/* A match's call, for hudkit_call_text: `raw`, the disc's line, with the player's name where it says $p. The name is found
 * in `made`, the game's own version, which has it but runs the words of two lines together. 0 if the two don't say the same. */
int hudkit_match_text(const char *raw, const char *made, char *out, int cap);

/* "Beat" has joined you!, in any of the disc's languages: takes the name between the quotes, in capitals, into `name` and
 * what comes after it into `rest`, on one line. 0 if `text` (a page's plain text) isn't a line with a name of plain
 * letters in quotes and words after it. */
int hudkit_joined(const char *text, char *name, int name_cap, char *rest, int rest_cap);

/* The call strip's one or two lines: `text`'s '\n's are moved. One line if `one_line` says it fits, unless the break is
 * where the marking changes; more than two become two, split at the space nearest the middle. */
void hudkit_call_lines(char *text, const unsigned char *marked, int one_line);

/* A caller's name by the number of their picture (Media\Disp\charicon; the names are the user's), or NULL. */
const char *hudkit_caller(int picture);

/* The page for the speech bubble's own letters: for as long as it has under 3 lines, one wider than `most` is split at the
 * space nearest its middle (that space in `text` becomes a '\n', so nothing else moves). `wide` measures `n` letters. */
void hudkit_talk_wrap(char *text, float most, float (*wide)(const char *s, int n));

/* A speaker's name as ReJet's capitals: 1 if all of it can be (letters, digits, spaces, - . and '). */
int hudkit_talk_name(const char *name, char *out, int cap);

/* Whether a tag popup's numbers ("N/M" when something is sprayed) are the area's tags, so the counter can take
 * them at once: its total must be the area's (`area_total`, from walking the area's tag spots). Spraying the
 * police in a fight shows a popup counting them instead (seen 2026-12-13: the counter flicked between 35/35 and
 * 6/21). */
int hudkit_tag_popup_is_area(int popup_total, int area_total);
/* A tag spot is done when none of its parts is unsprayed: three bits a part, 7 until it's sprayed (as FUN_0003EF30). */
int hudkit_tag_done(unsigned parts, unsigned bits);

/* Whether the game's centre banner shows an objective: objectives are lines of the mission file (mssnNNNN.bin), while
 * the same banner also announces other things ("X has joined you!", from the talk-event files), which the game should
 * draw as usual. `banner` is the raw text it is typing (markup included); its leading position code ($xNNN) is
 * skipped and the rest looked for at the start of one of the file's strings (where the game wrapped a long line, its
 * "$n" and the next line's position stand for the file's space) (each follows a zero byte; a match in
 * the middle of other bytes is chance). A few letters could still match by chance, so until 5 are typed (or `complete`,
 * the line typed out) it answers -1, not yet known, as it does with nothing typed. Returns 1 if found, 0 if not. */
int hudkit_banner_in_file(const unsigned char *banner, const unsigned char *file, unsigned long len, int complete);

/* Boost costs 10 cans whoever you play, and caps run from 20 to 35 cans: one arrow per boost the
 * cap allows (at least one), each filling as its 10 cans come in (0..1). */
int hudkit_boost_arrows(int cap);
float hudkit_arrow_fill(int cans, int arrow);

/* The health bar's damage trail: after a hit, the lost part stays white for a moment, then drains
 * down to the new health; healing moves it up at once. flash is 1 on a hit and fades out. */
typedef struct HudTrail {
    float trail;  /* where the trail ends (0..1 of the bar) */
    float last;   /* the health last seen (-1: none yet) */
    float hold;   /* seconds left before it drains */
    float flash;  /* 1 on a hit, fading to 0 */
} HudTrail;
void hudkit_trail_init(HudTrail *t);
void hudkit_trail_update(HudTrail *t, float health, float dt);

/* How many of `segments` speed segments are fully lit, and how lit the next one is (0..1). */
int hudkit_speed_lit(float speed, int segments, float *partial);

/* The stage a file belongs to: "...\Media\Stage\Stg12_03.dat" is stage 12 (each area of the city is a stage, loaded
 * as you cross into it); -1 for any other file. */
int hudkit_stage_from_path(const char *path);

/* The mission a file belongs to: "...\Media\Mission\mssn0120.bin" is mission 120 (loaded with each area, its
 * objectives with it); -1 for any other file. */
int hudkit_mission_from_path(const char *path);

/* Whether a mission's file is the one with its text (the objectives): mssnNNNN.bin. The game opens the .bin and then
 * the .dat, which has none of it. */
int hudkit_mission_text_file(const char *path);

/* The area's name for the HUD, from ReJet's own table of areas confirmed in play, or NULL (the HUD then shows none). */
const char *hudkit_area_name(int stage);
/* The name for the small strip that stays on screen: a shorter one for the long names (the full one shows in the
 * big intro on entering), otherwise the same as hudkit_area_name. */
const char *hudkit_area_short_name(int stage);

/* Whether the area-name strip shows: only for a named area, and not during a race (the race timer on screen,
 * race_time >= 0), where it covered the game's lap and position display (user, 2026-12-14). */
int hudkit_area_strip_shown(int stage, float race_time);

/* The game's item slot (0x10A590): it shows player stat 0xC, the item held (1-8: a bomb and other pickups), or 0 for
 * boost from 10 cans, or -1 for nothing (0x108F00). State +0x8C is 8 while it spins through the icons after a
 * pickup; +0x7C is the icon shown. ReJet shows boost in its own cans meter, so it hides the slot only while it shows
 * boost or nothing, and lets the game draw a pickup (a bomb showed nothing, user 2026-12-14). */
int hudkit_item_slot_hidden(int state, int shown);

/* A point of the arrow that shows the way to another area, turned by `turn` (the game's: 65536 all the way round, 0
 * straight ahead) and seen from above and behind: x to the right, y down, about 1 either way. In the arrow itself x is
 * to its right, y up and z back from its tip. */
void hudkit_arrow_point(float x, float y, float z, int turn, float out[2]);

/* The icon the game's item slot shows (0 boost, 1-8 the pickups), or -1 when it draws nothing: it draws while an item is
 * held (+0x74 >= 0) or while it spins (state +0x8C is 8: the icon is +0x80, counting 0..8, -1 before the first step),
 * otherwise +0x7C (FUN_0010A590 / FUN_0010AB00). */
int hudkit_item_icon(int state, int held, int shown, int spin);

/* The suffix of a race position, as an index into the ST / ND / RD / TH artwork: place counts from 1 (first), as the
 * game's position node keeps it (stat 8: 1 at a race's start, when the game shows 1ST; seen in play 2026-12-14). */
int hudkit_ordinal(int place);

/* Whether a viewport narrower than the screen is a player's share of a split screen: about half the width, and half or
 * all of the height. The game also sets small ones to clip a drawing: Jet Technique's score (159x19) made ReJet take
 * the Test Run for split screen, and its timer, health and cans weren't drawn (2026-12-29). */
int hudkit_split_viewport(unsigned long w, unsigned long h, unsigned long sw, unsigned long sh);

/* The strip beside the game's timer: "RACE", or "TIME" in the Test Runs that aren't races (Jet Graffiti 30xx, Jet
 * Technique 31xx, Jet Flag 33xx; 32xx is Jet Rush). `mission`: the mission's file number. */
const char *hudkit_timer_label(int mission);

/* Which player's HUD draws in viewport x, y, w x h on a sw x sh screen (Xbox pixels): 0 for the whole screen or the
 * top/left one, counting left to right, then top to bottom (split screen, 2026-12-14). */
int hudkit_viewport_player(unsigned long x, unsigned long y, unsigned long w, unsigned long h, unsigned long sw,
                           unsigned long sh);

/* Whose values a HUD tree drawn in that viewport holds: the player's (hudkit_viewport_player), or `shared` for a tree
 * drawn over the whole screen while split screen is on (the race's shared pieces; it moved player 1's HUD into player
 * 2's half, user 2026-12-14). */
/* The item icon from the held item alone (stat 0xC: -1 none, 0 boost ready, 1-8 a pickup), `since` frames after it was picked
 * up: ReJet's own spin through the nine icons for 180 frames (the slot's), 6 frames each, then the item. -1: no tile
 * (nothing, or boost ready, which is the arrows). */
int hudkit_item_from_stat(int held, unsigned long since, int *spinning);

/* A line too long for its box scrolls across (the menu's help strip, the user, 2026-12-14): how far it has moved
 * left, `ms` after it was shown. It waits HUDKIT_MARQUEE_WAIT ms, moves at `speed` units a second until its end
 * reaches the box's, waits again, then scrolls back to its start the same way (no jump: the user, 2026-12-14)
 * and starts over. 0 when it fits. */
#define HUDKIT_MARQUEE_WAIT 1500.0
float hudkit_marquee(float text_w, float box_w, float speed, double ms);

/* A folder path too long for its row is shown from a folder onwards (the user, 2026-12-14: it was cut mid-word):
 * the first '\\' or '/' at or after `from`, or `from` itself when no folder follows. */
const char *hudkit_path_cut(const char *path, size_t from);

/* The help line of a setting that needs a restart (marked " *"): its help with the note after it, so the star is
 * explained (the note used to show only on rows without help, and every row has some). */
#define HUDKIT_RESTART_NOTE "* applies the next time ReJet starts."
void hudkit_help_line(char *out, size_t size, const char *help, int restart);

/* What a combo has earned, added up as it goes. The game's own running total covers one multiplier chain, and starts
 * again whenever the multiplier drops back to 1, which can happen many times in a combo: a 4-trick combo of 500, 1,000,
 * 10 and 20 said 30 (2026-12-29). Fed each frame with the player's live trick count (0: no combo) and the chain's
 * points; keeps the last combo's total until the next one starts or the mission changes (a Test Run's combo must not
 * count for the story's achievements). Returns the total. */
typedef struct HudComboSum {
    int tricks, chain; /* as last seen */
    int total;
    unsigned long mission; /* the one it was made in */
} HudComboSum;
int hudkit_combo_sum(HudComboSum *s, int tricks, int chain, unsigned long mission);

/* The combo strip: points x multiplier while the combo runs, on the game's own fade (2 s after the last trick). When
 * the combo ends (its live trick count goes to 0) its total takes the strip and stays HUDKIT_COMBO_HOLD_MS, on
 * ReJet's own clock: it used to show only while the game's popup faded, too short to read or missing (the user,
 * 2026-12-29). A new trick takes the strip back at once; a lone trick, whose total is its points, just fades. */
#define HUDKIT_COMBO_SWAP_MS 120.0f
#define HUDKIT_COMBO_HOLD_MS 1600.0f
#define HUDKIT_COMBO_OUT_MS 300.0f
typedef struct HudCombo {
    int tricks, best;        /* the live count last seen, and the combo's highest */
    int points, mult, total; /* the running combo's, kept for its end */
    int ended;               /* it ended at end_ms and its total is showing */
    double end_ms;
    /* what to draw */
    float fade;  /* the strip (0: nothing) */
    float swap;  /* 0 points x multiplier .. 1 the total */
    float slide; /* its slide in, 0..1 */
} HudCombo;
void hudkit_combo_update(HudCombo *c, float fade, float slide, int points, int mult, int tricks, int total,
                         double now_ms);

/* Whether the tag counts walked at walk_frame belong to the area entered at stage_frame. Entering an area sets the
 * stage at once (the file layer), but its tag spots are walked twice a second: in between, the counts were the last
 * area's, and a complete one there made the new area's achievement unlock (2026-12-17). */
int hudkit_tags_current(unsigned long walk_frame, unsigned long stage_frame);

/* How many players' HUDs to draw: the highest player slot seen, or in split screen the trees seen in a frame if more
 * (players sharing a slot). A single-player race draws three trees in one viewport: still one player (2026-12-17). */
int hudkit_player_count(int split, int slots_seen, int trees);

int hudkit_hud_slot(int split, unsigned long x, unsigned long y, unsigned long w, unsigned long h, unsigned long sw,
                    unsigned long sh, int shared);

/* n with its thousands grouped for readability, as the language writes them: "11,520" in English and Japanese,
 * "11.520" in German, Spanish and Italian, "11 520" in French (language: the game's index, 0 Japanese .. 5 Italian). */
void hudkit_group_digits(long n, int language, char *out, int cap);

/* Clip the convex polygon (x[i], y[i]), n points, to x <= xmax; writes up to n + 1 points to ox/oy
 * and returns how many (0 when all of it is past xmax). For the arrows that fill left to right. */
int hudkit_clip_x(const float *x, const float *y, int n, float xmax, float *ox, float *oy);

/* How far left to move a bottom-left strip (starting at x `left`, `width` wide) so that, at `t` = 1, all of it, plus
 * `margin` for its slanted end, is past the screen's left edge `screen_left` (all in canvas units: on a screen wider
 * than the canvas the edge is at a negative x); 0 at t = 0. The distance follows the strip's own width and the
 * screen's edge, so a long objective or area name leaves any screen (a fixed distance didn't, nor one to x = 0). */
float hudkit_slide_away(float left, float screen_left, float width, float margin, float t);

/* Whether a message window (the game's 0xF8A40 node: `flags` its +0x48, `state` its +0x170) is a talk box on screen:
 * not a banner (flag 0x40000000), and in any state from 1 (a new line starting) through 7 (closing), 8 being gone.
 * Seen in play (2026-12-13): 1 a line starting, 2 typing, 3-4 shown, 7 closing (the box still on screen). */
int hudkit_talk_box_showing(unsigned long flags, unsigned long state);

/* The debug menu's HUD test: puts one HUD state into the values the ReJet HUD draws from, without playing for it,
 * looping every HUDTEST_LOOP seconds (`t`, seconds since the test was picked) so its animations show. The texts are
 * ReJet's own, not the game's. HUDTEST_OFF leaves the values alone. */
enum {
    HUDTEST_OFF,
    HUDTEST_BOOST,     /* 20 cans: the arrows full and BOOST READY */
    HUDTEST_HEALTH,    /* health draining to nothing, then back */
    HUDTEST_AREA,      /* entering Dogenzaka Hill: the large name, then the small strip */
    HUDTEST_OBJECTIVE, /* an objective line typing in */
    HUDTEST_CALL,      /* a call: the strips slide out of its way and back */
    HUDTEST_ITEMS,     /* each pickup on the item tile in turn, 2 s each */
    HUDTEST_COMBO,     /* a trick, the combo's points, then its total */
    HUDTEST_SOUL,      /* a graffiti soul picked up */
    HUDTEST_TAGS,      /* the last tag of an area sprayed */
    HUDTEST_RACE,      /* a race: timer, position and lap */
    HUDTEST_JOINED,    /* someone joins the GGs, with one of the longer names */
    HUDTEST_COUNT
};
#define HUDTEST_LOOP 6.0f
struct HudValues;
const char *hudkit_test_name(int test);
void hudkit_test_state(struct HudValues *v, int test, float t);

/* A menu page's first row shown, when it has more rows (n) than fit (vis): the list scrolls only as far as keeps the
 * selected row in view, from where it was (first), and never past its end. Every page has rows of one height (the
 * user, 2026-12-14), so a long page scrolls rather than squeezing its rows. */
int hudkit_list_first(int sel, int n, int vis, int first);

/* The HUD style in use for setting `style` (0 Classic, 1 Refined, 2 ReJet): Refined only knows player 1, so split
 * screen gets Classic. The ReJet HUD does every player's (three and four since 2026-12-30). */
int hudkit_style(int style, int split);
