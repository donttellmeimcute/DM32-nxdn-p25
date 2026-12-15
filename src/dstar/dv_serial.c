// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 KC2IDB
// A single local D-STAR session. No code here can start or extend a transmission.
#ifndef DV_SERIAL_TEST
#include "config.h"
#endif
#if CONFIG_DSTAR_SERIAL
#include "dv_serial.h"
#include "dv_frame.h"
#include <string.h>
#ifdef DV_SERIAL_TEST
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
#else
#include "FreeRTOS.h"
#include "task.h"
#endif

// Radio, modem, host and UI tasks share these small queues. Never hold the
// critical section over a port write, a wait or a radio operation.
typedef struct {
	uint8_t bytes[256], head, tail;
} fifo_t;
static fifo_t rx, tx;
static bool running, keyed, use_cycle, repeat_header;
static uint8_t block[6];
static dv_port_state_t state;
static unsigned generation;

static void reset_tx(void)
{
	tx.head = tx.tail = 0;
	use_cycle = repeat_header = false;
	keyed = false;
}

static void close_port(void)
{
	reset_tx();
	rx.head = rx.tail = 0;
	state = DV_PORT_OFF;
	generation++;
}

void dv_port_radio(bool on)
{
	taskENTER_CRITICAL();
	close_port();
	running = on;
	taskEXIT_CRITICAL();
}

void dv_port_toggle(void)
{
	taskENTER_CRITICAL();
	if (state != DV_PORT_OFF)
		close_port();
	else if (running)
		state = DV_PORT_PENDING;
	taskEXIT_CRITICAL();
}

dv_port_state_t dv_port_state(void)
{
	taskENTER_CRITICAL();
	dv_port_state_t result = state;
	taskEXIT_CRITICAL();
	return result;
}

bool dv_port_claim(bool available)
{
	taskENTER_CRITICAL();
	if (state == DV_PORT_PENDING)
		state = available ? DV_PORT_ON : DV_PORT_OFF;
	if (!available && state != DV_PORT_OFF)
		close_port();
	bool active = state >= DV_PORT_ON;
	taskEXIT_CRITICAL();
	return active;
}

void dv_port_keyed(bool on)
{
	taskENTER_CRITICAL();
	if (!on && keyed && tx.head != tx.tail)
		state = DV_PORT_LOSS;
	reset_tx();
	keyed = on && state >= DV_PORT_ON;
	taskEXIT_CRITICAL();
}

static void put(fifo_t *q, const uint8_t *bytes, size_t n)
{
	if (n > (uint8_t)(q->tail - q->head - 1)) {
		state = DV_PORT_LOSS;
		return;
	}
	while (n--)
		q->bytes[q->head++] = *bytes++;
}

void dv_port_receive(const uint8_t *bytes, unsigned n, void *ctx)
{
	(void)ctx;
	taskENTER_CRITICAL();
	if (state >= DV_PORT_ON)
		put(&rx, bytes, n);
	taskEXIT_CRITICAL();
}

void dv_port_output(uint8_t *buf, size_t size, size_t (*write_bytes)(const uint8_t *, size_t))
{
	taskENTER_CRITICAL();
	unsigned epoch = generation;
	size_t n = (uint8_t)(rx.head - rx.tail);
	if (n > size)
		n = size;
	for (size_t i = 0; i < n; i++)
		buf[i] = rx.bytes[(uint8_t)(rx.tail + i)];
	taskEXIT_CRITICAL();
	if (n) {
		size_t sent = write_bytes(buf, n);
		taskENTER_CRITICAL();
		if (generation == epoch && sent <= n)
			rx.tail += sent;
		taskEXIT_CRITICAL();
	}
}

void dv_port_input(const uint8_t *bytes, size_t n)
{
	// The host supplies a JARL 6.2 stream. Reject reserved characters
	// rather than inventing an escape protocol the other radio cannot read.
	taskENTER_CRITICAL();
	if (keyed) {
		for (size_t i = 0; i < n; i++) {
			switch (bytes[i]) {
			case 0x00: case 0x11: case 0x13: case 0x76: case 0x84: case 0xe7: case 0xfe:
				state = DV_PORT_LOSS;
				break;
			default:
				put(&tx, bytes+i, 1);
			}
		}
	}
	taskEXIT_CRITICAL();
}

bool dv_port_slow(uint8_t sequence, bool metadata_done, uint8_t slow[3])
{
	taskENTER_CRITICAL();
	if (sequence == 1) {
		// Never split a header or preempt text/GPS. Give every other
		// available cycle back to the normal repeated radio header.
		use_cycle = keyed && metadata_done && !repeat_header && tx.head != tx.tail;
		repeat_header = use_cycle;
	}
	bool active = use_cycle && sequence > 0 && sequence < DSTAR_SUPERFRAME_FRAMES;
	if (active) {
		if (sequence & 1u) {
			uint8_t payload[5];
			unsigned n = 0;
			while (n < sizeof payload && tx.tail != tx.head)
				payload[n++] = tx.bytes[tx.tail++];
			if (!dstar_simple_block(block, payload, n))
				memset(block, 0x66, sizeof block);
		}
		memcpy(slow, block + ((sequence & 1u) ? 0 : 3), 3);
	}
	taskEXIT_CRITICAL();
	return active;
}
#endif
