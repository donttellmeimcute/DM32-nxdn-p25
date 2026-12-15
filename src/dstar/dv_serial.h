// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 KC2IDB
#ifndef DSTAR_DV_SERIAL_H
#define DSTAR_DV_SERIAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { DV_PORT_OFF, DV_PORT_PENDING, DV_PORT_ON, DV_PORT_LOSS } dv_port_state_t;

// Task context only. A request takes effect at the next idle host boundary.
void dv_port_radio(bool running);
void dv_port_toggle(void);
dv_port_state_t dv_port_state(void);
bool dv_port_claim(bool available);
void dv_port_keyed(bool keyed);
void dv_port_input(const uint8_t *bytes, size_t n);
void dv_port_receive(const uint8_t *bytes, unsigned n, void *ctx);
void dv_port_output(uint8_t *buf, size_t size, size_t (*write_bytes)(const uint8_t *, size_t));

// Called in sequence by the modem. False keeps the normal metadata schedule.
bool dv_port_slow(uint8_t sequence, bool metadata_done, uint8_t slow[3]);

#endif
