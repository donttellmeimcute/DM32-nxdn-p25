<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (c) 2026 lyra XE1POC -->

# Experimental receive gain from 600 to 900 MHz

Standard DM32 builds and the P25 Phase 2 profile include this setting by default.
For a comparison build with the original gain, pass `--no-weak-uhf-rx` to
`tools/build_current.py` and keep the same profile. Use separate build trees.
The trial is unverified on hardware. It cannot correct loss ahead of the receiver,
an unlocked synthesizer, multipath, or a poor antenna match.

A normal receiver status poll can request more gain between 600 and 900 MHz
inclusive when the RSSI is at or below −100 dBm and the PLL indicates lock.
Reg. 0x13 must read back a known normal setting. The trial uses 0x03BF for
0x037E and 0x03FF for 0x03DF. These words come from the FD6818 driver's
gain table. Its relative steps are uncalibrated for this use. Unknown register
values, AM, a failed RF probe, and uninitialized RSSI do not trigger the change.
At −80 dBm or above the original word is restored. The gap between thresholds
limits switching. Changing modes, retuning, sleeping or leaving RX also restores
the original setting. This changes neither the RSSI conversion nor the audio
gain, squelch, synthesizer tables, transmit limits, or alignment data.

Compare with the original gain on the same receiver with the antenna, position,
channel, and settings unchanged. Alternate builds and count valid control data,
loss of synchronization, and missed calls over equal listening intervals.
An idle channel checks for false stops. Gain can raise noise or worsen overload.
Do not interpret a higher indicated signal level as a sensitivity improvement.
A calibrated RF source and error-rate measurement are needed to quantify it.

The simulated transceiver tests run in the prepared tree with
`make -C tests/host fd6818Test && tests/host/fd6818Test`.
