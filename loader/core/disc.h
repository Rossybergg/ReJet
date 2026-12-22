/* Which disc's Default.xbe is running, and where our addresses are on it.
 *
 * Every game and library address in the loader is our PAL disc's (config/xbe.sha1), written GA(0x...) or an XDK_*
 * name. On another disc they are translated through a table made from the two XBEs by tools/discmap.py
 * (tools/loader/gen_disc_maps.py writes disc_maps.gen.c, holding only the addresses the loader uses). */
#pragma once

typedef struct DiscAddr {
    unsigned pal, here;
} DiscAddr;

typedef struct DiscInfo {
    const char *name;            /* "PAL", "US" */
    unsigned char xbe_sha1[20];  /* its Default.xbe */
    const DiscAddr *map;         /* sorted by pal; NULL for PAL (addresses as written) */
    unsigned count;
    int experimental;            /* only with REJET_OTHERDISCS=1 until play-checked */
} DiscInfo;

/* The disc with this Default.xbe, or NULL. Experimental discs only when allowed. */
const DiscInfo *disc_find(const unsigned char *xbe_file, unsigned long xbe_size);
/* Chooses the running disc (from hle_apply); NULL resets to PAL. */
void disc_select(const DiscInfo *disc);
const DiscInfo *disc_current(void);
/* The title ID from the running Default.xbe's certificate (its saves are in UDATA\<title ID>): 49470018 on our
 * PAL disc, 5345000A on the US one. Set by disc_find; PAL's until then. */
unsigned disc_title_id(void);
void disc_set_title_id(unsigned id);
/* An XBE file's title ID (its certificate's, at +8), or 0 if the header doesn't hold one. */
unsigned disc_xbe_title_id(const unsigned char *xbe, unsigned long size);
/* Which disc for logs, bug reports and the menu's build line: "PAL, title 49470018". Crash addresses and
 * captures are the running disc's, so every report says which. */
const char *disc_label(void);

/* Our PAL address on the running disc. An address the table lacks is a bug (the generator checks every GA() and
 * XDK_ use): it is logged once and given back unchanged. */
unsigned disc_addr(unsigned pal);
/* Looks an address up in one table: the translated address, or 0 if absent (for tests). */
unsigned disc_lookup(const DiscAddr *map, unsigned count, unsigned pal);

/* GA: a PAL address used now, translated. PA: one kept in a table (a static initialiser can't translate), which
 * must go through GA (or disc_addr) where it is used; both tell the generator the address is needed. */
#define GA(pal) disc_addr(pal)
#define PA(pal) (pal)

/* The tables (disc_maps.gen.c). */
extern const DiscInfo g_discs[];
extern const unsigned g_disc_count;
