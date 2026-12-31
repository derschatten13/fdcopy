# fdcopy

*[Deutsche Anleitung](README.md)*

Copy disk images to and from **CMD FD-2000 / FD-4000** drives with a **ZoomFloppy** (xum1541) and
[OpenCBM](https://github.com/OpenCBM/OpenCBM) on Windows, in the style of `d64copy`.

- Writes and reads complete `.d1m`, `.d2m`, `.d4m` and `.d81` images.
- **No 2.88 MB PC floppy drive needed:** the FD drive does the reading and writing.
- **Built-in fast loader**, about 7 KB/s over the serial cable. It runs in the drive's RAM and works with the
  stock ZoomFloppy firmware.
- **Fast verify:** the drive calculates the checksums itself, so the data is not sent back over the cable.
- Formats unformatted disks automatically.
- Includes **`fdformat`** to format empty disks.

> **Warning:** when writing, a disk with a matching layout is overwritten **without asking**. Use `--ask` to get a
> confirmation prompt, and write-protect disks you care about. `fdformat` erases the disk without asking.

## Requirements

- Windows, 64 bit
- [OpenCBM](https://opencbm.trikaliotis.net/) 0.4.99.104 (64 bit) with a working WinUSB driver for the ZoomFloppy
- CMD FD-2000 or FD-4000. ED disks (`.d4m`) need an FD-4000.
- For the fast loader, the FD should be the only device on the serial bus.

## Installation

Download [`bin/fdcopy.exe`](bin/fdcopy.exe) and [`bin/fdformat.exe`](bin/fdformat.exe) and copy them anywhere, for example to `C:\Program Files\opencbm`.
The programs are not signed, so Windows may show a warning at the first start.

Test the connection. This does not write any data to the disk (12 is the device number of the drive):

```
fdcopy -S 12
```

## Examples

`12` is the device number of the drive. File names with spaces need quotation marks.

### Writing

```
fdcopy "My Game.d2m" 12               write an HD image to disk and verify it
fdcopy "My Game.d4m" 12               write an ED image (FD-4000 only)
fdcopy disk1.d81 12                   write a D81 to a DD disk
fdcopy --ask game.d2m 12              ask before overwriting
fdcopy --format game.d2m 12           always format the disk first, without asking
fdcopy --dry-run game.d2m 12          only show what would happen
```

`fdcopy` formats unformatted disks itself, `fdformat` is not needed for that.

### Reading

```
fdcopy 12 backup.d2m                  save an HD disk as an image
fdcopy 12 backup.d4m                  save an ED disk as an image (FD-4000 only)
fdcopy 12 backup.d81                  save a 1581 disk as an image
fdcopy -I 12 rest.d2m                 damaged disk, unreadable blocks are left empty
```

The whole disk is always read, with all partitions.

### Formatting

```
fdformat -t hdn 12 "MY DISK,01"       HD, one large Native partition
fdformat -t hd8 12 "MY DISK,01"       HD, two 1581 partitions
fdformat -t edn 12 "MY DISK,01"       ED, one large Native partition (FD-4000 only)
fdformat -t 81 12 "MY DISK,01"        DD, true 1581 disk
fdformat -f -t edn 12 "MY DISK,01"    ED disk that is formatted as HD, back to ED
```

### Showing and checking

```
fdcopy -i 12                          show the partitions of the disk
fdcopy -i game.d4m                    show partitions and files of an image
fdcopy -c game.d4m 12                 compare the disk with the image
fdcopy -S 12                          test the connection and the fast loader
```

## All commands: fdcopy

```
fdcopy [OPTION]... SOURCE TARGET
```

One of `SOURCE` and `TARGET` is an image file, the other one is a device number (4-30).

| Task | Command |
|---|---|
| Write an image and verify it | `fdcopy game.d4m 12` |
| Read a disk into an image | `fdcopy 12 backup.d4m` |
| Show partitions and files of an image | `fdcopy -i game.d4m` |
| Show the partitions of a disk | `fdcopy -i 12` |
| Compare a disk with an image | `fdcopy -c game.d4m 12` |
| Test the fast loader | `fdcopy -S 12` |

### Options

| Option | Meaning |
|---|---|
| `-h`, `--help` | show the help |
| `-V`, `--version` | show the version |
| `-@`, `--adapter=plugin:bus` | OpenCBM plugin and bus to use |
| `-q`, `--quiet` | errors only |
| `-n`, `--no-progress` | no progress bar and no clock while formatting |
| `-i`, `--info` | show the contents of an image or the partitions of a disk |
| `-c`, `--check` | compare a disk with an image |
| `-S`, `--speed-test` | test the fast loader without touching the disk contents |
| `-t`, `--transfer=MODE` | `auto` (default, same as `serial2`), `serial2`/`s2` (fast loader), `original` (slow, standard protocol) |
| `-r`, `--retry-count=COUNT` | number of retries (default 3) |
| `-b`, `--bam-only` | write allocated blocks only, see below |
| `-f`, `--format` | always format before writing, without asking and without checking the disk type |
| `-N`, `--no-verify` | do not verify after writing |
| `-a`, `--ask` | ask before writing |
| `-d`, `--dry-run` | check everything, but do not write |
| `-I`, `--ignore-errors` | replace unreadable blocks by empty ones when reading |
| `-p`, `--partition=N` | write or check only partition N of the image |
| `-P`, `--target-partition=N` | use partition N of the disk instead |
| `-R`, `--resume=BLOCK` | resume an aborted write (needs `-p`) |
| `-L`, `--library=PATH` | use this `opencbm.dll` |

Note that `-d` and `-i` have a different meaning than in `d64copy`.

### When is the disk formatted?

| Disk | Action |
|---|---|
| unformatted | formatted, then written |
| formatted as another type (e.g. an ED disk for a `.d81` image) | refused, nothing is changed |
| right type, but other partitions than the image (number, type or size) | **asks**, then formats and writes |
| partitions match the image | written directly |

The type of an unformatted disk cannot be detected. Always insert the right one: DD for `.d1m` and `.d81`, HD for
`.d2m`, ED for `.d4m`.

Only the layout matters, not the files on the disk. With `-p`, the disk is never formatted.

### Writing D81 images to partitions

HD and ED disks can hold two or four D81 images, one per 1581 partition. The other partitions stay unchanged:

```
fdformat -t ed8 12 "GAMES,01"
fdcopy -P 1 first.d81 12
fdcopy -P 2 second.d81 12
```

### BAM-only copy

`-b` skips blocks that are marked free and saves time on images that are not full. **Do not use it for disks that
keep data outside the directory.** Check first: `fdcopy -i` must report
`0 blocks marked free still contain data` for every partition.

## All commands: fdformat

```
fdformat [OPTION]... --type=TYPE DEVICE NAME[,ID]
```

| Type | Disk | Result |
|---|---|---|
| `81` | DD | true 1581 disk without partitions |
| `DD8` / `DDN` | DD | CMD 800K, one 1581 partition / one Native partition |
| `HD8` / `HDN` | HD | CMD 1.6M, two 1581 partitions / one Native partition |
| `ED8` / `EDN` | ED | CMD 3.2M, four 1581 partitions / one Native partition (FD-4000 only) |

| Option | Meaning |
|---|---|
| `-t`, `--type=TYPE` | format, see above (required) |
| `-f`, `--force` | do not check the type of the inserted disk |
| `-a`, `--ask` | ask before formatting |
| `-q`, `--quiet` | show errors only |
| `-@`, `--adapter=plugin:bus` | OpenCBM plugin and bus to use |
| `-L`, `--library=PATH` | use this `opencbm.dll` |
| `-h`, `--help` / `-V`, `--version` | show the help / the version |

The ID after the comma is optional.

All data on the disk is erased. If the disk is already formatted as another type (DD, HD, ED), fdformat refuses to
format it unless `--force` is given. `--ask` asks before formatting. For other partition layouts use the CMD FD-TOOLS.

`cbmformat` and `cbmforng` from OpenCBM are for the 1541 only and must not be used with FD drives.

### Exit codes

`0` success, `1` differences or unreadable blocks (or not confirmed with `--ask`), `2` error, `3` aborted,
`4` the drive stopped responding.

## Speed

Measured times in minutes for full disks:

| Drive, disk | Write | Verify | Read | Format |
|---|---|---|---|---|
| FD-4000, ED (12800 blocks) | 11:14 | 2:59 | 9:04 | 1:25 |
| FD-2000, HD (6400 blocks) | 5:59 | 1:54 | 5:04 | 1:25 |
| `.d81` on DD (3200 blocks) | 3:18 (FD-4000) | 1:10 | 2:40 (FD-2000) | 1:39 (FD-4000), 1:22 (FD-2000) |

For comparison: with the standard protocol (about 0.7 KB/s instead of 7 KB/s), a full ED disk takes 76 minutes to
write and 78 minutes to compare.

## Status

| Function | Real FD-4000 (DOS V1.40) | Real FD-2000 | Simulation |
|---|---|---|---|
| Fast loader (`--speed-test`) | yes | yes | yes |
| Write and verify, one Native partition | yes (ED) | yes (HD) | yes |
| Read a disk into an image | yes (ED), identical to the original image | yes (HD), identical to the original image | yes |
| Automatic formatting | yes (ED) | yes (HD) | yes |
| `fdformat` | yes (HD, ED, 1581 format) | yes (HD, 1581 format) | yes |
| `.d81` on a true 1581 disk | written and verified | verified and read (the disk written by the FD-4000), identical to the original image | yes |
| CMD DD disks (`.d1m`), one Native partition | formatted, read, written and verified (nearly empty disk) | not yet confirmed | yes |
| `.d81` to 1581 partitions (`-P`) | yes (HD, both partitions) | not yet confirmed | yes |
| Creating mixed partition layouts (1541, 1571, Native, 1581) | yes (HD), written and verified | yes (HD), written, verified and read, identical to the original image | yes |

**Practical test:** a game (Metal Dust) loads on real hardware without problems from ED, HD and DD disks written with
fdcopy.

Reports are welcome.

### Known limitations

- **Custom layouts:** everything except one large Native partition or only 1581 partitions is created by writing the
  partition table in the system area of the disk directly. The table is checked before and after writing. You may be
  asked to remove and reinsert the disk, so that the drive reads the new table. This works on a real FD-2000 and
  FD-4000 with HD disks; mixed layouts on ED and DD disks are not yet confirmed. If the partitions on the disk
  already match, fdcopy writes them without formatting.
- **System area:** partition contents are copied block by block, but the system area is not. When reading a disk, it
  is rebuilt from the partition list.
- **Not tested:** drive firmware older than V1.40, adapters other than the ZoomFloppy, and damaged disks.
- **Copy protection** is not supported, only the logical blocks of the partitions.

## Troubleshooting

| Message | What to do |
|---|---|
| `ZoomFloppy not found` | Plug it in and check the WinUSB driver ([Zadig](https://zadig.akeo.ie/) can install it). |
| `20,READ ERROR` on track 1, `74,DRIVE NOT READY` | Is the disk spinning? Is it the right type (DD/HD/ED)? Try another disk. Old drives may need cleaning. |
| `26,WRITE PROTECT ON` or `The disk is write protected` | Remove the write protection. |
| `The fast loader no longer responds` | Remove the disk, power-cycle the drive, replug the ZoomFloppy. Disconnect other drives or use `-t original`. |

In case of an error, fdcopy prints the last steps of the communication with the drive. Please include them in bug
reports.

## How it works

- Blocks are read and written by logical track and sector inside a partition, with the drive's job queue
  (`$80` read, `$90` write), as documented in the CMD FD manual.
- The fast loader is uploaded to free drive RAM at `$3800` and started with `M-E`. It uses the `serial2` protocol
  that the stock xum1541 firmware already supports. Every packet of up to four blocks carries a checksum.
- To verify, a small program in the drive calculates a CRC-16 for each block; only checksums are transferred. Before
  that, three blocks are cross-checked with normal reads.
- The FD normally reads everything back after writing. If fdcopy verifies the disk anyway, it switches this off while
  writing (`U0>V0`) and restores it afterwards. With `--no-verify` it stays on.
- The partition table is on the physical track 80, after the data. It is accessed with the jobs `$FC` and `$FE`.

## Building

Only needed if you want to change something:

```
make -C src            # needs mingw-w64 (x86_64-w64-mingw32-gcc)
make -C src turbo      # after changing turbo.s or check.s; needs cc65 and Python 3
```

Tests run on Linux without hardware (gcc; `pip install py65` for the loader simulation):

```
python3 tests/run-tests.py
```

| Path | Contents |
|---|---|
| `src/fdcopy.c` | the program |
| `src/fdformat.c` | fdformat, shares its drive functions with `fdcopy.c` |
| `src/turbo.s` | fast loader, 65C02 code for the drive |
| `src/check.s` | fast verify, 65C02 code for the drive |
| `src/turbo_inc.h` | assembled drive code, generated by `src/mkturbo.py` |
| `tests/` | simulated drive and tests |
| `bin/` | ready-to-use Windows programs |

## License and credits

GNU General Public License, version 2 or later, see [LICENSE](LICENSE). This is the license that OpenCBM uses.

- The send and receive routines of the fast loader are derived from [OpenCBM](https://github.com/OpenCBM/OpenCBM),
  copyright 1999 Michael Klein (BSD license, notice in [`src/turbo.s`](src/turbo.s)).
- The port assignment of the FD drives was taken from the source of the [VICE](https://vice-emu.sourceforge.io/)
  emulator.
- The program was developed with the help of Claude (Anthropic).

fdcopy is not affiliated with CMD or the OpenCBM project. It comes without any warranty: keep backups of your disks.
