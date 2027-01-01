#!/usr/bin/env python3
"""Tests for fdcopy on Linux, without hardware. Needs gcc; the loader simulation needs py65."""
import os
import random
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, "..", "src")
FORMATS = {"d1m": (829440, 0x0C8000), "d2m": (1658880, 0x190000), "d4m": (3317760, 0x320000)}
failed = 0


def report(name, ok):
    global failed
    failed += not ok
    print("%-52s %s" % (name, "ok" if ok else "FAILED"), flush=True)


def image(ext, parts, rnd):
    """parts: (number, type, start, size) in 512 byte blocks"""
    size, sysoff = FORMATS[ext]
    d = bytearray(size)
    d[sysoff + 0x5F0:sysoff + 0x600] = b"CMD FD SERIES   "
    for nr, typ, start, n in [(0, 255, 0, 0)] + parts:
        o = sysoff + 0x800 + nr * 32
        d[o + 2] = typ
        d[o + 5:o + 21] = (b"SYSTEM" if nr == 0 else b"PARTITION %d" % nr).ljust(16, b"\xa0")
        d[o + 21:o + 24] = start.to_bytes(3, "big")
        d[o + 29:o + 32] = n.to_bytes(3, "big")
        used = {2: 683, 3: 1366}.get(typ, n * 2) * 256      # 1541/1571 do not use the last block(s)
        d[start * 512:start * 512 + used] = rnd.randbytes(used)
    return bytes(d), sysoff


def put_files(d, base, typ, size, files, rnd, subdir=False):
    """Write a directory with files into the partition at offset base (size in 512 byte blocks); scattered chains"""
    spt = lambda t: 256 if typ == 1 else 40 if typ == 4 else (21, 19, 18, 17)[((t - 1) % 35 + 1 > 17) + ((t - 1) % 35 + 1 > 24) + ((t - 1) % 35 + 1 > 30)]
    tracks = {1: size // 128, 2: 35, 3: 70, 4: 80}[typ]
    start, pos = {}, 0
    for t in range(1, tracks + 1):
        start[t] = pos
        pos += spt(t)
    at = lambda t, s: base + (start[t] + s) * 256
    dirtrack = {1: (1,), 2: (18,), 3: (18, 53), 4: (40,)}[typ]
    free = [(t, s) for t in range(1, tracks + 1) if t not in dirtrack for s in range(spt(t))]
    half = len(free) // 2
    scattered = free[half:]
    rnd.shuffle(scattered)
    free = free[:half]
    hd = {1: (1, 1), 2: (18, 0), 3: (18, 0), 4: (40, 0)}[typ]
    first = {1: (1, 34), 2: (18, 1), 3: (18, 1), 4: (40, 3)}[typ]
    d[at(*hd):at(*hd) + 2] = bytes(first)
    name = {1: 4, 2: 0x90, 3: 0x90, 4: 4}[typ]
    d[at(*hd) + name:at(*hd) + name + 16] = b"TITLE".ljust(16, b"\xa0")

    def store(content, from_list):
        chain = [from_list.pop(0) for _ in range(max(1, (len(content) + 253) // 254))]
        for i, ts in enumerate(chain):
            part = content[i * 254:i * 254 + 254]
            link = bytes(chain[i + 1]) if i + 1 < len(chain) else bytes([0, len(part) + 1])
            d[at(*ts):at(*ts) + 256] = (link + part).ljust(256, b"\0")
        return chain

    def directory(where, second, entries):
        for k in range(0, max(1, len(entries)), 8):
            ts = where if k == 0 else second
            d[at(*ts):at(*ts) + 2] = bytes(second) if k + 8 < len(entries) else b"\x00\xff"
            for i, (n, kind, ts2, count) in enumerate(entries[k:k + 8]):
                o = at(*ts) + 32 * i
                d[o + 2:o + 5] = bytes([kind, *ts2])
                d[o + 5:o + 21] = n.encode().ljust(16, b"\xa0")
                d[o + 30:o + 32] = bytes([count & 255, count >> 8])

    entries = []
    for i, (n, content) in enumerate(files.items()):
        chain = store(content, free if i % 2 else scattered)
        entries.append((n, 0x82, chain[0], len(chain)))
    if subdir:
        h, e = free.pop(0), free.pop(0)
        chain = store(files["HELLO"], free)
        d[at(*h):at(*h) + 256] = (bytes(e) + b"H\0" + b"SUB".ljust(16, b"\xa0")).ljust(256, b"\0")
        directory(e, None, [("INNER", 0x82, chain[0], len(chain))])
        entries.append(("SUB", 0x86, h, 2))
    directory(first, (first[0], first[1] + 3), entries)


def files_image(parts, files, rnd):
    d = bytearray(image("d4m", parts, rnd)[0])
    for nr, typ, start, size in parts:
        length = {2: 683, 3: 1366}.get(typ, size * 2) * 256
        d[start * 512:start * 512 + length] = bytes(length)
        put_files(d, start * 512, typ, size, files, rnd, typ == 1)
    return bytes(d)


def main():
    rnd = random.Random(1)
    with tempfile.TemporaryDirectory() as tmp:
        exe, lib, disk = (os.path.join(tmp, x) for x in ("fdcopy", "fake.so", "disk"))
        subprocess.check_call(["gcc", "-g", "-w", "-fsanitize=address,undefined", "-I" + os.path.join(here, "posix"),
                               "-o", exe, os.path.join(src, "fdcopy.c"), "-ldl", "-lpthread"])
        fmt = os.path.join(tmp, "fdformat")
        subprocess.check_call(["gcc", "-g", "-w", "-fsanitize=address,undefined", "-I" + os.path.join(here, "posix"),
                               "-o", fmt, os.path.join(src, "fdformat.c"), "-ldl", "-lpthread"])
        subprocess.check_call(["gcc", "-O1", "-w", "-shared", "-fPIC", "-Wl,-Bsymbolic", "-o", lib,
                               os.path.join(here, "fake_opencbm.c")])

        def run(*args, prog=None, answer="", yes=True, **env):
            e = dict(os.environ, FAKE_IMG=disk, ASAN_OPTIONS="detect_leaks=0", **{k: str(v) for k, v in env.items()})
            p = subprocess.run([prog or exe, *([] if prog else ["-n"]), *(["-y"] if yes and prog in (None, fmt) else []), "-L", lib, *args], env=e, input=answer.encode(), stdout=subprocess.PIPE, cwd=tmp,
                               stderr=subprocess.STDOUT, timeout=300)
            return p.returncode, p.stdout.decode("latin-1")

        def put(data):
            with open(disk, "wb") as f:
                f.write(data)

        layouts = {"native.d4m": [(1, 1, 0, 6400)], "1581.d4m": [(i + 1, 4, i * 1600, 1600) for i in range(4)],
                   "mixed.d4m": [(1, 2, 0, 342), (2, 3, 342, 684), (5, 1, 1026, 1280), (6, 4, 2306, 1600)],
                   "native.d2m": [(1, 1, 0, 3200)], "1581.d1m": [(1, 4, 0, 1600)]}
        for name, parts in layouts.items():
            data, sysoff = image(name[-3:], parts, rnd)
            img, back = os.path.join(tmp, name), os.path.join(tmp, "back." + name[-3:])
            with open(img, "wb") as f:
                f.write(data)
            put(bytes(len(data)))
            rc, _ = run(img, "8", FAKE_TERR=50)
            report("format, write and verify " + name, rc == 0 and open(disk, "rb").read()[:sysoff] == data[:sysoff])
            if os.path.exists(back):
                os.remove(back)
            rc, _ = run("8", back, FAKE_TERR=50)
            report("read " + name, rc == 0 and open(back, "rb").read()[:sysoff] == data[:sysoff])
        img = os.path.join(tmp, "native.d4m")
        good = open(img, "rb").read()
        put(good[:1000000] + bytes([good[1000000] ^ 1]) + good[1000001:])
        rc, out = run("-c", img, "8")
        report("check reports exactly one block", out.count("Mismatch") == 1)
        report("check finds a single wrong byte", rc == 1 and "Mismatch: partition 1, track 16, sector 66" in out)
        put(good)
        before = open(disk, "rb").read()
        rc, out = run("-d", os.path.join(tmp, "1581.d4m"), "8")
        report("dry run writes nothing", rc == 0 and open(disk, "rb").read() == before)
        rc, out = run(os.path.join(tmp, "1581.d4m"), "8", yes=False)
        report("asks before reformatting, default is no", rc == 1 and open(disk, "rb").read() == before)
        rc, out = run(os.path.join(tmp, "native.d2m"), "8", answer="YES\n", yes=False)
        report("wrong type of disk is refused", rc == 2 and "Wrong type" in out and open(disk, "rb").read() == before)
        rc, out = run("-t", "HDN", "8", "test", prog=fmt)
        report("fdformat refuses the wrong type of disk", rc == 2 and "Wrong type" in out and open(disk, "rb").read() == before)
        rc, out = run("-t", "ed8", "8", "test", prog=fmt, yes=False)
        report("fdformat asks before formatting", rc == 1 and open(disk, "rb").read() == before)
        rc, out = run(os.path.join(tmp, "1581.d4m"), "8", answer="YES\n", yes=False)
        report("reformats after confirmation", rc == 0 and "Verify OK" in out)
        before = open(disk, "rb").read()
        rc, out = run(os.path.join(tmp, "1581.d4m"), "8", yes=False)
        rc2, out2 = run("-q", "-f", os.path.join(tmp, "1581.d4m"), "8", yes=False)
        ok = (rc, rc2) == (1, 1) and "will be lost" in out and "will be lost" in out2 and open(disk, "rb").read() == before
        rc, out = run(os.path.join(tmp, "1581.d4m"), "8", answer="YES\n", yes=False)
        ok = ok and rc == 0 and "Verify OK" in out
        rc, out = run("-c", os.path.join(tmp, "1581.d4m"), "8", yes=False)
        ok = ok and rc == 0 and "YES" not in out
        put(bytes(len(before)))
        rc, out = run(os.path.join(tmp, "1581.d4m"), "8", yes=False)
        rc2, out2 = run("-t", "edn", "8", "X", prog=fmt, yes=False)
        ok = ok and (rc, rc2) == (1, 1) and "cannot read" in out and "cannot read" in out2 and open(disk, "rb").read() == bytes(len(before))
        rc, out = run(os.path.join(tmp, "1581.d4m"), "8", answer="YES\n", yes=False)
        ok = ok and rc == 0 and "Verify OK" in out
        report("asks before overwriting and formatting", ok)
        for typ, size, parts in (("dd8", 829440, 1), ("ddn", 829440, 1), ("hd8", 1658880, 2), ("hdn", 1658880, 1),
                                 ("ed8", 3317760, 4), ("edn", 3317760, 1), ("81", 819200, 2)):
            put(bytes(size))
            rc, out = run("-t", typ, "8", "my disk,01", prog=fmt, FAKE_BUSY=1)
            # an empty 1581 image already counts as formatted, so it is listed twice
            report("fdformat " + typ, rc == 0 and "Formatted." in out and out.count("1581  ") + out.count("Native  ") == parts)
        rc, out = run("-t", "edn", "8", "bad:name", prog=fmt)
        report("fdformat rejects invalid names", rc == 2)
        put(good)
        rc, out = run("-d", img, "8", FAKE_NOTREADY=2)
        report("drive that is not ready is not reformatted", rc == 0 and "FORMATTED" not in out)
        # status channel behaviour of a real FD-2000
        rc, out = run("-i", "8", FAKE_STUCK=1)
        report("stuck status: info", rc == 0 and "Native" in out)
        rc, out = run("-S", "8", FAKE_STUCK=1)
        report("stuck status: speed test", rc == 0)
        for name in ("native.d2m", "mixed.d4m"):
            data = open(os.path.join(tmp, name), "rb").read()
            sysoff = FORMATS[name[-3:]][1]
            put(bytes(len(data)))
            rc, out = run(os.path.join(tmp, name), "8", FAKE_STUCK=1)
            report("stuck status: format, write and verify " + name,
                   rc == 0 and "Verify OK" in out and open(disk, "rb").read()[:sysoff] == data[:sysoff])
            back = os.path.join(tmp, "stuck." + name[-3:])
            rc, out = run("8", back, FAKE_STUCK=1)
            report("stuck status: read " + name, rc == 0 and open(back, "rb").read()[:sysoff] == data[:sysoff])
        put(bytes(1658880))
        rc, out = run("-t", "hdn", "8", "test", prog=fmt, FAKE_STUCK=1)
        report("stuck status: fdformat", rc == 0)
        rc, out = run("-t", "original", "-N", "-p", "1", os.path.join(tmp, "native.d2m"), "8", FAKE_STUCK=1)
        report("stuck status: transfer original", rc == 0)
        put(good)
        rc, out = run(img, "8", FAKE_WP=1)
        report("write protect is reported", rc == 2 and "write protected" in out)
        d81 = os.path.join(tmp, "x.d81")
        with open(d81, "wb") as f:
            f.write(rnd.randbytes(819200))
        put(bytes(819200))
        rc, _ = run(d81, "8")
        report("write and verify d81", rc == 0 and open(disk, "rb").read() == open(d81, "rb").read())
        put(bytes(FORMATS["native.d2m".split(".")[1]][0]))
        run("-t", "hd8", "8", "TEST,01", prog=fmt)
        before = open(disk, "rb").read()
        rc, out = run("-P", "4", d81, "8")
        ok = True
        for prog, args in ((None, ("--format", d81, "8")), (None, (d81, "8")), (None, ("-i", "8")), (fmt, ("-f", "-t", "hdn", "8", "X,01"))):
            r2, o2 = run(*args, FAKE_ID="CMD HD", **({"prog": prog} if prog else {}))
            ok = ok and r2 == 2 and "not a CMD FD" in o2 and open(disk, "rb").read() == before
        report("other CMD drives are rejected, nothing changed", ok)
        report("missing partition is reported", rc == 2 and "no partition 4" in out and open(disk, "rb").read() == before)
        rc, out = run("-P", "2", d81, "8")
        now = open(disk, "rb").read()
        report("write d81 to a 1581 partition", rc == 0 and now[819200:1638400] == open(d81, "rb").read()
               and now[:819200] == before[:819200] and now[1638400:] == before[1638400:])
        # hdcopy: a simulated hard drive with the partitions of a D4M image
        hd = os.path.join(tmp, "hdcopy")
        subprocess.check_call(["gcc", "-g", "-w", "-fsanitize=address,undefined", "-I" + os.path.join(here, "posix"),
                               "-o", hd, os.path.join(src, "hdcopy.c"), "-ldl", "-lpthread"])
        parts = [(1, 2, 0, 342), (2, 3, 342, 684), (5, 1, 1026, 1280), (6, 4, 2306, 1600)]
        data, _ = image("d4m", parts, random.Random(5))
        size = {2: 683, 3: 1366, 4: 3200}
        for fault in ({}, {"FAKE_STUCK": 1}, {"FAKE_TERR": 7}):
            for mode in ("s2", "original"):
                ok = True
                for nr, typ, start, length in parts:
                    out_file = os.path.join(tmp, "hd%d.%s" % (nr, {1: "dnp", 2: "d64", 3: "d71", 4: "d81"}[typ]))
                    if os.path.exists(out_file):
                        os.remove(out_file)
                    put(data)
                    rc, out = run("-t", mode, "-p", str(nr), "8", out_file, prog=hd, FAKE_ID="CMD HD", **fault)
                    want = data[start * 512:start * 512 + size.get(typ, length * 2) * 256]
                    good = rc == 0 and open(out_file, "rb").read() == want and open(disk, "rb").read() == data
                    if not good:
                        print(out[-600:])
                    ok = ok and good
                report("hdcopy reads all partition types, %s %s" % (mode, fault or ""), ok)
        rc, out = run("-n", "-i", "8", prog=hd, FAKE_ID="CMD HD")
        report("hdcopy lists the partitions", rc == 0 and "4 partitions" in out)
        rc1, out1 = run("--park", "8", prog=hd, FAKE_ID="CMD HD", FAKE_BUSY=3)
        rc2, out2 = run("--unpark", "8", prog=hd, FAKE_ID="CMD HD")
        rc3, out3 = run("--park", "8", prog=hd, FAKE_ID="CMD HD", FAKE_JOBERR=5)
        rc4, out4 = run("--park", "8", prog=hd)
        report("hdcopy parks and unparks", rc1 == 0 and "job FA" in out1 and "are parked" in out1 and rc2 == 0 and "job F8" in out2
               and rc3 == 2 and "$05" in out3 and rc4 == 2 and "job" not in out4 and open(disk, "rb").read() == data)
        rc, out = run("-S", "8", prog=hd, FAKE_ID="CMD HD")
        report("hdcopy speed test", rc == 0 and "terminated cleanly" in out)
        # hdcopy: writing must change exactly one partition
        rnd = random.Random(9)
        ext = {1: "dnp", 2: "d64", 3: "d71", 4: "d81"}
        for fault in ({}, {"FAKE_STUCK": 1}, {"FAKE_TERR": 7}, {"FAKE_BADBAM": 1}):
            for mode in ("s2", "original"):
                ok = True
                for nr, typ, start, length in parts:
                    new = rnd.randbytes(size.get(typ, length * 2) * 256)
                    img = os.path.join(tmp, "new." + ext[typ])
                    with open(img, "wb") as f:
                        f.write(new)
                    put(data)
                    want = data[:start * 512] + new + data[start * 512 + len(new):]
                    rc, out = run("-t", mode, "-p", str(nr), img, "8", prog=hd, answer="YES\n", FAKE_ID="CMD HD", **fault)
                    good = rc == 0 and "Verify OK" in out and open(disk, "rb").read() == want
                    rc, out2 = run("-t", mode, "-c", "-p", str(nr), img, "8", prog=hd, FAKE_ID="CMD HD", **fault)
                    good = good and rc == 0 and "Verify OK" in out2
                    if not good:
                        print(out[-600:], out2[-300:])
                    ok = ok and good
                report("hdcopy writes only the selected partition, %s %s" % (mode, fault or ""), ok)
        put(data)
        rc, out = run("-c", "-p", "6", img, "8", prog=hd, FAKE_ID="CMD HD")
        report("hdcopy --check finds differences", rc == 1 and "blocks are different" in out)
        rc, out = run("-y", "-p", "6", img, "8", prog=hd, FAKE_ID="CMD HD")
        report("hdcopy --yes writes without asking", rc == 0 and "YES" not in out)
        cpm = image("d4m", [(1, 2, 0, 342), (2, 3, 342, 684), (5, 1, 1026, 1280), (6, 5, 2306, 1600)], random.Random(5))[0]
        ok = True
        for lost, code in ((0, 0), (1, 0), (2, 1)):
            put(cpm)
            rc, out = run("-p", "6", img, "8", prog=hd, answer="YES\n", FAKE_ID="CMD HD", FAKE_LOST0=lost)
            want = bytearray(cpm[:2306 * 512] + new + cpm[2306 * 512 + len(new):])
            if lost == 2:
                want[2306 * 512:2306 * 512 + 256] = cpm[2306 * 512:2306 * 512 + 256]
            good = rc == code and open(disk, "rb").read() == bytes(want) and ("Track 1, sector 0 was not" in out) == (lost > 0)
            if not good:
                print(lost, rc, out[-900:])
            ok = ok and good
        put(data)
        rc, out = run("-p", "6", img, "8", prog=hd, answer="YES\n", FAKE_ID="CMD HD", FAKE_LOST0=1)
        report("hdcopy handles a lost first block", ok and rc == 2 and "Test write" in out)
        ok = True
        for tracks, title in ((1, "A"), (5, "SMALL"), (10, "MY GAMES,AB"), (255, "0123456789ABCDEF")):
            img2 = os.path.join(tmp, "empty%d.dnp" % tracks)
            rc, out = run("-C", str(tracks), title, img2, prog=hd)
            e = open(img2, "rb").read() if rc == 0 else bytes(1024)
            bam = e[2 * 256 + 32:2 * 256 + 32 + tracks * 32]
            ok = ok and rc == 0 and len(e) == tracks * 65536 and e[256 + 32:256 + 34] == b"\1\1" and e[256 + 2] == 72 \
                and sum(bin(x).count("1") for x in bam) == tracks * 256 - 35 and e[520] == tracks
        ok = ok and run("-C", "5", "X", img2, prog=hd)[0] == 2 and run("-C", "256", "X", img2 + "x.dnp", prog=hd)[0] == 2 \
            and run("-C", "5", "X" * 17, img2 + "x.dnp", prog=hd)[0] == 2 and run("-C", "5", "X", img2 + "x.d81", prog=hd)[0] == 2
        put(data)
        rc, out = run("-p", "5", os.path.join(tmp, "empty10.dnp"), "8", prog=hd, answer="YES\n", FAKE_ID="CMD HD")
        report("hdcopy creates empty images", ok and rc == 0 and "Verify OK" in out)
        ok = True
        for prog in (None, hd):
            for ext2, opt, total, free in (("d64", [], 174848, None), ("d71", [], 349696, None), ("d81", [], 819200, None),
                                           ("d1m", [], 829440, 3072 - 35), ("d2m", [], 1658880, 6400 - 35), ("d4m", [], 3317760, 12800 - 35),
                                           ("d1m", ["1581"], 829440, None), ("d2m", ["1581"], 1658880, None), ("d4m", ["1581"], 3317760, None)):
                img3 = os.path.join(tmp, "blank." + ext2)
                if os.path.exists(img3):
                    os.remove(img3)
                rc, out = run("-C", *opt, "GAMES,AB", img3, prog=prog)
                e = open(img3, "rb").read() if rc == 0 else b""
                ok = ok and rc == 0 and len(e) == total
                if ext2 == "d64":
                    ok = ok and sum(e[357 * 256 + 4 * t] for t in range(1, 36) if t != 18) == 664
                if ext2 == "d71":
                    ok = ok and sum(e[357 * 256 + 4 * t] for t in range(1, 36) if t != 18) + sum(e[357 * 256 + 221:357 * 256 + 256]) == 1328
                if ext2 == "d81" or opt:
                    ok = ok and sum(e[(1561 + k) * 256 + 16 + 6 * t] for k in (0, 1) for t in range(40) if (k, t) != (0, 39)) == 3160
                if free:
                    ok = ok and sum(bin(x).count("1") for x in e[2 * 256 + 32:2 * 256 + 32 + (free + 35) // 8]) == free
                if ext2 in ("d81", "d1m", "d2m", "d4m"):    # fdcopy must accept and write it
                    put(bytes(total))
                    rc, out = run(img3, "8", answer="YES\n")
                    good = rc == 0 and "Verify OK" in out
                    if not good:
                        print(ext2, opt, out[-400:])
                    ok = ok and good
        for args in (("X", "a.dnp"), ("0", "X", "a.dnp"), ("5", "X", "a.d64"), ("5", "X", "a.d2m"), ("X", "a.xyz"), ("X", "a"), ("X,ABC", "a.d64"), ("X:Y", "a.d64")):
            ok = ok and run("-C", *args[:-1], os.path.join(tmp, "no" + args[-1]), prog=hd)[0] == 2 and not os.path.exists(os.path.join(tmp, "no" + args[-1]))
        report("empty images of all types", ok)
        put(data)
        short = os.path.join(tmp, "short.d81")
        with open(short, "wb") as f:
            f.write(new[:-256])
        ok = True
        for args, answer, env, code in ((("-p", "6", img, "8"), "", {}, 1), (("-p", "6", img, "8"), "yes\n", {}, 1), (("-p", "6", img, "8"), "\n", {}, 1),
                                        (("-p", "6", short, "8"), "YES\n", {}, 2), (("-p", "5", img, "8"), "YES\n", {}, 2), (("-p", "7", img, "8"), "YES\n", {}, 2),
                                        ((img, "8"), "YES\n", {}, 2), (("-a", img, "8"), "YES\n", {}, 2), (("-p", "6", img, "8"), "YES\n", {"FAKE_WP": 1}, 2),
                                        (("-t", "original", "-p", "6", img, "8"), "YES\n", {"FAKE_WP": 1}, 2), (("-p", "6", img, "8"), "YES\n", {"FAKE_ID": "CMD FD"}, 2)):
            rc, out = run(*args, prog=hd, answer=answer, **{"FAKE_ID": "CMD HD", **env})
            good = rc == code and open(disk, "rb").read() == data and ("FAKE_WP" not in env or "protect" in out.lower())
            if not good:
                print(args, answer, env, rc, out[-500:])
            ok = ok and good
        report("hdcopy does not write without YES, with wrong images or write protection", ok)
        folder = os.path.join(tmp, "backup")
        os.mkdir(folder)
        rc1, out1 = run("-a", "8", folder, prog=hd, FAKE_ID="CMD HD")
        files = sorted(os.listdir(folder))
        ok = rc1 == 0 and "4 partitions saved" in out1 and [f[:3] + f[-4:] for f in files] == ["001.d64", "002.d71", "005.dnp", "006.d81"]
        for f, (nr, typ, start, length) in zip(files, parts):
            ok = ok and open(os.path.join(folder, f), "rb").read() == data[start * 512:start * 512 + size.get(typ, length * 2) * 256]
        rc2, out2 = run("-a", "8", folder, prog=hd, FAKE_ID="CMD HD")
        report("hdcopy saves all partitions and skips existing images", ok and rc2 == 0 and "4 skipped" in out2)
        bad = os.path.join(tmp, "must-not-exist.d81")
        ok = True
        for args, env in ((("-p", "6", "8", bad), {}), (("-p", "99", "8", bad), {"FAKE_ID": "CMD HD"}), (("-p", "1", "8", bad), {"FAKE_ID": "CMD HD"}),
                          (("-p", "6", "8", bad), {"FAKE_ID": "CMD HD", "FAKE_BAD": 2306 * 2 + 77}), (("-p", "6", bad, "8"), {"FAKE_ID": "CMD HD"})):
            rc, out = run(*args, prog=hd, **env)
            ok = ok and rc == 2 and not os.path.exists(bad) and open(disk, "rb").read() == data
        report("hdcopy rejects wrong drives, partitions and arguments", ok)
        # cmdread: single files from all partition types and from subdirectories
        readers = {}
        for name, flags in (("cmdread", []),):
            readers[name] = os.path.join(tmp, name)
            subprocess.check_call(["gcc", "-g", "-w", "-fsanitize=address,undefined", *flags, "-I" + os.path.join(here, "posix"),
                                   "-o", readers[name], os.path.join(src, "cmdread.c"), "-ldl", "-lpthread"])
        rnd = random.Random(77)
        files = {"HELLO": rnd.randbytes(3000), "LEVEL1.DATA": rnd.randbytes(254 * 40), "LEVEL2.DATA": rnd.randbytes(254 * 9 + 1),
                 "A": b"x", "WITH/SLASH": rnd.randbytes(500), "B1": rnd.randbytes(254), "B2": rnd.randbytes(255), "C": rnd.randbytes(77), "D": rnd.randbytes(6000)}
        disk4 = bytearray(files_image(parts, files, rnd))
        whole = bytearray(819200)
        put_files(whole, 0, 4, 1600, files, rnd)

        def folder_ok(folder, names, folder_files):
            got = {f: open(os.path.join(folder, f), "rb").read() for f in os.listdir(folder)} if os.path.isdir(folder) else {}
            return got == {n.replace("/", "_") + ".prg": folder_files[n] for n in names}

        for name, env in (("cmdread", {}), ("cmdread", {"FAKE_ID": "CMD HD"}), ("cmdread", {"FAKE_STUCK": 1, "FAKE_TERR": 7}), ("cmdread", {"FAKE_ID": "CMD HD", "FAKE_STUCK": 1, "FAKE_TERR": 7})):
            prog = readers[name]
            ok = True
            for mode in ("s2", "original"):
                put(disk4)
                for nr, _typ, _start, _length in parts:
                    out_dir = tempfile.mkdtemp(dir=tmp)
                    rc, out = run("-t", mode, "-p", str(nr), "8", "*", out_dir, prog=prog, **env)
                    names = [n for n in files]
                    good = folder_ok(out_dir, names, files) and rc == (1 if nr == 5 else 0)     # partition 5 has a subdirectory
                    rc, out2 = run("-t", mode, "-p", str(nr), "8", prog=prog, **env)
                    good = good and rc == 0 and all(n in out2 for n in names) and "blocks free" in out2
                    out_dir = tempfile.mkdtemp(dir=tmp)
                    rc, out3 = run("-t", mode, "-p", str(nr), "8", "level?.d*", out_dir, prog=prog, **env)
                    good = good and rc == 0 and folder_ok(out_dir, ["LEVEL1.DATA", "LEVEL2.DATA"], files)
                    if not good:
                        print(name, mode, nr, out[-500:], out2[-500:], out3[-300:])
                    ok = ok and good
                out_dir = tempfile.mkdtemp(dir=tmp)
                rc, out = run("-t", mode, "-p", "5", "8", "/sub/INNER", out_dir, prog=prog, **env)
                ok = ok and rc == 0 and folder_ok(out_dir, ["INNER"], {"INNER": files["HELLO"]})
                rc, out = run("-t", mode, "-p", "5", "8", "/SUB/", prog=prog, **env)
                ok = ok and rc == 0 and "INNER" in out and "HELLO" not in out
                rc, out = run("-t", mode, "-p", "5", "8", "/NO/X", prog=prog, **env)
                ok = ok and rc == 2 and "no subdirectory" in out
                rc, out = run("-t", mode, "-p", "5", "8", "NOTHERE", prog=prog, **env)
                ok = ok and rc == 1 and "No file" in out and open(disk, "rb").read() == disk4
                if "FAKE_ID" not in env:
                    put(whole)
                    out_dir = tempfile.mkdtemp(dir=tmp)
                    rc, out = run("-t", mode, "8", "*", out_dir, prog=prog, **env)
                    ok = ok and rc == 0 and folder_ok(out_dir, list(files), files)
            report("%s copies files %s" % (name, env or ""), ok)
        # cmdwrite, on empty images made by fdcopy --create
        writers = {}
        for name, flags in (("cmdwrite", []),):
            writers[name] = os.path.join(tmp, name)
            subprocess.check_call(["gcc", "-g", "-w", "-fsanitize=address,undefined", *flags, "-I" + os.path.join(here, "posix"),
                                   "-o", writers[name], os.path.join(src, "cmdwrite.c"), "-ldl", "-lpthread"])
        layout = [(1, 2, 0, 342), (2, 3, 342, 684), (5, 1, 1026, 1280), (6, 4, 2306, 1600)]
        base = bytearray(image("d4m", layout, rnd)[0])
        for nr, typ, start, length in layout:
            img4 = os.path.join(tmp, "part%d.%s" % (nr, ext[typ]))
            run("-C", *(["10"] if typ == 1 else []), "TEST", img4)
            content = open(img4, "rb").read()
            base[start * 512:start * 512 + len(content)] = content
        base = bytes(base)
        pc = tempfile.mkdtemp(dir=tmp)
        local = {}
        for n, content in {"hello.prg": rnd.randbytes(3000), "one.prg": b"x", "Text file.seq": b"HELLO\r" * 100, "user.usr": rnd.randbytes(254),
                           "noext": rnd.randbytes(5081), "m_y-game.prg": rnd.randbytes(20000)}.items():
            local[n] = content
            with open(os.path.join(pc, n), "wb") as f:
                f.write(content)
        for i in range(12):
            local["f%d.prg" % i] = rnd.randbytes(100 + i * 77)
            with open(os.path.join(pc, "f%d.prg" % i), "wb") as f:
                f.write(local["f%d.prg" % i])
        big = os.path.join(pc, "big.prg")
        with open(big, "wb") as f:
            f.write(rnd.randbytes(170000))
        host = {n: (n if "." in n else n + ".prg").upper() for n in local}

        def back(reader, nr, sub, **env):
            out_dir = tempfile.mkdtemp(dir=tmp)
            run(*(["-p", str(nr)] if nr else []), "8", sub + "*", out_dir, prog=readers[reader], **env)
            return {f.upper(): open(os.path.join(out_dir, f), "rb").read() for f in os.listdir(out_dir)}

        wanted = {host[n]: c for n, c in local.items()}
        def used_blocks_ok(d, start, typ, length):
            """Follow all chains of a partition and compare them with the BAM; returns False if a block is lost, shared or free"""
            spt = lambda t: 256 if typ == 1 else 40 if typ == 4 else (21, 19, 18, 17)[((t - 1) % 35 + 1 > 17) + ((t - 1) % 35 + 1 > 24) + ((t - 1) % 35 + 1 > 30)]
            tracks = {1: length // 128, 2: 35, 3: 70, 4: 80}[typ]
            first, pos = {}, 0
            for t in range(1, tracks + 1):
                first[t] = pos
                pos += spt(t)
            block = lambda t, s: d[start * 512 + (first[t] + s) * 256:start * 512 + (first[t] + s) * 256 + 256]
            used = []

            def follow(t, s):
                out = []
                while t:
                    used.append((t, s))
                    b = block(t, s)
                    out.append(b)
                    t, s = b[0], b[1]
                    if len(used) > pos:
                        return out
                return out

            def tree(t, s):
                for b in follow(t, s):
                    for i in range(8):
                        e = b[i * 32:i * 32 + 32]
                        if e[2]:
                            if e[2] & 15 == 6:
                                used.append((e[3], e[4]))
                                h = block(e[3], e[4])
                                tree(h[0], h[1])
                            elif len(follow(e[3], e[4])) != e[30] + 256 * e[31]:
                                used.append(None)
            if typ == 1:
                used += [(1, s) for s in range(34)]
                tree(1, 34)
                bam = b"".join(block(1, 2 + i) for i in range(32))
                free = {(t, s) for t in range(1, tracks + 1) for s in range(256) if bam[t * 32 + s // 8] & (0x80 >> s % 8)}
            elif typ == 4:
                used += [(40, 0), (40, 1), (40, 2)]
                tree(40, 3)
                free, good = set(), True
                for t in range(1, 81):
                    e = block(40, 1 + (t > 40))[16 + (t - 1) % 40 * 6:][:6]
                    f = {(t, s) for s in range(40) if e[1 + s // 8] >> s % 8 & 1}
                    if len(f) != e[0]:
                        used.append(None)
                    free |= f
            else:
                used += [(18, 0)] + ([(53, s) for s in range(19)] if typ == 3 else [])
                tree(18, 1)
                b, free = block(18, 0), set()
                for t in range(1, tracks + 1):
                    e = b[4 * t + 1:4 * t + 4] if t <= 35 else block(53, 0)[(t - 36) * 3:][:3]
                    f = {(t, s) for s in range(spt(t)) if e[s // 8] >> s % 8 & 1}
                    if len(f) != (b[4 * t] if t <= 35 else b[0xDD + t - 36]):
                        used.append(None)
                    free |= f
            return None not in used and len(used) == len(set(used)) and not free & set(used) and len(free) + len(used) == pos

        for name, reader, env, fast in (("cmdwrite", "cmdread", {}, 0), ("cmdwrite", "cmdread", {"FAKE_ID": "CMD HD"}, 0),
                                        ("cmdwrite", "cmdread", {"FAKE_ID": "CMD HD", "FAKE_STUCK": 1, "FAKE_TERR": 7}, 0),
                                        ("cmdwrite", "cmdread", {}, 1), ("cmdwrite", "cmdread", {"FAKE_ID": "CMD HD"}, 1),
                                        ("cmdwrite", "cmdread", {"FAKE_ID": "CMD HD", "FAKE_STUCK": 1, "FAKE_TERR": 7}, 1)):
            prog, w = writers[name], lambda *a, answer="", **k: run(*(["-F"] if fast and "-D" not in a and "-M" not in a else []), *a, prog=writers[name], answer=answer, **{**env, **k})
            ok = True
            for nr, typ, start, length in layout:
                put(base)
                steps = []
                n1 = size.get(typ, length * 2) * 256
                rc, out = w("-p", str(nr), *[os.path.join(pc, n) for n in local], "8")
                steps.append(rc == 0 and out.count("verify OK") == len(local) and back(reader, nr, "", **env) == wanted)
                now = open(disk, "rb").read()
                steps.append(now[:start * 512] == base[:start * 512] and now[start * 512 + n1:] == base[start * 512 + n1:])
                rc, out = w("-p", str(nr), os.path.join(pc, "hello.prg"), "8")              # exists
                steps.append(rc == 2 and "already exists" in out and open(disk, "rb").read() == now)
                rc, out = w("-p", str(nr), "-R", "--name=HELLO", os.path.join(pc, "noext"), "8")     # replace, not confirmed
                steps.append(rc == 1 and open(disk, "rb").read() == now)
                rc, out = w("-p", str(nr), "-R", "--name=HELLO", os.path.join(pc, "noext"), "8", answer="YES\n")
                new_state = {**wanted, "HELLO.PRG": local["noext"]}
                steps.append(rc == 0 and "replaced" in out and back(reader, nr, "", **env) == new_state)
                rc, out = w("-p", str(nr), "-R", "--name=HELLO", os.path.join(pc, "one.prg"), "8", answer="YES\n", **{"FAKE_TCORRUPT" if fast else "FAKE_CORRUPT": 1})
                state = back(reader, nr, "", **env)
                steps.append(rc == 1 and ("NOT WRITTEN" in out if fast else "VERIFY ERROR" in out and state.pop("CMDWRITE.0.PRG", None) is not None) and state == new_state)
                steps.append(used_blocks_ok(open(disk, "rb").read(), start, typ, length))
                w("-p", str(nr), "-D", "8", "CMDWRITE*", answer="YES\n")
                now = open(disk, "rb").read()
                rc, out = w("-p", str(nr), "-D", "8", "F?", answer="no\n")
                steps.append(rc == 1 and out.count("PRG") == 10 and open(disk, "rb").read() == now)
                rc, out = w("-p", str(nr), "-D", "8", "f?", answer="YES\n")
                steps.append(rc == 0 and out.count("deleted") == 10 and back(reader, nr, "", **env) == {n: c for n, c in new_state.items() if not (len(n) == 6 and n[0] == "F")})
                now = open(disk, "rb").read()
                rc, out = w("-p", str(nr), os.path.join(pc, "f3.prg"), "8", FAKE_WP=1)
                steps.append(rc == 1 and "write protect" in out.lower() and open(disk, "rb").read() == now)
                rc, out = w("-p", str(nr), "--name=NEW", os.path.join(pc, "m_y-game.prg"), "8", FAKE_FULLAT=9000)
                steps.append(fast or rc == 1 and "DISK FULL" in out and "was removed" in out and "NEW.PRG" not in back(reader, nr, "", **env))
                steps.append(used_blocks_ok(open(disk, "rb").read(), start, typ, length))
                if typ == 2:
                    rc, out = w("-p", str(nr), big, "8")
                    steps.append(rc == 2 and "Not enough space" in out)
                if typ == 1:
                    put(base)
                    rc, out = w("-p", str(nr), "-M", "8", "/GAMES/")
                    rc2, out2 = w("-p", str(nr), "-M", "8", "/games/ACTION")
                    rc3, out3 = w("-p", str(nr), *[os.path.join(pc, n) for n in local], "8", "/GAMES/ACTION/")
                    rc4, out4 = w("-p", str(nr), "-R", os.path.join(pc, "hello.prg"), "8", "/GAMES/ACTION/", answer="YES\n")
                    rc5, out5 = w("-p", str(nr), "-M", "8", "/GAMES")
                    steps.append((rc, rc2, rc3, rc4, rc5) == (0, 0, 0, 0, 2) and back(reader, nr, "/GAMES/ACTION/", **env) == wanted and back(reader, nr, "", **env) == {})
                    steps.append(used_blocks_ok(open(disk, "rb").read(), start, typ, length))
                    rc, out = w("-p", str(nr), "-D", "8", "GAMES", answer="YES\n")
                    steps.append(rc == 1 and "skipped" in out)
                if not all(steps):
                    print(name, nr, steps, out[-1200:])
                ok = ok and all(steps)
            report("%s%s writes, replaces and deletes files %s" % (name, " --fast" if fast else "", env or ""), ok)
        # --fast: many files (more directory blocks, full directory), and an error at every single write
        ok = True
        many = []
        for i in range(150):
            many.append(os.path.join(pc, "z%d.prg" % i))
            with open(many[-1], "wb") as f:
                f.write(rnd.randbytes(1 + i % 7 * 200))
        content = {"Z%d.PRG" % i: open(m, "rb").read() for i, m in enumerate(many)}
        for nr, typ, start, length in layout:
            good = lambda: used_blocks_ok(open(disk, "rb").read(), start, typ, length)
            put(base)
            rc, out = run("-F", "-p", str(nr), *many, "8", prog=writers["cmdwrite"])
            got = back("cmdread", nr, "")
            n = 144 if typ in (2, 3) else 150
            steps = [rc == (0 if n == 150 else 1), len(got) == n and all(content[k] == v for k, v in got.items()), n == 150 or "directory is full" in out, good()]
            put(base)
            rc, out = run("-F", "-p", str(nr), *many[:8], "8", prog=writers["cmdwrite"])
            state, before = back("cmdread", nr, ""), open(disk, "rb").read()
            steps.append(rc == 0 and len(state) == 8 and good())
            seen = set()
            for num in (1, 3, 4, 100):          # 1: a retry helps, 3: old state is restored, 100: nothing helps
                for at in range(1, 9):
                    put(before)
                    rc, out = run("-F", "-p", str(nr), many[150 - 1], "8", prog=writers["cmdwrite"], FAKE_TCORRUPT=at, FAKE_TCNUM=num)
                    now = back("cmdread", nr, "")
                    new = now.pop("Z149.PRG", None)
                    if num == 100:
                        steps.append(rc == 0 or "NOT WRITTEN" in out)
                        continue
                    seen.add((num, rc))
                    steps.append((rc == 0) == (new == content["Z149.PRG"]) and (rc == 0 or new is None) and now == state)
                    steps.append(good() or "validate" in out)
                    if num == 3:
                        steps.append(good())
            steps.append({(1, 0), (1, 1), (3, 1)} <= seen)
            put(before)                         # checksum method unusable: blocks are compared normally
            rc, out = run("-F", "-p", str(nr), many[149], "8", prog=writers["cmdwrite"], FAKE_BADCRC=1)
            steps.append(rc == 0 and "checksum of the drive was wrong" in out and back("cmdread", nr, "") == {**state, "Z149.PRG": content["Z149.PRG"]})
            put(before)                         # and it does not accept wrong data either
            rc, out = run("-F", "-p", str(nr), many[149], "8", prog=writers["cmdwrite"], FAKE_BADCRC=1, FAKE_TCORRUPT=1)
            steps.append(rc == 1 and "NOT WRITTEN" in out and back("cmdread", nr, "") == state)
            if not all(steps):
                print("fast", nr, steps, out[-600:])
            ok = ok and all(steps)
        report("cmdwrite --fast with full directories and write errors", ok)
        rc, _ = run("-C", "TEST", os.path.join(tmp, "whole2.d81"))
        put(open(os.path.join(tmp, "whole2.d81"), "rb").read())
        rc, out = run(*[os.path.join(pc, n) for n in local], "8", prog=writers["cmdwrite"])
        rc2, out2 = run("-y", "-R", os.path.join(pc, "one.prg"), "8", prog=writers["cmdwrite"])
        ok = rc == rc2 == 0 and "YES" not in out2 and "replaced" in out2 and back("cmdread", 0, "") == wanted
        now = open(disk, "rb").read()
        for args in ((os.path.join(pc, "one.prg"),), ("8",), ("8", os.path.join(pc, "one.prg")), ("-D", "8", ""), (os.path.join(pc, "one.prg"), "8", "NODIR"),
                     ("--name=A:B", os.path.join(pc, "one.prg"), "8"), ("--name=THIS NAME IS TOO LONG", os.path.join(pc, "one.prg"), "8"), (os.path.join(pc, "nofile"), "8")):
            ok = ok and run(*args, prog=writers["cmdwrite"])[0] == 2 and open(disk, "rb").read() == now
        ok = ok and run(os.path.join(pc, "one.prg"), "8", prog=writers["cmdwrite"], FAKE_ID="JIFFYX")[0] == 2 and open(disk, "rb").read() == now
        report("cmdwrite with a true 1581 disk and with wrong arguments", ok)
        # damaged directory: endless chain
        broken = bytearray(disk4)
        o = parts[2][2] * 512 + 34 * 256
        broken[o:o + 2] = bytes([1, 34])
        put(broken)
        rc, out = run("-p", "5", "8", prog=readers["cmdread"], FAKE_ID="CMD HD")
        rc2, out2 = run("-p", "5", "8", prog=readers["cmdread"], FAKE_ID="JIFFYX")
        report("cmdread stops at damaged directories and other drives", rc == 2 and "damaged" in out and rc2 == 2 and "is not a CMD FD" in out2)
    try:
        import py65  # noqa: F401
    except ImportError:
        print("py65 is not installed, skipping the fast loader simulation")
    else:
        for buf in (20, 16, 12, 8):
            p = subprocess.run([sys.executable, os.path.join(here, "sim_turbo.py"), str(buf)], stdout=subprocess.PIPE)
            report("fast loader simulation, buffer %d" % buf, p.returncode == 0)
            p = subprocess.run([sys.executable, os.path.join(here, "sim_turbo.py"), str(buf), "hd"], stdout=subprocess.PIPE)
            report("fast loader simulation for the CMD HD, buffer %d" % buf, p.returncode == 0)
            p = subprocess.run([sys.executable, os.path.join(here, "sim_turbo.py"), str(buf), "hdw"], stdout=subprocess.PIPE)
            report("fast loader simulation for the CMD HD with writing, buffer %d" % buf, p.returncode == 0)
            for kind in ([], ["hdw"]):
                p = subprocess.run([sys.executable, os.path.join(here, "sim_turbo.py"), str(buf), "chk", *kind], stdout=subprocess.PIPE)
                report("fast loader simulation with checksums%s, buffer %d" % (" for the CMD HD" if kind else "", buf), p.returncode == 0)
            p = subprocess.run([sys.executable, os.path.join(here, "sim_check.py"), str(buf)], stdout=subprocess.PIPE)
            report("fast verify simulation, buffer %d" % buf, p.returncode == 0)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
