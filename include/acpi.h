/* include/acpi.h -- v0.9.15: ACPI, as far as power off needs it (kernel/acpi.c) */
#ifndef ACPI_H
#define ACPI_H
#include "types.h"

/* Called for each multiboot memory-map entry; keeps the ACPI ones (3, 4). */
void acpi_note_region(uint64_t base, uint64_t len, uint32_t type);
/* Finds the FADT and \_S5; logs what it found. */
void acpi_init(void);
int  acpi_can_poweroff(void);
/* ACPI S5. Returns only if the machine is still on. */
void acpi_poweroff(void);
/* What was found, a line at a time (the `acpi` command). */
void acpi_describe(void (*line)(const char *s));

#endif
