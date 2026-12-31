#!/usr/bin/env python3
"""Assemble turbo.s and check.s for all buffer positions and write turbo_inc.h (needs cc65)."""
import os
import subprocess
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
out = "/* generated from turbo.s and check.s by mkturbo.py */\n"
with tempfile.TemporaryDirectory() as tmp:
    for name in ("turbo", "check"):
        for buf in (20, 16, 12, 8):
            obj, binary = os.path.join(tmp, "t.o"), os.path.join(tmp, "t.bin")
            subprocess.check_call(["ca65", "-D", "BUF=%d" % buf, os.path.join(here, name + ".s"), "-o", obj])
            subprocess.check_call(["ld65", "-t", "none", "-o", binary, obj])
            with open(binary, "rb") as f:
                code = f.read()
            assert len(code) <= (0x300 if name == "turbo" else 0x200), len(code)
            print(name, buf, len(code), "bytes")
            out += "static const u8 %s_%d[] = {%s};\n" % (name, buf, ",".join(str(x) for x in code))
with open(os.path.join(here, "turbo_inc.h"), "w", newline="\n") as f:
    f.write(out)

# CMD HD: hd_* can only read, hdw_* can also write; the *_base tables list the places where
# hdcopy inserts the port state
out = "/* generated from turbo.s by mkturbo.py */\n"
with tempfile.TemporaryDirectory() as tmp:
    for name, extra in (("hd", []), ("hdw", ["-D", "HDW=1"])):
        places = None
        for buf in (20, 16, 12, 8):
            code = []
            for base in (0, 0x60):
                obj, binary = os.path.join(tmp, "t.o"), os.path.join(tmp, "t.bin")
                subprocess.check_call(["ca65", "-D", "HD=1", *extra, "-D", "BASE=%d" % base, "-D", "BUF=%d" % buf,
                                       os.path.join(here, "turbo.s"), "-o", obj])
                subprocess.check_call(["ld65", "-t", "none", "-o", binary, obj])
                with open(binary, "rb") as f:
                    code.append(f.read())
            assert len(code[0]) == len(code[1]) <= 0x300, len(code[0])
            diff = [i for i in range(len(code[0])) if code[0][i] != code[1][i]]
            assert all(code[1][i] - code[0][i] == 0x60 for i in diff) and places in (None, diff)
            places = diff
            print(name, buf, len(code[0]), "bytes")
            out += "static const u8 %s_%d[] = {%s};\n" % (name, buf, ",".join(str(x) for x in code[0]))
        out += "static const unsigned short %s_base[] = {%s};\n" % (name, ",".join(str(x) for x in places))
with open(os.path.join(here, "turbohd_inc.h"), "w", newline="\n") as f:
    f.write(out)
