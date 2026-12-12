<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (c) 2026 lyra XE1POC -->

# D-STAR DV on the DM-32UV

Build with `python3 tools/build_current.py`. Pass `--no-dstar` to build without
D-STAR. Set the station callsign in Settings → My radio → DMR ID, name, splash → Radio name
(up to eight letters and digits). In the VFO, choose Quick → Mode. To save a
memory, open Channels → Edit channel → Mode, select D-STAR on a supported
frequency and hold OK to save. The web Codeplug Editor shows D-STAR when
the radio reports the feature. The channel tag stores the mode and the
receive-only setting alongside the channel's standard frequencies.

D-STAR DV uses a nominal 6.25 kHz channel raster. The VFO's Auto step is
6.25 kHz in D-STAR; explicit step settings remain available. Quick displays
`6.25k` as a fixed nominal channel designation, not an RF filter setting.
The DM-32UV's supported narrow FM digital RF path uses the 12.5 kHz filter
profile. Do not substitute an unverified FD6818 register value or change
deviation to imitate a narrower receive filter. Occupied bandwidth and actual
filter response still require measurements on hardware.

### Gaussian transmit waveform

With D-STAR enabled, the DM32 sends the 4800-symbol/s stream through the
HR_C7000 FM sample RAM. The 8 kHz polyphase BT 0.45 shaper includes a five-tap
FIR with near-unity DC gain to reduce transition overshoot. The firmware folds
the FIR into the pulse table so it does not need a second sample history in the
interrupt. The nominal ±1.2 kHz setting uses the existing two-point modulation
calibration. The FM voice filter and pre-emphasis are bypassed.

On DM32 units with the RF-B section, D-STAR uses the raw FM RAM profile
with a BT 0.49 waveform at 8 kHz and the board's narrow-FM calibration.
When the burst ends, the board restores the receive tuning and tone input.
9V1BF helped improve D-STAR with RF captures and IC-705 interoperability testing.

The classic RF section retains the existing equalized profile. The FIR was
selected using two off-air DM32 transmissions and tested against a third
transmission held out of the fit. A separate IC-705 recording
had a 5.00 kHz occupied bandwidth at 99%. The held-out DM32 waveform narrowed
from about 10.1 to 5.0 kHz in a linear replay model. The model applies the
predistortion by convolution through the measured response and remodulates
the discriminator waveform. This predicts the effect of linear distortion.
It cannot establish the transmitter's new occupied bandwidth or correct
nonlinear or receiver-overload effects. The model carries the D-STAR header
and periodic frame syncs. Confirm RF bandwidth and voice on a physical radio.

Build with `MAKEFLAGS=CONFIG_DSTAR_TX_GMSK=n python3 tools/build_current.py
--tree build/dstar-rrc` to compare with the modem's original DMR pulse filter.

For a bench comparison, record DM32 and Icom IQ at the same tuned frequency,
receiver bandwidth and gain. Compare carrier offset, symbol deviation and
occupied bandwidth, and verify that the Icom decodes the opening header and
continuous voice.

The incoming source appears on the home screen after a valid header.
On late entry, the receiver can recover the callsign and route from a repeated
slow-data header once its CRC passes. An optional four-character MYCALL suffix
is available under Settings → My radio → D-STAR suffix. The VFO
and channels with both repeater fields blank use direct routing. With URCALL
blank, the radio sends `CQCQCQ`.

In simplex, the DM-32 sends an additional 120 ms of alternating bit sync before
the standard opening header so a receiver can settle after key-up. The microphone
queue buffers the initial speech during acquisition. The independent MMDVM replay
checks the opening callsign and routing after discarding the first 100 ms of
queued symbols. Over-the-air acquisition on the IC-705 and IC-9700 still needs
confirmation.

## External hotspot

Open Channels → Edit channel on the radio and select D-STAR in Mode. Edit
URCALL, RPT1 and RPT2 with OK, then hold OK to save the memory. The web CPS
can edit the same fields. For simplex hotspots, give the memory the same RX
and TX frequency. Copy `RPT1` and
`RPT2` from the D-Star section of the [WPSD dashboard](https://manual.wpsd.radio/modes/dstar/).
For example, use `N0CALL B` for `RPT1` when the node uses module B and `N0CALL G`
for `RPT2`. The editor pads the callsigns so the module is in the eighth column.
Use `CQCQCQ` for voice or enter `E` in URCALL for the node's echo command.
The radio sends the repeater flag even on a zero-offset memory.

The host regression decodes the routed header from the transmitted symbol
stream, receives a reply with audio, and checks legacy direct channels. Check
both directions with the physical hotspot before relying on the path.

The default DM-32UV build omits the built-in HTTP status server and the DMR
single-frequency repeater (SFR) to leave more main RAM free. CPS, APRS
transmit and receive, iGate, KISS, DMR Tier III, and the custom startup image
are available in this build.

## DV text and D-PRS

- **Settings → Location → D-STAR TX message** sets an optional message of up to
  20 characters. Save an empty message to turn it off. The codeplug keeps the
  text across power cycles. The home screen shows complete incoming messages
  during the call; **Quick → D-STAR RX (tile 9)** keeps the last received text available
  afterward.
- **Settings → Location → D-PRS on PTT** sends a GPS-A position report during a
  D-STAR transmission. It defaults to Off. Position source and ambiguity come
  from the radio's existing Location settings. A report is sent only when the
  selected source has a valid position. With both text and position enabled,
  allow about a second for the initial slow-data blocks to reach the receiver.

### Reading received text and positions

Open **Quick → D-STAR RX (tile 9)** to see the last station that supplied valid text or
position data. Select **Message** and press **OK** to read all of the text on
its own page. **Up** and **Down** scroll the page; **Back** returns to the list.

The list shows the station, message and its age, received latitude and longitude,
and the age of the received position. It also shows the current local position
and its actual source: GPS, Computer or Fixed, according to **Settings → Location
→ Position source**. Coordinates are decimal degrees. When both positions are
available, **Distance** shows their approximate surface distance in meters or
kilometers. This uses the station's last report, so check **Position age** before
treating the distance as current. A missing position or distance is shown as
`--`; no position is substituted for a missing fix. A configured fixed position
can provide the local reference when there is no GPS fix.

The receiver accepts GPS-A/D-PRS reports whose source matches the D-STAR caller
and whose CRC is valid, and NMEA RMC/GGA sentences with valid checksums. Objects,
items and third-party position reports are excluded. A valid no-fix sentence clears that station's
received position. Malformed or incomplete data does not replace a valid record.
Received data is displayed locally; it is not forwarded to APRS RF or an iGate.
The shared position parser works even when the APRS service is left out of the
build.

This is one record in RAM. It survives the end of a call and a mode change, and
is cleared by a restart. Text and position have separate ages. A new station
replaces the record only when it supplies valid metadata, and never inherits
the previous station's text or coordinates. The full-message page keeps its
snapshot while open.

A field report on December 1, 2026 confirmed receipt of transmitted DV text on
an ID-92AD and an ID-51A Plus 2. That report did not yet test D-PRS. Receiving
text and positions on this firmware and checking the displayed distance still
need over-the-air validation with those radios.

### Slow-data transport

DV slow data alternates complete metadata bursts with repeats of the opening
callsigns, routing flags, and header CRC. With text and D-PRS disabled, every
superframe repeats the header. The receiver displays DV text and the transmitter
sends GPS-A positions; received text and supported position reports are retained
for **Quick → D-STAR RX (tile 9)**.
The radio header, sync, and slow data follow JARL's
[D-STAR specification](https://www.jarl.org/English/7_dstar/STD7_0_E.pdf),
sections 4.1 and 6 and appendices 1–2. Microphone and speaker blocks go through
a fixed-point first-generation AMBE voice implementation. Its decoder uses the
ISC-licensed tables from mbelib, with attribution in the table header. The
encoder estimates the harmonics and quantizes them independently. D-STAR DV
uses the software implementation and the idle vocoder's RAM window. DMR and
NXDN still require the compatible factory AMBE+2 codec. Preserve it with the
RadioFoundry serial stub if already installed or merge it locally from a
supported manufacturer firmware file when using the factory loader.

The TX encoder uses the unvoiced amplitude estimate when it transmits an unvoiced
frame. It also compensates for measured high-frequency loss before quantizing the
harmonic amplitudes. An offline comparison used three Flite voices (slt, rms and
awb), sampled at 8 kHz, and mbelib's independent 2400-bit/s decoder. Relative
to the 350–1600 Hz speech bands, the median level deficit at 2800–3700 Hz
fell from 3.5–4.6 dB to 0.3–1.1 dB across those voices. This measures spectral
balance on synthetic speech. Listening tests on an ID-92AD remain pending.

The channel regression checks both protected words and both uncoded words
against the original ISC-licensed DSD interleave schedule. A software bench
also plays a modeled discriminator WAV into DSD-FME with `-fd` to check the
callsigns and voice with an independent receiver.

The receiver uses the 8 kHz discriminator stream and 4800-symbol/s binary
profile. Its sync fit uses the interpolated discriminator samples directly
and allows for the rounded transitions of a filtered Gaussian signal.
The DM-32UV transmits 4800 binary symbols/s through the HR_C7000's
RRC pulse path with a nominal outer deviation of 1200 Hz. The provider marks
this shape as approximate. Validate deviation, occupied bandwidth, RX/TX with
another D-STAR radio, and the 20 ms audio cadence on a cabled bench before RF
use. The voice codec has a 20 ms frame period. Occasional late frames can recover
on the next blocks. Sustained overload stops the current TX or mutes the current
RX once processing falls two frames behind. A fresh call can start normally.
The host tests inject short delays and sustained overload. They do not measure
the physical transmitter or MCU timing.

From the repository root after preparing the RadioFoundry tree:

```sh
cc -std=c11 -Wall -Wextra -Werror -Isrc/dstar -Ibuild/current/core \
    src/dstar/dv_frame.c src/dstar/dv_stream.c src/dstar/ambe_wire.c \
    build/current/core/dmr/ambe/ambeFec.c tests/test_dstar_stream.c \
    -o /tmp/test-dm32-dstar-stream
/tmp/test-dm32-dstar-stream

# Check received GPS-A CRCs, source matching and NMEA position parsing.
cc -std=c11 -O2 -Wall -Wextra -Werror -Isrc/dstar -Ibuild/current/core \
    src/dstar/dv_data.c src/dstar/dv_frame.c build/current/core/aprs/aprs_fmt.c \
    build/current/core/position/nmea.c tests/test_dstar_data.c \
    -o /tmp/test-dm32-dstar-data
/tmp/test-dm32-dstar-data

# Exercise acquisition with a modeled GMSK discriminator signal.
cc -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -Isrc/dstar -Ibuild/current/core -Ibuild/current/hal \
    src/dstar/dv_frame.c src/dstar/dv_stream.c src/dstar/dv_engine.c \
    build/current/core/air/air_softmodem.c tests/test_dstar_gmsk.c \
    -o /tmp/test-dm32-dstar-gmsk
/tmp/test-dm32-dstar-gmsk
```
