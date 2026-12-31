/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Who has a number: the list of DMR and NXDN IDs in the SPI flash (codeplug/res.h). */
#pragma once
#include <stdbool.h>
#include <stdint.h>
uint32_t ids_count(void);
/* id: a DMR ID, which P25 uses too, or, nxdn, an NXDN ID. The callsign, and "John, Canada". false: not in it */
bool ids_find(uint32_t id, bool nxdn, char call[16], char also[40]);
