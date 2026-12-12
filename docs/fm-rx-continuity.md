<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (c) 2026 lyra XE1POC -->

# FM receive continuity

The reported symptom is interrupted FM receive audio on a DM-32UV even at squelch level 1, with DMR reception
working normally. The reporter's exact firmware version, band, RX tone and dual-watch setting are not yet known.

## Reproduced software defects

1. The generic fast-close path ends an established FM reception on one high-noise sample. A recovering signal
   inside the holding hysteresis can then remain muted because it no longer meets the stricter opening threshold.
2. During the dual-watch reply window, an FM reply can open just before a scheduled check of the other channel.
   The check can retune the receiver before the scan state processes the new reception and enters HOLD.

`integration/current/fm-rx-continuity.patch` fixes both paths. The DM-32UV requests at least two consecutive failed
FM hold samples through the HAL, including fast close. Ordinary closure still takes two polls. Other boards keep
their existing default unless they request a minimum. The dual-watch check lets an active FM reply enter HOLD
first, using carrier detection when squelch is explicitly open so noise alone does not hold the scan.

The fixes retain the existing noise scale and opening thresholds. DMR and other digital engines use their own
receive state machines. RX tone debounce, Monitor, AM, broadcast FM and the longer APRS hold retain their behavior.

## Regression coverage

- Both normal FM bands and every nonzero squelch setting: repeated isolated noise spikes must never mute audio,
  extinguish the receive LED or retune the receiver. Each individual poll is checked.
- Sustained noise at the close threshold and at the maximum reading: audio closes on the second failed sample.
- Tone gating and DMR receive tests run with the board minimum enabled; SQL0 and Monitor overrides are checked.
- Dual-watch replies immediately before the first and a subsequent check: audio remains continuous, the receiver
  holds its frequency, and dual watch resumes after the call. SQL0 distinguishes empty noise from a real carrier.

The added regressions fail on the previous implementation and pass with the fixes. Host tests exercise the real
radio state machine with simulated radio status. They do not establish the RF noise readings or audible result
on the reporting device.

## On-radio confirmation

Use the same FM station before and after the update. Record the firmware version, frequency, channel bandwidth,
RX CTCSS/DCS and dual-watch setting. Compare squelch 1 with Monitor held; Monitor bypasses the RX tone as well as
carrier squelch, whereas level 0 alone still respects the RX tone. Compare dual watch off and on. Confirm that DMR
reception remains normal. An uninterrupted received transmission and a short reply are both useful observations.

No radio or RF transmitter was operated to produce this change. Hardware confirmation remains pending.
