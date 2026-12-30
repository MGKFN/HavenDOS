#include "../include/kpoll_asm.h"
#include "../include/keys.h"
#include "../include/io.h"
#include "../include/types.h"
#include "../include/klog.h"
extern void sleep_ms(uint32_t ms);

extern void irq_register(int, void(*)(void));
extern void vga_flush(void);
extern void mouse_feed(uint8_t data);
extern int  mouse_takes(uint8_t sc);

#define KBD_BUF 256
/* Drained from the two read paths below: no interrupt, no timer,
   the same rule every driver in this tree follows. */
extern void usb_hid_poll(void);

static char kbd_buf[KBD_BUF];
static volatile int kbd_head=0, kbd_tail=0;   /* the IRQ writes kbd_head */
static int  shift=0, shift_l=0, shift_r=0, ctrl=0, caps=0, e0=0;
/* v0.9.6: Alt, for Alt+Tab. PS/2 left (38) and right (E0 38) tracked
   apart for the same reason the shifts are; USB reports its own in the
   modifier byte (keyboard_usb_mods()). */
static int  alt_l=0, alt_r=0, alt_usb=0;
/* v0.9.21.1: Caps Lock is ONE state for every keyboard (PS/2 here, USB and
   Bluetooth through kbd_caps_press()), and the light on each follows it.
   Nothing ever switched the light until now, and on USB and Bluetooth the
   key did nothing at all. caps_held: PS/2 repeats a held key, which must
   not turn it on and off again. */
static int  caps_held=0;
static void led_kick(void);
int  kbd_caps(void){ return caps; }
void kbd_caps_press(void){ caps=!caps; }     /* the lights follow by themselves */
/* v0.9.21.2: Num Lock. The number pad of a PS/2 keyboard was arrows only, its
   Num Lock key did nothing, and on USB and Bluetooth (usb/hid.c) the whole pad
   was dead. Two states, not one: a USB or Bluetooth keyboard starts with
   digits, as people expect. A PS/2 one starts with arrows, as before: on
   small laptops Num Lock turns part of the letters into a number pad, and
   then nobody can type a password. Shift gives the other meaning. */
static int  num_ps2=0, num_usb=1, num_held=0;
int  kbd_num(void){ return num_usb; }
void kbd_num_press(void){ num_usb=!num_usb; }
static int  gui_down=0, gui_used=0;   /* v0.9.19.2: the Windows key held, and whether a key went with it */

static const char sc_lo[128]={
    0,27,'1','2','3','4','5','6','7','8','9','0','-','=','\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,'\\','z','x','c','v','b','n','m',',','.','/',0,
    '*',0,' ',0,0,0,0,0,0,0,0,0,0,0,0,
    0,'7','8','9','-','4','5','6','+','1','2','3','0','.',0,0,0,0,0
};
static const char sc_hi[128]={
    0,27,'!','@','#','$','%','^','&','*','(',')','_','+','\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,'A','S','D','F','G','H','J','K','L',':','"','~',
    0,'|','Z','X','C','V','B','N','M','<','>','?',0,
    '*',0,' ',0,0,0,0,0,0,0,0,0,0,0,0,
    0,'7','8','9','-','4','5','6','+','1','2','3','0','.',0,0,0,0,0
};

/* v0.9.20.2: Shift, Ctrl and Alt as they were when each key went in: an
   app that is busy reads Ctrl+End after Ctrl has been let go. */
static uint8_t kbd_mod[KBD_BUF], g_key_mods;
int keyboard_mods(void);
int keyboard_key_mods(void){ return g_key_mods; }     /* of the key read last */

/* one more for every key, down, held or up: shell/powermgr.c sees from it
   that somebody is there */
static volatile uint32_t g_key_seen;
uint32_t keyboard_seen(void){ return g_key_seen; }
static void push_key(int c){
    g_key_seen++;
    kbd_mod[kbd_head]=(uint8_t)keyboard_mods();
    /* v0.9.7.8: Ctrl+A IS 0x01, and 0x01 is this ring's marker for an
       extended key. Pushed bare, the read side took it for a marker and
       ate the next key as its payload -- or, with nothing after it, sat
       waiting for one -- so Ctrl+A never reached Notepad (Kyan, 24 Nov).
       It goes in escaped now, as the pair 0x01 0x00, and the read side
       turns a 0x00 payload back into a plain 0x01. No key code is 0x100. */
    if(c==0x01) c=0x100;
    if(c>0xFF){
        /* v0.7.12: the two bytes of an extended key were pushed with a
           separate full/empty test each.  If the ring filled between them the
           0x01 marker went in and the keycode did not, so the next ordinary
           character read was consumed as an arrow-key payload and every read
           after it was shifted by one.  Reserve both slots up front. */
        int n1=(kbd_head+1)%KBD_BUF;
        int n2=(n1+1)%KBD_BUF;
        if(n1==kbd_tail||n2==kbd_tail) return;   /* no room for the pair */
        kbd_buf[kbd_head]=0x01;            kbd_head=n1;
        kbd_buf[kbd_head]=(char)(c&0xFF);  kbd_head=n2;
    } else {
        int n=(kbd_head+1)%KBD_BUF; if(n==kbd_tail)return;
        kbd_buf[kbd_head]=(char)c; kbd_head=n;
    }
}

/* v0.8.5. The one way into this queue from outside the PS/2 path.
   usb/hid.c calls it, so a key from a USB keyboard and a key from a
   PS/2 keyboard are indistinguishable by the time anything reads them
   -- including the extended codes for the arrows, which usb/hid.c
   takes from the table below rather than inventing its own. */
void keyboard_inject(int c){ push_key(c); }

/* ── v0.9.20: THE KEYS THEMSELVES, DOWN AND UP ────────────────────────
   Everything above this driver gets characters, and repeats while a key
   is held. A game needs to know that a key is DOWN and when it comes UP,
   several at once. While an app asks for it (shell/nativeapp.c), every
   key also goes into this ring as a set 1 scan code (bit 7 set for the
   E0 keys) and an up/down flag -- as well as, not instead of, the
   character. usb/hid.c feeds the same ring from its reports. */
#define RAW_N 64u
static volatile uint16_t raw_q[RAW_N];
static volatile uint32_t raw_w, raw_r;
static int raw_users;
int  kbd_raw_start(void){ if(!raw_users++) raw_r = raw_w; return raw_users; }
void kbd_raw_stop(void){ if(raw_users > 0) raw_users--; }
void kbd_raw_put(int code, int down){
    extern int wm_busy_now(void) __attribute__((weak));
    g_key_seen++;
    if(!raw_users) return;
    /* v0.9.21.3: what is typed into Start or a menu is not for the game
       behind it: the Esc that closed Start opened DOOM's menu too */
    if(down && wm_busy_now && wm_busy_now()) return;
    if(raw_w - raw_r >= RAW_N) raw_r++;            /* the oldest goes */
    raw_q[raw_w % RAW_N] = (uint16_t)((code & 0xFF) | (down ? 0x100 : 0));
    raw_w++;
}
int  kbd_raw_get(int *code, int *down){
    if(raw_r == raw_w) return 0;
    uint16_t v = raw_q[raw_r % RAW_N]; raw_r++;
    *code = v & 0xFF; *down = v >> 8;
    return 1;
}

static void process_sc(uint8_t sc){
    g_key_seen++;
    if(sc==0xE0){e0=1;return;}
    /* 0xFA=ACK, 0xFF=reset, 0x00=error - discard these.
       NOTE: 0xAA is the BREAK scancode for left shift (0x2A|0x80)
       so we must NOT discard it here - it falls through to rel logic. */
    if(sc==0xFA||sc==0xFF||sc==0x00)return;
    int rel=(sc&0x80); sc&=0x7F;
    { extern void mouse_note_typing(void); if(!rel) mouse_note_typing(); }   /* v0.9.7.10 */
    { extern void appptr_key(int sc, int e0) __attribute__((weak)); if(!rel && appptr_key) appptr_key(sc, e0); }   /* v0.9.20.2 */
    /* E0 2A / E0 36 are the fake shifts some keyboards wrap arrows in */
    if(!(e0 && (sc==0x2A || sc==0x36))) kbd_raw_put(sc | (e0 ? 0x80 : 0), !rel);
    if(e0){
        e0=0;   /* always clear - even if we don't handle this e0 sequence */
        /* v0.9.20.2: Windows + an arrow snaps the window in front */
        if(gui_down && !rel && (sc==0x4B || sc==0x4D || sc==0x48 || sc==0x50)){
            gui_used=1;
            push_key(sc==0x4B ? KEY_SNAP_LEFT : sc==0x4D ? KEY_SNAP_RIGHT : sc==0x48 ? KEY_SNAP_UP : KEY_SNAP_DOWN);
            return;
        }
        if(!rel){
            switch(sc){
                case 0x48: push_key(0x148); return; /* Up    (ext) */
                case 0x50: push_key(0x150); return; /* Down  (ext) */
                case 0x4B: push_key(0x14B); return; /* Left  (ext) */
                case 0x4D: push_key(0x14D); return; /* Right (ext) */
                case 0x47: push_key(0x147); return; /* Home  (ext) */
                case 0x4F: push_key(0x14F); return; /* End   (ext) */
                case 0x49: push_key(0x149); return; /* PgUp  (ext) */
                case 0x51: push_key(0x151); return; /* PgDn  (ext) */
                case 0x52: push_key(0x152); return; /* Ins   (ext) */
                case 0x53: push_key(0x153); return; /* Del   (ext) */
                case 0x1C: push_key('\n');  return; /* Num Enter   */
                case 0x1D: ctrl=1;          return; /* Right Ctrl  */
                case 0x35: push_key('/');   return; /* Num /       */
                case 0x38: alt_r=1; return;         /* Right Alt   */
                /* v0.8.8.4: both Windows keys, as one code. They used
                   to fall past this switch and be discarded, so the
                   key did nothing anywhere in the system. */
                case 0x37: push_key(KEY_PRTSC); return;  /* PrtSc (E0 2A E0 37), v0.9.10 */
                case 0x30: push_key(KEY_VOLUP); return; /* Volume up,   v0.9.17 */
                case 0x2E: push_key(KEY_VOLDN); return; /* Volume down */
                case 0x20: push_key(KEY_MUTE);  return; /* Mute        */
                case 0x5B: case 0x5C: gui_down=1; gui_used=0; return;   /* v0.9.19.2: on release */
            }
        } else {
            /* Break codes for extended modifier keys */
            if(sc==0x1D){ ctrl=0; return; }
            if(sc==0x38){ alt_r=0; return; }
            /* The GUI keys' releases, swallowed so a release is not
               mistaken for a second press. */
            if(sc==0x5B||sc==0x5C){ if(gui_down && !gui_used) push_key(KEY_SUPER); gui_down=0; return; }
            /* E0 AA = right-shift release on some layouts - clear shift */
            if(sc==0x36||sc==0x2A){ shift_r=0; shift_l=0; shift=0; return; }
        }
        return;
    }
    /* v0.9.19.2: Windows + a key. L locks; any key keeps the release
       from opening the start menu. */
    if(gui_down && !rel && sc!=0x2A && sc!=0x36 && sc!=0x1D && sc!=0x38){
        gui_used=1;
        if(sc==0x26) push_key(KEY_LOCK);
        else if(sc==0x2C) push_key(KEY_SNAP_MENU);     /* v0.9.20.2: Z */
        return;
    }
    /* Track left/right shift separately - explicit set/clear */
    if(sc==0x2A){shift_l=(rel?0:1);shift=(shift_l||shift_r);return;}
    if(sc==0x36){shift_r=(rel?0:1);shift=(shift_l||shift_r);return;}
    if(sc==0x1D){ctrl=(rel?0:1);return;}
    if(sc==0x38){alt_l=(rel?0:1);return;}
    /* v0.9.6: Alt+Tab is the task switcher's, not the app's. */
    if(sc==0x0F && !rel && (alt_l||alt_r)){
        push_key(shift ? KEY_TASKSW_BACK : KEY_TASKSW);
        return;
    }
    if(sc==0x3A){ if(!rel&&!caps_held) kbd_caps_press(); caps_held=!rel; return; }
    if(sc==0x45){ if(!rel&&!num_held&&!ctrl) num_ps2=!num_ps2; num_held=!rel; return; }    /* with Ctrl it is Pause */
    if(!rel && num_ps2 && !shift && sc>=0x47 && sc<=0x53){ push_key(sc_lo[sc]); return; }
    if(!rel){
        switch(sc){
            case 0x3B: push_key(0x13B); return;
            case 0x3C: push_key(0x13C); return;
            case 0x3D: push_key(0x13D); return;
            case 0x3E: push_key(alt_l||alt_r ? KEY_CLOSE : 0x13E); return;     /* v0.9.21.3: Alt+F4 */
            /* v0.9.13: F5-F10 (Haven Code runs on F5); the same codes, scan | 0x100 */
            case 0x3F: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44:
                push_key(0x100|sc); return;
            case 0x57: push_key(KEY_FULLSCREEN); return;   /* F11, v0.9.6.5 */
            case 0x1C: if(alt_l||alt_r){ push_key(KEY_FULLSCREEN); return; } break;
            case 0x48: push_key(0x148); return; /* Up    */
            case 0x50: push_key(0x150); return; /* Down  */
            case 0x4B: push_key(0x14B); return; /* Left  */
            case 0x4D: push_key(0x14D); return; /* Right */
            case 0x47: push_key(0x147); return; /* Home  */
            case 0x4F: push_key(0x14F); return; /* End   */
            case 0x49: push_key(0x149); return; /* PgUp  */
            case 0x51: push_key(0x151); return; /* PgDn  */
            case 0x52: push_key(0x152); return; /* Ins   */
            case 0x53: push_key(0x153); return; /* Del   */
        }
    }
    if(rel||sc==0||sc>=128)return;
    int us=shift;
    if(caps&&sc_lo[sc]>='a'&&sc_lo[sc]<='z')us=!us;
    char c=us?sc_hi[sc]:sc_lo[sc];
    if(!c)return;
    if(ctrl&&c>='a'&&c<='z')c=c-'a'+1;
    if(ctrl&&c>='A'&&c<='Z')c=c-'A'+1;   /* v0.9.13: Ctrl+Shift+letter too, as USB does */
    push_key((int)(unsigned char)c);
}

/* ── talking to the 8042, with the delay v0.8.5.3 paid for ──────────
   v0.8.5.2 and v0.8.5.3 were both one bug: two 8042 accesses with no
   I/O delay between them. A controller emulated in SMM -- which is
   what the HP has, because it has no real one -- had not updated its
   status register by the time the driver read it again.

   v0.8.5.3 fixed kbc_drain(), the runtime read path. It did not touch
   this function, which talked to the same controller through the same
   ports with six hand-rolled loops of the same shape:

       static void kbc_wait_wr(void){ int t=0x10000; while(t--&&(inb(0x64)&0x02)); }
       int t=0x10000; while(t--&&(inb(0x64)&0x01)) inb(0x60);
       t=0x10000; while(t--&&!(inb(0x64)&0x01));

   tests/test_kbdinit.c measured seven violations in here, and none in
   kbc_drain. Two mechanisms:

     - Touch 0x60, then read 0x64 with no delay: OBF still reads set,
       so the byte just taken is taken again. The doubling, exactly.
     - Read 0x64 twice with no delay: a polling loop reading a register
       that cannot have changed. On an emulated controller it can see a
       stale "input buffer empty" and return while the buffer is still
       full -- and the command byte written next is DROPPED. A dropped
       outb(0x64,0x60) or outb(0x60,cfg) means the config write never
       lands: no IRQ1, or scancode translation left off, on a machine
       whose only keyboard is this one.

   Six loops became these five helpers, so the next correction lands
   once. Every wait is still bounded -- a UEFI laptop may have no 8042
   at all, and an init that hangs is worse than one that gives up. */
/* v0.8.5.6: the bound lives in include/io.h beside the delay,
   because the two have to move together -- see the note there. */

/* v0.8.5.6: the delay itself now lives in include/io.h as
   i8042_delay(), because drivers/mouse.c needs exactly the same rule
   and had exactly the same bug. See the comment there. */
#define kbc_delay i8042_delay

/* The delay goes BEFORE each status read, not after it.
   Putting it after looks equivalent and is not: a helper that returns
   straight after reading 0x64 leaves the next helper free to read 0x64
   again with nothing in between, and two status reads either side of a
   call boundary are just as adjacent as two inside one loop. That left
   three violations after the first attempt at this fix. Delaying first
   makes the rule unconditional and states itself in one sentence:
   every read of 0x64 in this driver is preceded by a delay. */

/* Input buffer empty, so a command or data byte can be written. */
static int kbc_wait_write(void){
    for(int t=I8042_SPINS; t; t--){
        kbc_delay();
        if(!(inb(0x64)&0x02)) return 1;
    }
    return 0;
}

/* A byte is waiting in the output buffer. */
static int kbc_wait_read(void){
    for(int t=I8042_SPINS; t; t--){
        kbc_delay();
        if(inb(0x64)&0x01) return 1;
    }
    return 0;
}

/* Drain whatever is sitting in the output buffer. */
static void kbc_flush(void){
    for(int t=I8042_SPINS; t; t--){
        kbc_delay();
        if(!(inb(0x64)&0x01)) return;
        (void)inb(0x60);
    }
}

static void kbc_cmd(uint8_t c){ kbc_wait_write(); outb(0x64,c); }
static void kbc_send(uint8_t d){ kbc_wait_write(); outb(0x60,d); }

static uint8_t kbc_recv(void){
    if(!kbc_wait_read()) return 0xFF;
    return inb(0x60);
}

/* ── v0.9.21.1: THE CAPS LOCK LIGHT (and Num Lock) ─────────────────────────────────────
   The keyboard does not switch it: the system does, with the command 0xED
   and a second byte (bit 0 Scroll, 1 Num, 2 Caps). The keyboard answers
   each of the two with 0xFA, or 0xFE for "again". The answers arrive
   among the scancodes, so nothing here waits: kbc_drain() hands them to
   led_answer(), and led_kick() sends whatever is next when the controller
   has room. Three tries, then it is left alone until the state changes:
   a machine without a PS/2 keyboard never answers.
   Scroll stays off: the key does nothing here.
   Called with interrupts off, or from the interrupt itself. */
enum { LED_IDLE, LED_CMD, LED_DATA };            /* waiting for the answer to... */
static uint8_t  led_st = LED_IDLE, led_tries, led_byte;
static int      led_shown = -1;                  /* what the keyboard was told, -1: nothing yet */
static uint32_t led_t;
extern uint32_t get_ticks(void);
static void led_forget(void){ led_st = LED_IDLE; led_tries = 0; led_shown = -1; }
static int led_send(uint8_t b){                  /* 0: no room now, or no controller */
    kbc_delay();
    uint8_t s = inb(0x64);
    int ok = s != 0xFF && !(s & 0x02);
    if(ok){ outb(0x60, b); led_t = get_ticks(); }
    kbc_delay();                                 /* before anybody reads 0x64 again */
    return ok;
}
static void led_failed(void){
    led_st = LED_IDLE;
    if(++led_tries >= 3){ led_shown = led_byte; led_tries = 0; }     /* given up on this one */
}
static void led_kick(void){
    uint8_t want = (uint8_t)((caps ? 4 : 0) | (num_ps2 ? 2 : 0));
    if(led_st != LED_IDLE){
        if(get_ticks() - led_t < 20u) return;    /* 200 ms without an answer */
        led_failed();
    }
    if(want == led_shown) return;
    led_byte = want;
    if(led_send(0xED)) led_st = LED_CMD;
}
/* 1: this byte was an answer to the above, not a key */
static int led_answer(uint8_t b){
    if(led_st == LED_IDLE || (b != 0xFA && b != 0xFE)) return 0;
    if(b == 0xFE) led_failed();
    else if(led_st == LED_CMD){ if(led_send(led_byte)) led_st = LED_DATA; else led_failed(); }
    else { led_st = LED_IDLE; led_tries = 0; led_shown = led_byte; }
    return 1;
}

static void kbd_irq(void); /* forward declaration */
void keyboard_init(void){
    /* Reset all modifier state */
    /* v0.9.21.1: not Caps Lock -- closing the old editor comes through here,
       and it is not a key that is held */
    shift=0; shift_l=0; shift_r=0; ctrl=0; caps_held=0; num_held=0; e0=0; alt_l=0; alt_r=0;
    led_forget();
    kbd_head=0; kbd_tail=0;

    kbc_flush();

    /* Disable kbd port during init */
    kbc_cmd(0xAD);

    /* Read+modify config: enable IRQ1, keep translation ON */
    kbc_cmd(0x20);
    uint8_t cfg = kbc_recv();
    cfg |=  0x41;   /* bit0=IRQ1 enable, bit6=scancode translation ON */
    cfg &= ~0x20;   /* bit5=0: keyboard clock enabled (was ~0x10, wrong bit) */
    kbc_cmd(0x60);
    kbc_send(cfg);

    /* Enable keyboard port (clears inhibit) */
    kbc_cmd(0xAE);

    kbc_flush();

    /* Enable scanning */
    kbc_send(0xF4);
    (void)kbc_recv();            /* discard ACK */

    kbc_flush();

    irq_register(1, kbd_irq);

    /* Hard-reset all modifier state after IRQ is registered.
       UTM SE (USB→PS/2 emulation) sometimes sends shift make/break
       scancodes during GRUB handoff that arrive before kbd_irq is
       registered, leaving shift_l=1 stuck in the buffer flush above.
       Drain any remaining bytes and force-clear everything.           */
    kbc_flush();
    shift=0; shift_l=0; shift_r=0; ctrl=0; e0=0; alt_l=0; alt_r=0;
    kbd_head=0; kbd_tail=0;
}

/* Poll keyboard port, skip mouse bytes (bit5 of status = aux data).
   Also force-routes mid-packet bytes to mouse_feed regardless of bit5,
   because external mice (physical USB/BT via UTM SE → iPadOS → QEMU)
   sometimes lose bit5 on packet bytes 1 and 2 - those bytes then fall
   into process_sc and produce spurious characters (e.g. dx=0x12=18px
   right → scancode 'e').  Once mouse_cycle>0 we know the next bytes
   belong to the mouse regardless of what the status register says. */
/* ── v0.8.5.3: ONE drain, and a delay after the data port ───────────
 *
 * Two bugs lived in the pair of identical loops that used to be here,
 * and together they double every keystroke on a UEFI laptop.
 *
 * 1. NO DELAY BETWEEN THE DATA PORT AND THE STATUS PORT.
 *
 *    `inb(0x60)` then straight back to `inb(0x64)` to see whether more
 *    is waiting. A real 8042 clears the output-buffer-full bit as the
 *    data read completes, so the loop ends. A laptop with no PS/2
 *    controller at all does not have a real 8042: the firmware emulates
 *    one in SMM, and the status register is updated by a handler that
 *    has not finished running yet. OBF still reads as 1, the loop goes
 *    round, reads 0x60 again -- and an 8042 read with nothing new in it
 *    hands back THE SAME BYTE. One keypress, two scancodes.
 *
 *    The fix is the io_wait() every real 8042 driver has and this one
 *    never did. It costs about a microsecond and is invisible on
 *    hardware that was already correct, which is why QEMU never showed
 *    any of this.
 *
 * 2. TWO INDEPENDENT DRAINERS.
 *
 *    kbd_irq() is registered on IRQ1 and kbd_poll() is called from both
 *    keyboard_getchar() and keyboard_haschar(). Both read the same
 *    hardware FIFO with a check-then-act on OBF, so the poll can test
 *    the status, lose the byte to the interrupt, and then read 0x60
 *    anyway -- getting the last byte a second time.
 *
 *    So the poll now stands down while the interrupt is demonstrably
 *    doing the work, and takes over again if it goes quiet. One owner
 *    at a time.
 */
static int      g_irq_bytes;      /* bytes the IRQ path has delivered  */
static uint32_t g_irq_last;       /* ...and when, in ticks             */
extern uint32_t get_ticks(void);

int  kbd_diag;                    /* set by `kbddiag` on the cmdline   */

/* kbc_delay() is defined above, with the init helpers -- v0.8.5.3 put
   it here, where only this function could see it, which is how
   keyboard_init() kept the bug for three more releases. */

static void kbc_drain(int from_irq){
    uint8_t status;
    int guard = 64;               /* a stuck OBF must not hang the box */

    while((status=inb(0x64))&0x01){
        /* v0.9.21.9: nobody at this port. On a PC whose PS/2 was the BIOS
           pretending, it goes silent when usb/ehci_hc.c or usb/ohci_hc.c
           takes the USB controller over: every read is 0xFF then, which
           reads as "a mouse byte is waiting", for ever. */
        if(status==0xFF) break;
        uint8_t sc=inb(0x60);
        kbc_delay();              /* let the controller update 0x64 */
        if(from_irq){ g_irq_bytes++; g_irq_last = get_ticks(); }
        if(kbd_diag)
            klog(KLOG_INFO, "kbd: %2x from %s", (uint32_t)sc,
                 from_irq ? "irq" : "poll");
        if(!(status&0x20)&&led_answer(sc)) ;      /* v0.9.21.1 */
        else if((status&0x20)||mouse_takes(sc)){ mouse_feed(sc); }
        else process_sc(sc);
        if(--guard <= 0) break;
    }
}

static void kbd_poll(void){
    /* Stand down while the interrupt is doing the work. If it stops --
       masked, or a firmware that raises it once and then not again --
       take over after a second rather than leaving the machine with no
       keyboard at all. */
    if(g_irq_bytes > 0 && (get_ticks() - g_irq_last) < 100u) return;
    /* 15 Dec 2026 (found by the 64-bit beta's Python test): interrupts
       OFF while polling. The poll takes over after a second without an
       IRQ -- between two typed lines, say -- and the next key then raises
       IRQ1 as well. If it lands between this loop's read of 0x64 (OBF
       set) and its read of 0x60, the handler takes the byte, and the
       0x60 read here gets the same byte again: the 8042 keeps its last
       value in the data port. That was the first letter of a line typed
       twice ("iimport math"). With IRQ1 held off, the byte is read once,
       here, and the handler finds OBF clear. */
    uint32_t fl = kpoll_irq_save();
    kbc_drain(0);
    kpoll_irq_restore(fl);
}

/* The first word about the lights after keyboard_init() is not said here but
   where keys are read: a key let go during boot raised this interrupt in the
   middle of mouse_init(), which then took the keyboard's 0xFA for the
   controller's configuration, wrote it back, and the keyboard was off. */
static void kbd_irq(void){ kbc_drain(1); if(led_shown >= 0) led_kick(); }

/* ── v0.8.8.1: THE POLL MOVED DOWN HERE, AND THIS IS WHY ─────────────
 *
 * v0.8.8 put kernel_poll() in keyboard_waitchar()'s wait loop and
 * called that "the idle point". It is AN idle point. It is not the one
 * the desktop uses.
 *
 * Every interactive loop in shell/desktop.c reads with the NON-blocking
 * keyboard_getchar() and spins on `pause` so it can service the mouse
 * at the same time -- see the file manager at desktop.c:1941. So on the
 * desktop the bottom half never ran at all: no hot-plug, no DHCP
 * retry, no carrier, for as long as anybody was using the machine the
 * way it is meant to be used. Reported as "the polling still doesn't
 * really work", and it was right.
 *
 * Polling from here covers both: waitchar() calls getchar() in its
 * loop, so its own call is gone rather than doubled.
 *
 * NOT from keyboard_haschar(), deliberately. net/net_tick.c's DHCP
 * client calls haschar() to avoid starting a four-second blocking
 * request while somebody is typing -- and it is called FROM
 * kernel_poll(). Polling there would recurse into the reentrancy
 * guard on every DHCP poll, which is harmless but would make
 * `kpoll`'s "already polling" counter climb for a reason that is not
 * a bug, and that counter is the one the hardware test plan says
 * should stay at zero. A predicate should not have a side effect that
 * large anyway.
 *
 * It is safe to poll from a function called this often because
 * kernel_poll() refuses by itself -- it is two integer compares when
 * nothing is due, and it returns KPOLL_EBUSY while any subsystem holds
 * a shared buffer. This call site does not have to know whether it is
 * safe, which is the whole point of the guard. */
extern int kernel_poll(void);

/* ── v0.9.6: TASKS ───────────────────────────────────────────────────
 * kernel/task.c registers two hooks at task_init(). Pointers rather
 * than calls, so the suites that compile this file alone still link.
 *
 *   g_gate    asked before every read. 1: this task may have the key.
 *             0: it is behind the front -- "no key". Calling it is also
 *             where tasks switch: include/task.h says why here.
 *   g_switch  runs the Alt+Tab switcher (shell/taskswitch.c).
 *
 * KEY_TASKSW never reaches an app. It is taken here, the switcher runs,
 * and the loop goes round again -- through the gate, so a task that has
 * just been sent behind the front stops here rather than reading on. */
static int  (*g_gate)(void);
static void (*g_switch)(int back);
void keyboard_set_task_hooks(int (*gate)(void), void (*sw)(int)){
    g_gate = gate; g_switch = sw;
}
int kbd_alt(void){ return alt_l || alt_r || alt_usb; }
/* v0.9.13: Shift and Ctrl from a USB keyboard too, for keyboard_mods() */
static int shift_usb, ctrl_usb;
void keyboard_usb_mods(uint8_t mods){
    alt_usb   = (mods & 0x44) ? 1 : 0;
    shift_usb = (mods & 0x22) ? 1 : 0;
    ctrl_usb  = (mods & 0x11) ? 1 : 0;
}
/* v0.9.13: the modifiers held NOW -- an editor's Shift+arrow selects,
   Ctrl+arrow jumps a word. KMOD_* in include/keys.h. */
int keyboard_mods(void){
    return ((shift || shift_l || shift_r || shift_usb) ? 1 : 0) |
           ((ctrl || ctrl_usb) ? 2 : 0) |
           (kbd_alt() ? 4 : 0);
}

static int kbd_getchar_raw(void);
/* v0.9.6.3: the mouse in every app. shell/uimouse.c turns clicks, the
   wheel and the right button into keys for the task in front, and
   draws the pointer while it waits. A pointer, so this file still
   links alone; called with the key about to be returned, or -1. */
static int (*g_mhook)(int);
void keyboard_set_mouse_hook(int (*fn)(int)){ g_mhook = fn; }
/* v0.9.6.5: an app's window -- its title bar and the taskbar outside
   its box (shell/chrome.c). Before the mouse layer: it takes the
   full-screen key and the clicks outside the box. */
static int (*g_chook)(int);
void keyboard_set_chrome_hook(int (*fn)(int)){ g_chook = fn; }
/* v0.9.10: PrtSc -- the screenshot, wherever it is pressed (a pointer,
   so this file still links alone) */
static int (*g_shot)(const char *);
void keyboard_set_screenshot_hook(int (*fn)(const char *)){ g_shot = fn; }
/* v0.9.17: the volume keys -- +5, -5, or 0 for mute (kernel/sound.c) */
static void (*g_vol)(int);
void keyboard_set_volume_hook(void (*fn)(int)){ g_vol = fn; }

int keyboard_getchar(void){
    for(;;){
        if(g_gate && !g_gate()) return -1;
        int c = kbd_getchar_raw();
        if(c == KEY_TASKSW || c == KEY_TASKSW_BACK){
            if(g_switch) g_switch(c == KEY_TASKSW_BACK);
            continue;
        }
        if(c == KEY_PRTSC){ if(g_shot) g_shot(0); continue; }
        if(c == KEY_VOLUP || c == KEY_VOLDN || c == KEY_MUTE){
            if(g_vol) g_vol(c == KEY_VOLUP ? 5 : c == KEY_VOLDN ? -5 : 0);
            continue;
        }
        if(g_chook) c = g_chook(c);
        if(g_mhook) c = g_mhook(c);
        return c;
    }
}

/* The read without the gate, for the switcher's own loop -- it runs
 * inside keyboard_getchar() and must not recurse into it. */
int keyboard_getchar_raw(void){ return kbd_getchar_raw(); }

/* v0.9.10: Ctrl+C while a program runs (Python's KeyboardInterrupt).
   Looks through what has been typed without taking anything else out:
   if a Ctrl+C is there, the queue is emptied -- the keys typed into a
   program that is being stopped are not meant for whatever comes next
   -- and 1 comes back. Extended keys are two bytes, a 0x01 marker and
   the code, and an escaped Ctrl+A is 0x01 0x00; neither is a 0x03. */
int keyboard_take_ctrl_c(void){
    kbd_poll();
    usb_hid_poll();
    int i = kbd_tail;
    while(i != kbd_head){
        unsigned char c = (unsigned char)kbd_buf[i];
        if(c == 0x01){ i = (i + 1) % KBD_BUF; if(i == kbd_head) break; i = (i + 1) % KBD_BUF; continue; }
        if(c == 0x03){ kbd_tail = kbd_head; return 1; }
        i = (i + 1) % KBD_BUF;
    }
    return 0;
}

static int kbd_getchar_raw(void){
    kernel_poll();
    kbd_poll();
    /* v0.9.21.1: Caps Lock pressed on a USB keyboard, or a light that was
       never answered. Two compares when there is nothing to do. */
    { uint32_t fl = kpoll_irq_save(); led_kick(); kpoll_irq_restore(fl); }
    usb_hid_poll();   /* USB keyboards and mice, same queues */
    if(kbd_head==kbd_tail)return -1;
    unsigned char c=(unsigned char)kbd_buf[kbd_tail];
    g_key_mods=kbd_mod[kbd_tail];
    if(c==0x01){
        /* v0.7.12 FIX - the read side of the extended-key tear.  The old code
           advanced kbd_tail PAST the 0x01 marker and only then checked whether
           the payload byte had arrived; if it had not, it returned -1 with the
           marker already consumed.  The payload then showed up on the next
           call as a bare character, so an arrow key turned into a stray 'H' or
           'P' in whatever field had focus.  Peek first, commit only when both
           bytes are present. */
        int second=(kbd_tail+1)%KBD_BUF;
        if(second==kbd_head) return -1;          /* payload not here yet */
        unsigned char c2=(unsigned char)kbd_buf[second];
        kbd_tail=(second+1)%KBD_BUF;
        if(c2==0x00) return 0x01;              /* an escaped Ctrl+A */
        return 0x100|(int)c2;
    }
    kbd_tail=(kbd_tail+1)%KBD_BUF;
    return (int)c;
}

/* The blocking wait. It polls through keyboard_getchar(), which is
   called on every turn of the loop below -- see the note there. */
int keyboard_waitchar(void){
    vga_flush(); /* push any shadow-buffered content to real VGA before blocking */
    int c;
    int idle=0;
    while((c=keyboard_getchar())==-1){
        /* v0.9.18: rest between looks (sleep_ms halts until the next tick)
           instead of spinning, and let the power key or the lid put the
           machine to sleep while something waits for a key. Weak, so the
           suites that build this file without shell/powermgr.c link. */
        { extern void powermgr_service(void) __attribute__((weak)); if (powermgr_service) powermgr_service(); }
        sleep_ms(1);
        /* After ~2 seconds of no key activity, force-clear e0 and shift.
           On UTM SE TCG, USB key events can leave e0=1 or shift stuck
           if the break scancode was lost during a context switch.       */
        if(++idle > 2000){
            idle=0;
            e0=0;
            /* Only clear shift if BOTH left AND right report stuck —
               avoids clearing a legitimately held shift during typing.
               Since we can't distinguish, we clear if both are set
               (impossible on a real 2-key physical press simultaneously). */
            if(shift_l && shift_r){ shift_l=0; shift_r=0; shift=0; }
        }
    }
    return c;
}

int keyboard_haschar(void){
    kbd_poll();
    usb_hid_poll();   /* USB keyboards and mice, same queues */
    return kbd_head!=kbd_tail;
}
int kbd_shift(void){return shift;}
int kbd_ctrl(void){return ctrl;}
