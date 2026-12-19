# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 lyra XE1POC
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
out=Path("build/package/source.zip")
out.parent.mkdir(exist_ok=True,parents=True)
with ZipFile(out,"w",ZIP_DEFLATED) as z:
    for p in sorted(Path(".").rglob("*")):
        if not p.is_file() or p.parts[0] in (".git","build") or "__pycache__" in p.parts:
            continue
        if p.is_symlink():
            raise ValueError(p)
        z.write(p,"XE1POC-705/"+p.as_posix())
with ZipFile(out) as z:
    assert z.testzip() is None
    for p in ("Makefile","src/tx.c","third_party/radiofoundry/core/p25p2/p2.c","third_party/icap/icap.h"):
        assert z.getinfo("XE1POC-705/"+p).file_size>0
    print(len(z.infolist()),"source files")
