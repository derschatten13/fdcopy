"""Run the drive part of the fast verify on a simulated 65C02 (needs py65)."""
import binascii, os, random, re, sys
from py65.devices.mpu65c02 import MPU

B = int(sys.argv[1])
inc = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "turbo_inc.h")).read()
code = [int(x) for x in re.search(r"check_%d\[\] = \{([^}]*)\}" % B, inc).group(1).split(",")]
table = [binascii.crc_hqx(bytes([i]), 0) for i in range(256)]
rnd = random.Random(B)
for first, count, bad in ((0, 128, None), (128, 128, None), (17, 23, None), (250, 6, None), (3, 1, None), (0, 9, 6)):
    m = MPU()
    mem = m.memory
    mem[0x3800:0x3800 + len(code)] = code
    mem[0x3A00:0x3B00] = [x & 255 for x in table]
    mem[0x3B00:0x3C00] = [x >> 8 for x in table]
    mem[0x3E00:0x3E04] = [7, first, count, 0]
    disk = {first + i: rnd.randbytes(256) for i in range(count)}
    before = list(mem)
    m.pc, m.sp, mem[0x1FE], mem[0x1FF] = 0x3800, 0xFD, 0xFF, 0x4F
    m.p |= 4
    steps = 0
    while m.pc != 0x5000:
        m.step()
        steps += 1
        assert steps < 9000000, hex(m.pc)
        if not m.p & 4 and steps % 700 == 0:
            for j in range(31, -1, -1):             # job queue interrupt
                if mem[0x28 + j] & 0x80:
                    t, s = mem[0x2800 + 2 * j], mem[0x2801 + 2 * j]
                    assert mem[0x28 + j] == 0x80 and t == 7
                    if s - first == bad:
                        mem[0x28 + j] = 5
                        continue
                    mem[0x300 + j * 256:0x400 + j * 256] = list(disk[s])
                    mem[0x28 + j] = 0
    if bad is not None:
        assert mem[0x3E03] == 5
        continue
    assert mem[0x3E03] == 0xA5
    crcs = [binascii.crc_hqx(disk[first + i], 0xFFFF) for i in range(count)]
    lo, hi = bytes(c & 255 for c in crcs), bytes(c >> 8 for c in crcs)
    assert bytes(mem[0x3C00:0x3C00 + count]) == lo and bytes(mem[0x3D00:0x3D00 + count]) == hi
    assert mem[0x3E04] | mem[0x3E05] << 8 == binascii.crc_hqx(lo + hi, 0xFFFF)
    allowed = set(range(0xF8, 0x100)) | set(range(0x100, 0x200)) | set(range(0x300 + B * 256, 0x700 + B * 256)) \
        | set(range(0x28 + B, 0x2C + B)) | set(range(0x2800 + 2 * B, 0x2808 + 2 * B)) \
        | set(range(0x3C00, 0x3E00)) | {0x3E01, 0x3E03, 0x3E04, 0x3E05}
    foreign = [hex(i) for i in range(0x10000) if before[i] != mem[i] and i not in allowed]
    assert not foreign, foreign
    if count == 128 and not first:
        print("%.1f ms per block at 2 MHz" % (m.processorCycles / 128 / 2000))
print("ok")
