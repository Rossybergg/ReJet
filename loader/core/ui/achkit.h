/* Achievements (docs/ACHIEVEMENTS.md): ReJet's own, earned from the game's progress as it plays, kept per install.
 * The pure part: the list, what each needs, and the file they're kept in. achievements.c reads the game. */
#pragma once

/* The game's areas, as its progress object numbers them (the table at 0x1F5928): 1 the Garage, 2-15 the city's 14
 * areas in stage order (Shibuya Terminal 2 ... Skyscraper District 15). */
#define ACH_AREAS 16
#define ACH_CITY_AREAS 14
#define ACH_SOULS_MAX 256 /* graffiti designs in the progress object's sets */
#define ACH_MAX 96        /* room for the list (achkit_count) */
#define ACH_STORY_DONE 9  /* the chapter count at the staff roll and after it (0x54300) */
#define ACH_CHARACTERS 24 /* bits 0-23 of the unlocked characters (the select screen's list, 0x1FF4F8) */

typedef enum AchKind {
    ACH_AREA_TAGS,    /* every tag in area `arg` */
    ACH_AREA_SOULS,   /* every graffiti soul in area `arg` */
    ACH_SOULS,        /* `goal` souls anywhere (0: all of them) */
    ACH_ALL_TAGS,     /* every tag in every city area */
    ACH_CHARACTER,    /* character `arg` unlocked (its bit) */
    ACH_CHARACTERS_N, /* `goal` characters unlocked (the 3 you start with count) */
    ACH_CHAPTER,      /* chapter `arg` finished */
    ACH_COMBO_MULT,   /* a combo's multiplier reaching `goal` */
    ACH_COMBO_TRICKS, /* `goal` tricks in one combo */
    ACH_COMBO_POINTS, /* a combo worth `goal` points */
    ACH_RACE_NO_BOOST, /* a race won without boosting once (AchSnapshot.race_clean_win) */
} AchKind;

typedef struct AchDef {
    const char *key; /* in achievements.ini; never changes once released */
    AchKind kind;
    int arg, goal;
    const char *title, *desc; /* as the page and the banner show them (the user's wording, 2026-12-14) */
} AchDef;

int achkit_count(void);
const AchDef *achkit_def(int i);

/* The Achievements page's groups (its tabs), in order: Graffiti, Graffiti Souls, Characters, Story, Skill. */
#define ACH_GROUPS 5
int achkit_group(int i);
const char *achkit_group_name(int group);

/* The trophy wall: from tile `idx` of `count` in rows of `cols`, the tile a move goes to (dx, dy: -1, 0 or 1).
 * Left and right step along the row and stop at its ends; up and down change row, and a move down past the
 * last tile lands on the last one. */
int achkit_grid_move(int idx, int count, int cols, int dx, int dy);

/* The game's area number for a stage (hudkit_area_name's numbers): 1 the Garage, 2-15 the city, -1 none (a park). */
int achkit_area_of_stage(int stage);
/* The stage of a city area (2-15), -1 for others. */
int achkit_stage_of_area(int area);

/* A character's name, by its bit (the game's English names at 0x221630, in the same order); 0 past the last. Whether
 * they join in the story (1) or for a Jet rank in a Test Run after it (0). */
const char *achkit_character_name(int id);
int achkit_character_in_story(int id);

/* Its name and one line on how to earn it, in English. */
void achkit_text(int i, char *name, int name_cap, char *desc, int desc_cap);

/* What ReJet read from the game: what it's saved (the progress object at 0x1F5C50) and what's on screen. */
typedef struct AchSnapshot {
    int have_save;                  /* a game is loaded: the fields below it are read */
    unsigned graffiti[8];           /* graffiti owned (+0xF8): a soul gives its design */
    unsigned characters;            /* characters unlocked (+0x14) */
    int mission;                    /* the story's mission, as its file's number (+0x08: 110 is mssn0110) */
    int chapter;                    /* the story's chapter (+0x04): 1 in a new game, one more as each ends */
    const int *soul_area;           /* each design's area (the game's table at 0x1FE900; -1: not a soul), or 0 */
    int in_story;                   /* playing a story mission (not versus, practice or a test run) */
    int stage, tags_done, tags_total; /* the area played and its tags (the HUD's count; stage -1: none) */
    int save_tags_done, save_tags;  /* its save-point tags, which that count leaves out */
    int combo_mult, combo_tricks, combo_points; /* the combo on screen */
    int flow_state;                 /* the story mission's state (the game-flow object's +0x5C; -1: none) */
    int race_mode;                  /* the race timer's mode: 3 racing, 6 finished; -1 when no timer is shown */
    int boosting;                   /* the player is boosting now (the game draws its boost effect) */
    int race_clean_win;             /* set by achkit_race: a race was just won without boosting */
} AchSnapshot;

/* One race at a time, for "won without boosting": a race starts when the timer starts (mode 3), any boost marks it,
 * and the story mission's end states tell a win (24-29: the timer then finishes, mode 6, and the story moves on) from a
 * loss (20-23: the retry menu follows), as logged in Dogenzaka Hill's race (2026-12-17 and 2026-12-22). */
typedef struct AchRace {
    int racing;  /* a race is on */
    int boosted; /* it had a boost */
} AchRace;
/* Takes in a snapshot; returns 1 once, when a race is won with no boost in it. */
int achkit_race(AchRace *r, const AchSnapshot *s);

/* What's kept: which are unlocked, and the best tag count seen in each area (for the list's progress). */
typedef struct AchState {
    unsigned char unlocked[ACH_MAX];
    short tags_done[ACH_AREAS], tags_total[ACH_AREAS];
} AchState;

/* How far along `i` is, as `*cur` of `*goal` (goal 0: nothing to show yet, such as an area not visited). */
void achkit_progress(int i, const AchState *st, const AchSnapshot *s, int *cur, int *goal);

/* Takes in a snapshot: records tag counts and unlocks what it shows done. Writes the new ones' indices to `out`
 * (up to `cap`) and returns how many there were. */
int achkit_update(AchState *st, const AchSnapshot *s, int *out, int cap);
/* Whether two states differ in anything the file keeps (so a new tag count is saved too, not only unlocks). */
int achkit_changed(const AchState *a, const AchState *b);

/* How many are unlocked. */
int achkit_unlocked(const AchState *st);

/* The file (achievements.ini beside rejet.ini): "key=1" for each unlocked one and "tagsN=done/total" for area N, under
 * [Achievements], and last "check=" with a checksum of the lines above it (the user, 2026-12-14: no unlocking by
 * editing the file). The checksum only stops casual edits: ReJet is open source and offline, so it can't stop more.
 * Reading skips lines it doesn't know and blank lines, and doesn't mind CRLF or LF; writing returns the length, or -1
 * if `cap` is too small. */
enum { ACH_FILE_CHANGED = -1, ACH_FILE_NONE = 0, ACH_FILE_OK = 1 };
/* ACH_FILE_OK: read. ACH_FILE_NONE: empty or no file. ACH_FILE_CHANGED: edited outside ReJet (no checksum or a wrong
 * one); `st` is left empty, to be rebuilt from the save. */
int achkit_read(AchState *st, const char *text);
int achkit_write(const AchState *st, char *out, int cap);
/* The checksum of `text`'s lines up to a "check=" line (blank lines and CRs left out). */
unsigned achkit_check(const char *text);
