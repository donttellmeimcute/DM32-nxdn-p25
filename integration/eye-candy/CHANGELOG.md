# DM32 Vivid c0df4497-vvd4 — 21 December 2026

- Custom proportional face renamed Vivid Display Bold; 1,531 anti-alias edge pixels strengthened across four sizes with unchanged metrics. Original font copyright and OFL-1.1 licence retained.
- No functional changes to random writing/background, flags, or presets. New simulator screenshot verification hook covers all 18 backgrounds.
- Rebuilt and verified the DM32 target, matching BIN/JSON and source archives. All 18 backgrounds, white writing, visible IDLE/RX chips and moving menu highlight, centered callers/flags, 20 preset slots and key assignments pass the targeted host checks. The separate compact-font configuration's pre-existing RX color assertion failure is not in the selected target configuration. No physical radio test.
- New companion ZIPs named GitHub-OK; full source, original credit and licence notices included between the two files. No legal approval or guarantee is implied.

## Previous changes

# DM32 Vivid c0df4497-vvd3 — 21 December 2026

## New in vvd3

- Random Background (P1 / hold 4): cycles through all 18 colors in shuffled order, including pure black and pure white; no consecutive repeat. The six writing roles retain readable contrast. P2 / hold 5 still changes writing only.
- IDLE / SCAN and RX status chips have contrasting foreground and background colors; the black-on-black RX square on bright backgrounds is eliminated.
- Main menu and Quick selections use explicit focus state and a contrasting outline; black is valid ink, not a sentinel for no highlight.
- Live DMR single-channel Bubble Home: place the flag to the right of the large received callsign. Fit both, center them together. If an MCC is unavailable, recognizable callsign prefixes identify countries including the USA, Italy and India (ITU Radio Regulations Appendix 42). Unknown countries leave no flag or question-mark placeholder. All history rows return to elapsed times; the footer remains unchanged.
- Existing 20 preset slots and stored codes, default/reassignable hotkeys and features remain intact.

## Verification

The DM32 target linked successfully, with 813812 bytes of flash image and 190272 bytes RAM used. Static task-stack check passed. Indexed-display simulator regression checks passed for all 18 backgrounds, moving menu focus on every background, readable IDLE/RX words, centered callsign/flag groups and alternate-ID fixtures W4QLC, KW4LAM, IZ8WHT and VU2ABC. Unknown countries show no flag. Random-theme save/reload, 612 preset power-cut positions, 465 key assignment checks, five-station last-heard and proportional Bubble/Classic flows passed. The separate compact-font configuration has a pre-existing fixed-palette RX color assertion failure; confirmed in vvd2 as well and not part of the DM32 proportional-font image. No physical radio was tested and no proprietary codec is included.

## Earlier changes

# Custom changes — c0df4497-vvd2 — 21 December 2026

This is cumulative from the previous no-border / last-heard custom firmware. The full source tree already includes every change; do not apply the archived patches again.

## New
- Random Writing (old Random colors action renamed; existing stored action ID unchanged): shuffle six separate vivid ink roles, including channel name. Pure white is included when contrast permits.
- Random Background (new independently assignable hold action): choose one of 16 vivid hues or white, excluding the current background, and repair text colors that fail the contrast threshold. Black is available as a readable ink and remains the initial canvas. Some bright colors permit only a small number of inks; roles may repeat.
- Default P1 hold = Random Background; P2 hold = Random Writing. Both remain reassignable under Settings > Keys.
- Permanent Home shortcuts: hold 4 for Random Background, hold 5 for Random Writing. Short number presses, menu input, VFO entry, lock and on-air DTMF stay unchanged.
- Hold OK opens the existing save-preset confirmation; all 20 slots store the exact background and writing colors. Legacy codes are supported; new preset codes extend the original data without overwriting the previous settings layout. Normal power-off flushes the journal. Downgrading to the older firmware may not retain newly encoded presets.
- Latest received DMR row in single-channel Bubble Home: callsign at left, talkgroup in the middle, small country flag at right, separate from the footer. 48 flags cover 59 MCC prefixes. Unrecognized source IDs display a question mark; other modes retain their existing history view. Older lines keep the elapsed time, outgoing rows don't take the flag. Flags indicate registration country, not GPS/live location; emblems are stylized at tiny LCD resolution.
- Retains the border-free Black Red theme, internal dividers, and five-station last-heard list on TX from the preceding custom build.

## Verification
Cross-compiled with C-SKY GCC 14.2.0 using previous multimode feature switches plus UI_CALLER_FLAG. The target image fit its linker limits. Static stack check passed the configured margin. Host tests covered key assignment, actual writing/background actions, all 17 backgrounds, white ink, numbered preset save/delete/reload, legacy codes, 612 settings power-cut positions, caller flag pixels, last heard and UI navigation. No real radio was attached or tested.
