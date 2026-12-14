/* The game's per-mission flow object (docs/SUBSYSTEMS.md, "Areas, stages and missions"): which one is current, its
 * state, the missions the game has loaded, and the debug menu's area jump. */
#pragma once

/* Wraps the flow's state handlers (once; returns 1 when they are wrapped). Done at start-up for REJET_STAGELOG, and
 * when the debug menu is unlocked. */
int flow_install(void);
/* Whether the flow's state changes are logged (the Area log: REJET_STAGELOG or the debug menu). */
void flow_set_logging(int on);

typedef struct FlowStatus {
    int known;                /* a flow object has been seen */
    unsigned long state;      /* its state (+0x5C) */
    unsigned long mission;    /* its mission, packed (+0x58) */
    unsigned long stable;     /* frames since its state last changed */
    int jump_pending;         /* an area jump is waiting for play */
    const char *waiting;      /* why it's still waiting (for the Area info panel), or "" */
    unsigned long last_run;   /* frames since the flow's update last ran */
} FlowStatus;
void flow_status(FlowStatus *out);

/* The missions the game has loaded this session, packed as it passed them (first seen first); returns how many. */
int flow_missions(unsigned long *out, int cap);

/* Asks for an area jump to `packed`: done the way leaving an area does, as soon as the flow is in play. */
void flow_request_jump(unsigned long packed);
/* Drops a waiting area jump. */
void flow_cancel_jump(void);
