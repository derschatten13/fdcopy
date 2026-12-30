#!/usr/bin/env python3
"""Assemble turbo.s for all buffer positions and write turbo_inc.h (needs ca65/ld65 from cc65)."""
import os
import subprocess
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
out = "/* generated from turbo.s by mkturbo.py */\n"
with tempfile.TemporaryDirectory() as tmp:
    for buf in (20, 16, 12, 8):
        obj, binary = os.path.join(tmp, "t.o"), os.path.join(tmp, "t.bin")
        subprocess.check_call(["ca65", "-D", "BUF=%d" % buf, os.path.join(here, "turbo.s"), "-o", obj])
        subprocess.check_call(["ld65", "-t", "none", "-o", binary, obj])
        with open(binary, "rb") as f:
            code = f.read()
        out += "static const u8 turbo_%d[] = {%s};\n" % (buf, ",".join(str(x) for x in code))
with open(os.path.join(here, "turbo_inc.h"), "w", newline="\n") as f:
    f.write(out)
