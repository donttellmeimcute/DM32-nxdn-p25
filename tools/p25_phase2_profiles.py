"""Write the measured P25 Phase 2 transmit profiles for a board."""

import json

BANDS = {
    'dm32': ((136000000, 174000000), (400000000, 480000000)),
    'dm36': ((136000000, 174000000), (400000000, 470000000)),
}
MAX_GAIN_Q12 = (32767 * 4096) // (3 * (2 * 2054 + 2 * 49))


def write_profiles(tree, board, path):
    profiles = json.loads(path.read_text(encoding='utf-8'))[board]
    if not isinstance(profiles, list) or not profiles:
        raise ValueError(f'expected at least one measured P25 Phase 2 profile for {board}')

    lines = ['static const p2_tx_profile p2_profiles[] = {']
    for index, profile in enumerate(profiles):
        lo, hi, power, gain, drive = (
            profile[key] for key in ('low_hz', 'high_hz', 'power', 'gain_q12', 'drive')
        )
        if (
            not all(type(value) is int for value in (lo, hi, power, gain))
            or not any(low <= lo <= hi <= high for low, high in BANDS[board])
            or not 0 <= power <= 4
            or not 0 < abs(gain) <= MAX_GAIN_Q12
            or not isinstance(drive, list) or len(drive) != 5
            or not all(type(value) is int for value in drive)
            or drive[0] != 0 or not 0 < drive[-1] <= 4095 or drive != sorted(drive)
            or any(old['power'] == power and lo <= old['high_hz'] and hi >= old['low_hz']
                   for old in profiles[:index])
        ):
            raise ValueError(f'invalid or overlapping P25 Phase 2 profile {index} for {board}')
        dac = ', '.join(map(str, drive))
        lines.append(f'    {{ .low_hz = {lo}u, .high_hz = {hi}u, .power = {power}, '
                     f'.gain_q12 = {gain}, .drive = {{ {dac} }} }},')
    lines.extend(('    { 0 },', '};', ''))
    (tree / 'boards/dm32/p2_tx_profiles.inc').write_text('\n'.join(lines))
