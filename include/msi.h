#pragma once
/* v0.9.18: local APIC + MSI. See kernel/msi.c. */
#include "types.h"
#include "pci.h"
#define MSI_VEC_BASE 0x50
#define MSI_SLOTS    8
int         lapic_init(void);
int         lapic_ok(void);
void        lapic_eoi(void);
int         msi_capable(const pci_dev_t *p);
/* Returns a slot (>= 0) or -1. `ack` runs in interrupt context: MMIO only. */
int         msi_enable(const pci_dev_t *p, const char *name, void (*ack)(void *), void *arg);
void        msi_disable(int slot);
void        msi_restore_all(void);
void        msi_dispatch(int slot);            /* kernel/idt.c */
int         msi_take(int slot);                /* 1 if it fired since the last take (or no MSI) */
uint32_t    msi_count(int slot);
int         msi_slots(void);
const char *msi_name(int slot);
