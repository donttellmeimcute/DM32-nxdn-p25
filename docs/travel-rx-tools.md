# Travel and receive tools (experimental)

## Nearby repeaters
In the CPS, enable **Use Fixed Location** on a channel and enter the repeater's latitude and longitude. This uses the existing codeplug bytes; there is no codeplug format migration. The coordinates must represent the repeater site, not the operator's home. On the radio, hold OK on **Tools → Position**. A valid GPS fix is required. Choose the current zone or all zones, set the radius to 25/50/100/250/500 km, and refresh. The 16 closest distinct channel records are sorted by distance. Selecting one opens its programmed zone and channel.

With the optional Monitor Scan module enabled, **Scan nearby (RX only)** searches the resulting receive frequencies in distance order. Duplicate frequencies are removed. It resumes automatically after a signal clears, and the existing Monitor Scan transmitter interlock stays active until the session is stopped. This is a frequency discovery scan, not a transmission-capable zone scan.

## Mixed P25/FM and YSF/FM
P25 Phase 1 conventional uses a 12.5 kHz channel and a Network Access Code (NAC). Motorola PL is a CTCSS tone for analog FM. Program each channel using its actual mode. For a VHF frequency that carries both P25 and analog FM, create two memories with the same RX frequency:

| Memory | Codeplug settings |
|---|---|
| **P25** | Select `P25`. Enter the receive NAC and the talkgroup for selective reception. |
| **Analog FM** | Select `FM` and 12.5 kHz bandwidth. Put the analog PL in **RX Tone**. **TX Tone** is the analog PL sent by an authorized transmitting FM memory. |

Set both memories to **RX Only** for monitoring. Select the P25 memory, highlight **Scan** in **Tools**, and hold **OK**. This requires a build with Monitor Scan and dual watch. The radio alternates between the two memories. It applies the NAC and talkgroup filters to P25 and the PL filter to FM. The single receiver can miss short calls while checking the other mode. The DM-36 implementation still requires physical RF validation. Use department-approved equipment for operational fire and rescue communications.

The same shortcut pairs a YSF memory with FM. When transmission is enabled, PTT uses the selected digital memory and is inhibited when the companion FM memory has been observed busy. From the VFO or when an FM companion is unavailable, the shortcut starts the RX-only Monitor Scan fallback. That fallback probes the digital family and FM with carrier squelch. Use a programmed FM companion when PL filtering is required.

## DMR Monitor Scan
The probe tries repeater/base-station and direct-mode DMR sync separately. The decoded color code and timeslot are shown only when the received evidence supplies them. A numeric source ID is used when no alias is present. The longer probe sequence may take additional time; on-radio sensitivity and late entry remain to be measured.

## NXDN VFO
Quick → 2 changes RAN (0 means RX any; nonzero sets RX/TX). Quick → 3 directly selects NXDN48 or NXDN96; Quick → 4 retains the full mode cycle. Quick → 8 changes the talkgroup.

## APRS frame and AFSK diagnostics
Hold OK on **Tools → APRS → Stations heard**. The frame viewer snapshots the most recent received AX.25 frame without FCS and lists destination, source, digipeater path and all bytes in hex/ASCII. Refresh takes another snapshot. The AFSK scope shows the latest 64 samples of 8 kHz receive audio, with valid frame and FCS error counters. OK toggles a 250 Hz-bin, 18-row audio waterfall (not a wideband RF spectrum). Select the configured APRS frequency in FM to receive APRS audio.

## Weather sonde (iMet)
Program a **receive-only** FM memory in the 400.15–406 MHz band, then select it with no scan or hotspot running. Open the frame viewer and select **Weather sonde**. On an 8 kHz FM audio path, the iMet-1-RS / iMet-4 decoder tries eight sample phases at 1200 baud and parses UART GPS/eGPS and PTU/ePTU packets only after CRC-16 verification. Fields expire after 10 seconds without a valid update. Ascent is available only in enhanced GPS frames. No sonde transmission, APRS digipeating or telemetry upload is implemented; the automatic APRS RF beacon is suppressed during this RX session. Normal APRS capture resumes on its configured frequency. The implementation has a synthetic audio/CRC test; real on-air acquisition, selectivity and CPU load require physical testing.

RS41/RS92, DFM, M10/M20 and other families are not implemented. RS41's 4800-bit/s GFSK and Reed–Solomon recovery require an independently validated receive path.

Protocol references:
- https://github.com/rs1729/RS/blob/master/imet/imet4iq.c
- https://github.com/rs1729/RS
- https://www.intermetsystems.com/products/imet-4-radiosonde/

All new features are experimental. Do not infer measured RF performance from host/simulator tests.
