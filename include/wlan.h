/* wlan.h -- v0.9.18.7: one Wi-Fi interface for the shell, whichever card
 * is in the machine.
 *
 * Three drivers sit behind it: drivers/mt7902.c (MediaTek MT7902, PCIe, the
 * HP's own card), drivers/rtw8821cu.c (Realtek RTL8821CU, USB) and
 * drivers/qca9377.c (Qualcomm Atheros QCA9377, PCIe, v0.9.21.5). The
 * shell, Settings, the Wi-Fi manager and the Start menu call wlan_*, and
 * drivers/wlan.c picks the driver: the one already running, else a Realtek
 * adapter on USB, else the MediaTek or Qualcomm card on PCI.
 */
#ifndef WLAN_H
#define WLAN_H
#include <stdint.h>

typedef void (*wlan_line_fn)(const char *s);

int  wlan_present(void);            /* a card one of the drivers can run */
int  wlan_firmware_ready(void);     /* MT7902: /FIRMWARE fetched; the others: built in */
const char *wlan_card_name(void);

int  wlan_probe(int do_reset, wlan_line_fn line);
int  wlan_start(wlan_line_fn line);
int  wlan_fetch(wlan_line_fn line);
int  wlan_sizes(wlan_line_fn line);
int  wlan_status(wlan_line_fn line);
int  wlan_scan_quick(const uint8_t *ch, int n, wlan_line_fn line);   /* v0.9.19 */
int  wlan_bss_channel(const char *ssid);                           /* v0.9.19: 0 = not heard */
int  wlan_scan(wlan_line_fn line);
int  wlan_join(const char *ssid, const char *pass, wlan_line_fn line);
int  wlan_join_pmk(const char *ssid, const uint8_t pmk[32], wlan_line_fn line);
int  wlan_net_security(const char *want, wlan_line_fn line);
int  wlan_disconnect(wlan_line_fn line);
int  wlan_service(uint16_t *reason);

int  wlan_running(void);
int  wlan_connected(void);
const char *wlan_ssid(void);
int  wlan_signal(void);
int  wlan_link_fast(void);
int  wlan_netdev(void);
int  wlan_current_pmk(uint8_t out[32]);
int  wlan_scan_count(void);
int  wlan_scan_entry(int i, char name[33], int *rssi, int *locked, int *joinable);

void wlan_set_fast(int on);
int  wlan_fast(void);
void wlan_set_rate_auto(int on);
int  wlan_rate_auto(void);

#endif
