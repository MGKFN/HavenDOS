/* table.h -- the pinball table: where everything is, how the balls move,
   what counts. No drawing and no sound in here, so tests/test_pinball.c
   can play it on a PC. Units: the table is 404 wide and 720 high, y goes
   down, speeds are units a second. */
#ifndef TABLE_H
#define TABLE_H

#define TW 404
#define TH 720
#define BALL_R 8.0f
#define BALLS 3                          /* on the table at once */

enum { WALL, RUBBER, SLING, GATE, TARGET };                  /* GATE: only stops a ball going down */
typedef struct { float x0, y0, x1, y1, r; int kind, id; float lit; } seg_t;
typedef struct { float x, y, r, lit; } bumper_t;
typedef struct { float px, py, side, len, a, w; int up; } flipper_t;     /* side 1: points right; a: angle, w: its speed */
typedef struct { int on; float x, y, vx, vy; float still, held; } ball_t; /* held: seconds left in the lighthouse */

/* what happened, for lights and sound: table_event() gives them one by one */
enum { EV_NONE, EV_BUMPER, EV_SLING, EV_TARGET, EV_BANK, EV_LANE, EV_LANES, EV_SPIN, EV_HOLE, EV_STORM,
       EV_FLIP, EV_LAUNCH, EV_SAVED, EV_LOST, EV_OVER, EV_TILT, EV_EXTRA, EV_WALL };

#define NTARGET 4
#define NLANE 3
typedef struct {
    ball_t  ball[BALLS];
    long    score, best;
    int     left, playing;               /* balls still to come, this one not counted */
    int     mult, visits, storm;         /* x1..x6; lighthouse visits 0..2; 1 while more than one ball */
    int     target[NTARGET], lane[NLANE];
    float   lane_lit[NLANE], spin, spin_v, hole_lit;
    float   save;                        /* seconds in which a lost ball comes back */
    float   plunge;                      /* 0..1 */
    int     pulling, tilt, extra;
    float   nudges, push;                /* how much it was shaken; which way, a moment */
    float   feed;                        /* seconds until the next storm ball comes */
    int     feeds;
    char    note[40]; float note_t;      /* a line for the player */
} table_t;

extern table_t   T;
extern seg_t     g_seg[]; extern int g_nseg;
extern bumper_t  g_bump[3];
extern flipper_t g_flip[2];
extern const float LANE_X[NLANE + 1];
#define LANE_Y0 104.0f
#define LANE_Y1 142.0f
#define HOLE_X 316.0f
#define HOLE_Y 300.0f
#define SPIN_X 40.0f
#define SPIN_Y 300.0f
#define LANE_IN 358.0f                   /* the plunger's lane: from here to 386 */

void table_new(void);                    /* a new game */
void table_run(float seconds);
void table_flip(int side, int up);       /* side 0 left, 1 right */
void table_nudge(void);
int  table_event(float *x, float *y);    /* EV_..., 0 when there are no more */
#endif
