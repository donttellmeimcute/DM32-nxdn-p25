// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 KC2IDB
#include "dv_serial.h"
#include "dv_stream.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t output[1024];
static size_t used;

// Force short writes to exercise the host drain path.
static size_t write_two(const uint8_t *data, size_t n)
{
	if (n > 2)
		n = 2;
	assert(used + n <= sizeof output);
	memcpy(output + used, data, n);
	used += n;
	return n;
}

static void drain(void)
{
	uint8_t buf[7];
	for (unsigned i = 0; i < 140; ++i)
		dv_port_output(buf, sizeof buf, write_two);
}

static void feed(dstar_stream_t *r, const uint8_t *data, unsigned bits)
{
	for (unsigned i = 0; i < bits; ++i)
		dstar_stream_bit(r, (data[i / 8] >> (i % 8)) & 1u);
}

static void test_transfer(void)
{
	uint8_t data[73], opening[DSTAR_OPEN_BYTES], slow[3], air[12], voice[9] = {0};
	const dstar_header_t header = {0};
	const dstar_stream_ops_t ops = {.simple_data = dv_port_receive};
	dstar_stream_t r;
	dstar_stream_init(&r, &ops, NULL);
	dstar_open_bits(&header, opening);
	feed(&r, opening, DSTAR_OPEN_BITS);
	for (unsigned i = 0; i < sizeof data; ++i)
		data[i] = (uint8_t)('A' + i % 26);
	dv_port_input(data, sizeof data); // Unkeyed input must never be sent later.
	dv_port_keyed(true);
	assert(!dv_port_slow(1, true, slow));
	dv_port_input(data, sizeof data);
	for (unsigned cycle = 0; cycle < 4; ++cycle) {
		for (unsigned seq = 0; seq < DSTAR_SUPERFRAME_FRAMES; ++seq) {
			memset(slow, 0x66, sizeof slow);
			bool serial = dv_port_slow(seq, cycle > 0, slow);
			assert(serial == (seq != 0 && (cycle == 1 || cycle == 3)));
			dstar_frame_encode(air, voice, slow, seq);
			feed(&r, air, DSTAR_FRAME_BITS);
		}
	}
	dv_port_keyed(false);
	drain();
	assert(used == sizeof data && !memcmp(data, output, used));
	assert(dv_port_state() == DV_PORT_ON);
}

int main(void)
{
	dv_port_toggle();
	assert(!dv_port_claim(true)); // No radio.
	dv_port_radio(true);
	dv_port_toggle();
	assert(!dv_port_claim(false)); // Another protocol owns the cable.
	assert(!dv_port_claim(true));  // No deferred takeover.
	dv_port_toggle();
	assert(dv_port_claim(true));
	test_transfer();

	// Exercise wraparound and overflow with partial writes.
	uint8_t bytes[5] = {1, 2, 3, 4, 5};
	used = 0;
	for (unsigned i = 0; i < 52; i++)
		dv_port_receive(bytes, sizeof bytes, NULL);
	assert(dv_port_state() == DV_PORT_LOSS);
	drain();
	assert(used == 255);
	for (unsigned i = 0; i < used; i++)
		assert(output[i] == bytes[i % 5]);

	dv_port_toggle();
	dv_port_toggle();
	assert(dv_port_claim(true));
	const uint8_t reserved[] = {0, 0x11, 0x13, 0x76, 0x84, 0xe7, 0xfe};
	uint8_t slow[3];
	dv_port_keyed(true);
	dv_port_input(reserved, sizeof reserved);
	assert(!dv_port_slow(1, true, slow) && dv_port_state() == DV_PORT_LOSS);
	dv_port_input(bytes, sizeof bytes);
	dv_port_keyed(false);
	dv_port_keyed(true);
	assert(!dv_port_slow(1, true, slow));
	dv_port_receive(bytes, sizeof bytes, NULL);
	dv_port_radio(false);
	assert(!dv_port_claim(true));
	drain();
	assert(used == 255);
	puts("D-STAR serial session, framing, partial writes and queue limits passed");
}
