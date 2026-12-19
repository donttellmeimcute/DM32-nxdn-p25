// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#ifndef DV_BENCH
#define DV_BENCH
#include "dv.h"
typedef bool (*bench_poll)(void);
unsigned bench_p2(unsigned channel,bench_poll stop);
unsigned bench_loop(dv_mode mode,bench_poll stop);
#endif
