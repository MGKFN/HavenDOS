/* bthost.h -- v0.9.20.2: Bluetooth steps 2 and 3, the host side.

   usb/btusb.c brings the MediaTek controller up and moves bytes: HCI
   commands out, events in, ACL data both ways. usb/bthost.c is
   everything above that for keyboards and mice: connections, pairing
   (Secure Simple Pairing, and the old PIN codes), the saved keys,
   L2CAP, and HID. */
#ifndef BTHOST_H
#define BTHOST_H
#include <stdint.h>

#define BTH_MAXDEV   8        /* paired devices kept */

#define BTK_OTHER    0
#define BTK_MOUSE    1
#define BTK_KEYBOARD 2
#define BTK_AUDIO    3        /* headphones, speakers: A2DP (v0.9.20.4) */

/* what usb/btusb.c hands up */
void bthost_up(void);                         /* the controller has just come up */
void bthost_down(void);                       /* gone (unplugged, turned off)     */
void bthost_event(const uint8_t *e, int n);   /* every HCI event                  */
void bthost_acl(const uint8_t *p, int n);     /* one ACL packet, header included  */
void bthost_tick(void);                       /* timers; from the pump            */

/* pairing: one at a time. `kind` is BTK_* (from the scan's class of
   device or appearance). Returns 0 when started. */
int  bthost_pair(const uint8_t addr[6], int le, int addr_type, int kind, const char *name);
/* 0 running, 1 paired and connected, <0 failed (the message says why) */
int  bthost_pair_state(void);
/* The newest message for the person ("Type 123456 on the keyboard,
   then press Enter"). `seq` changes with every new one. */
const char *bthost_message(uint32_t *seq);
void bthost_pair_cancel(void);

/* the paired devices */
int  bthost_count(void);
int  bthost_device(int i, char *name, int cap, int *kind, int *connected, const uint8_t **addr, int *le);
int  bthost_connect(int i);                   /* ask a paired device to connect   */
int  bthost_disconnect(int i);
int  bthost_forget(int i);
int  bthost_find(const uint8_t addr[6]);      /* index of a paired device, or -1  */
int  bthost_connected_count(void);

/* from usb/btusb.c: device i (0-based) of the last `bt scan` */
int  bt_found_pair_kind(int i);               /* BTK_*                            */
int  bt_pair_found(int i);                    /* bthost_pair() on it; -4 headphones */
const uint8_t *bt_found_at_addr(int i);

/* the transport, from usb/btusb.c */
int  bt_hci_queue(uint16_t op, const uint8_t *par, int plen);
int  bt_acl_send(const uint8_t *p, int n);

#endif
