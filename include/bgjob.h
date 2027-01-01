#pragma once
#include "types.h"

/* ════════════════════════════════════════════════════════════════════
   include/bgjob.h -- work that goes on while the person does something
   else.  v0.9.20.2.

   Kyan, 23 Dec: "when updating or using the wifi scan bt scan start
   stuff i cant do smth else at the same time same for app downloads".

   WHY IT WAS SO. Tasks switch only where nothing is half done
   (include/task.h), and a driver's or the network's wait -- sleep_ms()
   -- was not such a place. A download is thousands of those waits, so
   for as long as it ran, nothing else did.

   WHAT A JOB IS. A task of its own, with no window. In a job, and only
   in a job, sleep_ms() is a switch point: the other tasks run until the
   time is up. Nothing in the drivers changes for it; the wait they
   already make becomes somebody else's turn. It is refused, and the
   wait is an ordinary one, exactly where task_yield() refuses: a driver
   holds a shared buffer (kpoll_depth()), or kernel_poll() is running --
   and while an IP packet is half built (net/ipv4.c).

   WHAT THAT ASKS OF THE CODE UNDER IT. Between two waits of a job,
   other code may now use the same driver. Where that would hurt, the
   whole operation takes a LOCK (bg_lock):

     BGL_UDP    the one receive slot of net/udp.c: a DNS question, DHCP
     BGL_WLAN   the Wi-Fi card: starting, scanning, joining. While a job
                has it, frames other tasks send are dropped and none are
                handed out (net/netdev.c), as if the air were bad; TCP
                sends them again.

   Bluetooth has none: only jobs of kind BG_BT talk to the card, and one
   runs at a time. net/http.c keeps its buffers per job instead, so an
   app can load a page during a download.

   THE RULES
     - one job of a kind at a time; bg_start() says no to a second
     - a job draws nothing. It says how it is doing with bg_say() and
       bg_progress(); pages show that, and draw again when bg_seq()
       has changed (pxui_wait() returns by itself then)
     - a long stretch of work without a wait calls bg_breathe() now and
       then, holding nothing
     - between bg_critical(1) and bg_critical(0) the machine does not
       restart, switch off or sleep: a kernel is being written
   ════════════════════════════════════════════════════════════════════ */

enum { BG_UPDATE, BG_APPS, BG_WIFI, BG_BT, BG_NET, BG_CHAT, BG_CHATPIC, BG_FILES, BG_DEFENDER, BG_WEB, BG_KINDS };
enum { BGL_UDP, BGL_WLAN, BGL_N };

/* Run fn(arg) behind. `title` is a string literal ("Installing Paint" is
   built with bg_say). 1: it runs, or it has run: without tasks (safe
   mode, no memory) it is done here and now, as before 0.9.20.2. 0: a job
   of this kind is still going. What fn returns is bg_result(). */
int  bg_start(int kind, const char *title, int (*fn)(void *arg), void *arg);

int         bg_busy(int kind);
int         bg_any(void);              /* how many are going               */
const char *bg_title(int kind);
const char *bg_status(int kind);       /* the last bg_say(), also after    */
int         bg_pct(int kind);          /* 0..100, or -1                    */
int         bg_result(int kind);       /* of the last one that ended       */
uint32_t    bg_runs(int kind);         /* how many have ended              */
uint32_t    bg_seq(void);              /* goes up with every change        */
void        bg_poke(void);             /* pages draw again: something else they show changed */

/* From inside a job (they do nothing anywhere else). */
int  bg_in_job(void);
int  bg_slot(void);                    /* 1..TASK_JOBS in a job, else 0    */
void bg_say(const char *s);
void bg_progress(int pct);
/* A yes or no from the person: the job waits, the page or command that
   follows it asks (bg_question) and passes the answer on (bg_answer). No
   answer in ten minutes is a no. */
int  bg_ask(const char *question);
void bg_breathe(void);                 /* a turn for the others, if it is time */
uint32_t bg_fit(uint32_t *piece, uint32_t took_us);     /* v0.9.21.1: how much to do before the next one */
void bg_critical(int on);

const char *bg_question(int kind);     /* 0: it asks nothing */
void bg_answer(int kind, int yes);

/* What a job says, line by line, for a Terminal: *at starts at bg_lines()
   (or 0), and counts up. The last BG_RING lines are kept. */
uint32_t bg_lines(int kind);
int      bg_next_line(int kind, uint32_t *at, char *out, int cap);
/* A command: the job runs behind, its lines go to `line` here, and every
   other window works meanwhile. What fn returned, or BG_BUSY, or BG_LEFT:
   Ctrl+C, or the Terminal's X -- the job goes on without the command. */
#define BG_BUSY (-99)
#define BG_LEFT (-98)
int  bg_run(int kind, const char *title, int (*fn)(void *arg), void *arg, void (*line)(const char *s));

/* For a command that follows a job in a way of its own: one short wait,
   again and again. It reads the keyboard as a prompt does, because the
   Windows key, Alt+Tab and every click on a window are handled there: a
   command that only slept would keep the person from all of it. What was
   typed ahead is kept, and given back by bg_follow_end(). 1: the person
   wants the prompt back, the job goes on. */
typedef struct { int n; int key[32]; } bg_follow_t;
int  bg_follow(bg_follow_t *f);
void bg_follow_end(bg_follow_t *f);

/* Another task has it: wait for it (1), or, where nothing can switch, 0.
   The same task may take a lock again; every take needs its give. */
int  bg_lock(int l);
void bg_unlock(int l);
int  bg_lock_other(int l);             /* 1: a task that is not this one has it */

/* Before a restart, power-off or sleep: let a critical part finish. */
void bg_settle(void);
int  bg_critical_now(void);

/* kernel/pit.c's sleep_ms(): 1 if the time was given to other tasks */
int  bg_sleep(uint32_t ms);
