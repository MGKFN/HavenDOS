#pragma once
#include "types.h"
int  atapi_init(void);
int  atapi_read_sector(uint32_t lba, void *buf);
int  atapi_read_sectors(uint32_t lba, uint32_t count, void *buf);
int  atapi_detected(void);
/* v0.9.17: a packet command that reads up to `max` bytes; bytes or -1 */
int  atapi_packet_in(const uint8_t *pkt, uint8_t *buf, uint32_t max);
