# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 lyra XE1POC
import struct
import sys
import zlib
from pathlib import Path
for item in sys.argv[1:]:
    f=Path(item)
    data=f.read_bytes()
    magic,abi,hdr,models,fw,n,bss,entry,count,stack,crc,name,flags,seg=struct.unpack_from("<4sHH8I16sII",data)
    expected = 96 if f.stem=="DVTX" else 64
    assert (magic,abi,hdr,models,fw,flags,seg)==(b"ICAP",3,expected,1,0,0,0)
    if expected==96:
        assert data[64:96]==b"DVTX"+bytes(28)  # registered with KEEP, no auto-start
    assert name.rstrip(b"\0").decode()==f.stem and entry<n and stack==12288
    assert n and n%4==0 and len(data)==hdr+n+4*count
    assert zlib.crc32(data[hdr:])==crc
    offsets=[x[0] for x in struct.iter_unpack("<I",data[hdr+n:])]
    assert offsets==sorted(set(offsets))
    for off in offsets:
        assert off%4==0 and off+4<=n
        assert struct.unpack_from("<I",data,hdr+off)[0]<=n+bss
    print(f"{f.stem}: image {n}, BSS {bss}, stack {stack}, {count} relocations, CRC OK")
