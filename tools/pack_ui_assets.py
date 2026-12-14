#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Losslessly pack the pinned RadioFoundry JetBrains Mono and splash assets.

Run on the prepared tree, once, after overlays and before compiling. Preserve
FONT_LATIN1 guards and the original license headers. No external packages.
"""
import re
import sys
from pathlib import Path


def array(source, name):
    match = re.search(r'\b' + name + r'\s*\[[^]]*\]\s*=\s*\{(.*?)\n\};', source, re.S)
    if match is None:
        raise ValueError('missing array: ' + name)
    body = re.sub(r'/\*.*?\*/|//[^\n]*', '', match.group(1), flags=re.S)
    body = re.sub(r'^\s*#.*$', '', body, flags=re.M)
    return match, [int(x, 0) for x in re.findall(r'0x[0-9a-fA-F]+|\b[0-9]+\b', body)]


def pack(data):
    out, literals = bytearray(), bytearray()
    pos = 0

    def flush():
        if literals:
            out.append(len(literals) - 1)
            out.extend(literals)
            literals.clear()

    while pos < len(data):
        best, distance = 0, 0
        for d in range(1, min(256, pos) + 1):
            n = 0
            while n < min(130, len(data) - pos) and data[pos + n] == data[pos + n - d]:
                n += 1
            if n > best:
                best, distance = n, d
        if best >= 3:
            flush()
            out.extend((128 + best - 3, distance - 1))
            pos += best
        else:
            literals.append(data[pos])
            pos += 1
            if len(literals) == 128:
                flush()
    flush()
    return bytes(out)


def unpack(data, size):
    out, pos = bytearray(), 0
    while len(out) < size:
        token = data[pos]
        pos += 1
        n = token + 1 if token < 128 else token - 128 + 3
        if len(out) + n > size:
            raise ValueError('packed record too long')
        if token < 128:
            if pos + n > len(data):
                raise ValueError('truncated literal')
            out.extend(data[pos:pos + n])
            pos += n
        else:
            distance = data[pos] + 1
            pos += 1
            if distance > len(out):
                raise ValueError('invalid match distance')
            for _ in range(n):
                out.append(out[-distance])
    if len(out) != size or pos != len(data):
        raise ValueError('invalid packed length')
    return bytes(out)


def format_rows(values, cols, hexadecimal=False):
    fmt = (lambda x: f'0x{x:02X}') if hexadecimal else str
    return '\n'.join('\t' + ','.join(map(fmt, values[i:i + cols])) + ','
                     for i in range(0, len(values), cols))


def replace_body(text, name, body):
    match, _ = array(text, name)
    return text[:match.start(1)] + '\n' + body + text[match.end(1):]


def pack_font(path):
    text = path.read_text(encoding='utf-8')
    name = path.stem
    _, bits = array(text, name + '_bits')
    _, index = array(text, name + '_index')
    if len(index) != 195:
        raise ValueError(f'{path}: unexpected glyph count')
    width = int(re.search(r'#define\s+' + name.upper() + r'_W\s+(\d+)', text).group(1))
    stride = (width * 2 + 7) // 8
    out, offsets, new_index = bytearray(), {}, []
    ascii_end = 0
    for i, old in enumerate(index):
        top, rows = bits[old:old + 2]
        n = rows * stride
        raw = bytes(bits[old + 2:old + 2 + n])
        if top >= 128 or n > 128 or len(raw) != n:
            raise ValueError(f'{path}: unsupported or already packed glyph')
        key = bytes((top, rows)) + raw
        if key not in offsets:
            offsets[key] = len(out)
            packed = pack(raw)
            if unpack(packed, n) != raw:
                raise ValueError('glyph round trip failed')
            out.extend(bytes((top | 128, rows)) + packed if len(packed) < n else key)
        new_index.append(offsets[key])
        if i == 98:
            ascii_end = len(out)
    body = format_rows(out[:ascii_end], 24, True) + '\n#if FONT_LATIN1\n' + format_rows(out[ascii_end:], 24, True) + '\n#endif'
    text = replace_body(text, name + '_bits', body)
    body = format_rows(new_index[:99], 12) + '\n#if FONT_LATIN1\n' + format_rows(new_index[99:], 12) + '\n#endif'
    text = replace_body(text, name + '_index', body)
    path.write_text(text, encoding='utf-8')
    print(f'{name}: {len(bits)} -> {len(out)} bytes')
    return len(bits) - len(out)


def main(root):
    ui = root / 'core/ui'
    fonts = sorted((ui / 'fonts').glob('jbmono_*.inc'))
    if len(fonts) != 5:
        raise ValueError('unexpected JetBrains Mono font set')
    saving = sum(pack_font(path) for path in fonts)
    photo = ui / 'kawaii_photo.h'
    text = photo.read_text(encoding='utf-8')
    _, pixels = array(text, 'kawaii_photo')
    if len(pixels) != 18432 or any((p >> 4) >= 12 or (p & 15) >= 12 for p in pixels):
        raise ValueError('unexpected splash image')
    packed = pack(pixels)
    if unpack(packed, len(pixels)) != bytes(pixels):
        raise ValueError('splash round trip failed')
    text = replace_body(text, 'kawaii_photo', format_rows(packed, 24, True))
    text = text.replace('kawaii_photo[18432]', f'kawaii_photo[{len(packed)}]')
    photo.write_text(text, encoding='utf-8')
    print(f'splash: {len(pixels)} -> {len(packed)} bytes')
    print(f'Raw asset saving: {saving + len(pixels) - len(packed)} bytes')


if __name__ == '__main__':
    main(Path(sys.argv[1]))
