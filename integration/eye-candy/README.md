# DM32 Vivid — Random Writing, Random Background and Caller Flags

Version **c0df4497-vvd4** (21 December 2026). Original Baofeng DM-32UV hardware, custom Multimode profile: FM, DMR, P25, NXDN and YSF. D-STAR and M17 remain disabled as in the previous multimode build. Independent firmware based on RadioFoundry.

## What's included

- The rebuilt firmware BIN and its matching JSON manifest.
- SHA256SUMS for integrity verification.
- Original licence, authors, contributors, forking guidance, project credits and third-party licence notices.
- CHANGELOG.md and build verification summary.

This compact firmware-only ZIP is intended for personal transfer. Screenshots and the full build source are not included. They are retained separately in the companion full-source package (DM32 Vivid, build c0df4497-vvd4). If publishing on GitHub or redistributing this firmware, make the exact corresponding modified source and all required notices available alongside the firmware, in accordance with the applicable component licences.

## Using the colors

| Key, held on Home | Action |
| --- | --- |
| P1 (default, reassignable) or 4 (permanent) | Random Background |
| P2 (default, reassignable) or 5 (permanent) | Random Writing |
| OK | Save the preview with its exact colors to a numbered preset; confirm Yes, save |

Both actions appear as long-press choices under Settings > Keys. Existing user assignments override the defaults. Use Dark or Light base theme. Display > Saved presets lets you select/delete the twenty numbered slots. Older preset codes remain readable; don't downgrade without backing up settings. Hold 4/P1 cycles through all 18 backgrounds in shuffled order, including white and black. IDLE/RX words and selected menu rows have contrasting ink. During live DMR reception, the large callsign and flag are centered together on the upper line; flags are not drawn in the history list. Unknown countries show no flag. The flag indicates the registration or callsign country, not current location.

## Flashing and verification

Extract the matching BIN and JSON together. Use the compatible RadioFoundry-based flashing method for your **original DM-32UV**. The BIN is codec-less: no proprietary AMBE codec or stock image is distributed. The manifest specifies dm32-049, codec.included=false, keep_supported=false. The flasher must correctly merge/install the legally obtained compatible codec; never assume that a flasher automatically preserves it. Back up your existing firmware/codec, radio calibration and codeplug before proceeding. No radio was flashed or hardware-tested here, and compatibility with separate third-party flashers is not independently established.

The actual target cross-compile and linker succeeded (flash 813808 / 901120 bytes; RAM 190272 / 211456 bytes). Static task stacks fit with the configured 128-byte safety margin; least additional free stack 12 bytes (startup). Targeted simulator checks, key assignments and preset power-cut tests passed. The separate compact-font test retains a pre-existing RX color assertion failure (not part of this DM32 target). See verification/ for the build summary; full test logs are in the companion source archive. This is experimental custom firmware, not an official release.

## Source and distribution

Use the separate matching full-source archive for rebuilding. It contains the build script, exact options, upstream source, custom changes, third-party dependencies, and complete source notices. Do not treat this firmware-only ZIP as a buildable source release.

Original source and licences: https://github.com/radiofoundry/radiofoundry. See CREDITS.md and FORKING.md before publishing.

Version vvd4: Vivid Display Bold, a slightly heavier derivative of the original Saira bitmap face with unchanged glyph geometry; original font copyright and OFL-1.1 licence retained. See FONT-NOTICES.md.

Matching GitHub release assets: DM32-Vivid-vvd4-GitHub-OK-Firmware.zip and DM32-Vivid-vvd4-GitHub-OK-Source.zip. Publish them together. See RELEASE-LICENSE.md and FONT-NOTICES.md.
