![fdcopy](.github/banner.svg)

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
- Includes **`hdcopy`** to save and write the partitions of a **CMD HD** (experimental).
- Includes **`cmdread`** and **`cmdwrite`** to copy single files, for FD and HD.

![Output of fdcopy, recorded with the simulated drive from tests/](.github/screenshot.png)

> **Warning:** writing an image replaces the old contents of the disk. All programs ask before they overwrite or delete
> existing data and only continue after the input `YES`. `--yes` (or `-y`) skips the question, for example in batch files.
> They also ask if a disk seems to be unformatted, because the drive does not always recognize a disk at once. Write-protect disks you care about.

## Requirements

- Windows, 64 bit
- [OpenCBM](https://opencbm.trikaliotis.net/) 0.4.99.104 (64 bit) with a working WinUSB driver for the ZoomFloppy
- CMD FD-2000 or FD-4000. ED disks (`.d4m`) need an FD-4000.
- For the fast loader, the FD should be the only device on the serial bus.

## Installation

Download [`bin/fdcopy.exe`](bin/fdcopy.exe), [`bin/fdformat.exe`](bin/fdformat.exe) and, if needed,
[`bin/hdcopy.exe`](bin/hdcopy.exe), [`bin/cmdread.exe`](bin/cmdread.exe) and [`bin/cmdwrite.exe`](bin/cmdwrite.exe), and
copy them anywhere, for example to `C:\Program Files\opencbm`. If this folder is
in the `Path` environment variable, the commands work everywhere.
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
fdcopy --yes game.d2m 12              overwrite without asking
fdcopy --format game.d2m 12           always format the disk first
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
| `-C`, `--create` | create an empty image, see [below](#creating-empty-images) |
| `-t`, `--transfer=MODE` | `auto` (default, same as `serial2`), `serial2`/`s2` (fast loader), `original` (slow, standard protocol) |
| `-r`, `--retry-count=COUNT` | number of retries (default 3) |
| `-b`, `--bam-only` | write allocated blocks only, see below |
| `-f`, `--format` | always format before writing, without checking the disk type |
| `-N`, `--no-verify` | do not verify after writing |
| `-y`, `--yes` | overwrite existing data without asking |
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
| unformatted | **asks**, then formats and writes |
| formatted as another type (e.g. an ED disk for a `.d81` image) | refused, nothing is changed |
| right type, but other partitions than the image (number, type or size) | **asks**, then formats and writes |
| partitions match the image | **asks**, then writes |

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
| `-y`, `--yes` | format without asking |
| `-q`, `--quiet` | show errors only |
| `-@`, `--adapter=plugin:bus` | OpenCBM plugin and bus to use |
| `-L`, `--library=PATH` | use this `opencbm.dll` |
| `-h`, `--help` / `-V`, `--version` | show the help / the version |

The ID after the comma is optional.

All data on the disk is erased. If the disk is already formatted as another type (DD, HD, ED), fdformat refuses to
format it unless `--force` is given. It asks before formatting. For other partition layouts use the CMD FD-TOOLS.

`cbmformat` and `cbmforng` from OpenCBM are for the 1541 only and must not be used with FD drives.

### Exit codes

`0` success, `1` differences or unreadable blocks (or question not confirmed), `2` error, `3` aborted,
`4` the drive stopped responding.

## hdcopy: CMD HD (experimental)

`hdcopy` copies partitions of a **CMD HD** to images on the PC and back. It uses the same fast loader.

> **Warning:** writing replaces the complete contents of the selected partition. `hdcopy` asks before, unless `--yes` is given. Make a
> backup with `--all` first.

| Task | Command |
|---|---|
| Show the partitions | `hdcopy -i 13` |
| Save all partitions to a folder | `hdcopy -a 13 D:\HD-Backup` |
| Save one partition | `hdcopy -p 8 13 games.dnp` |
| Write an image to a partition and verify it | `hdcopy -p 8 games.dnp 13` |
| Compare a partition with an image | `hdcopy -c -p 8 games.dnp 13` |
| Create an empty image | `hdcopy -C 50 "GAMES,01" games.dnp`, see [below](#creating-empty-images) |
| Test the fast loader | `hdcopy -S 13` |

`13` is the device number of the HD. For reading, it comes before the image, for writing behind it.

| Partition | Image |
|---|---|
| 1541 | `.d64` (174848 bytes) |
| 1571 | `.d71` (349696 bytes) |
| 1581, 1581 CP/M | `.d81` (819200 bytes) |
| Native | `.dnp`, exactly as large as the partition |

**Your own Native images:** `hdcopy -i` shows the size of the partition under `Tracks`. Create an empty image of this
size with `--create`, fill it, for example with DirMaster, and write it.

**Backup:** `--all` skips existing files, so an aborted backup can be continued. Use a new folder for a new backup. The
HD DOS and the partition table are not included. To restore a backup to a new drive, you need the CMD HD Utilities.

| Option | Meaning |
|---|---|
| `-i`, `--info` | show the partitions |
| `-a`, `--all` | save all partitions to a folder |
| `-p`, `--partition=N` | read, write or check this partition (1-254) |
| `-c`, `--check` | compare a partition with an image, do not write |
| `-C`, `--create` | create an empty image |
| `-S`, `--speed-test` | test the fast loader without touching the disk |
| `-P`, `--park` / `-U`, `--unpark` | park the heads / start the drive again |
| `-I`, `--ignore-errors` | replace unreadable blocks by empty ones when reading |
| `-t`, `-r`, `-n`, `-q`, `-@`, `-L`, `-h`, `-V` | same as `fdcopy` |

**Tested** on a real CMD HD-200 with HD DOS V1.92: complete backup of 11 partitions (27.5 MB in 84 minutes, no errors),
reading and writing all types (1541, 1571, 1581, 1581 CP/M and Native). Neighboring partitions were not changed, and a
game (Metal Dust) loads without problems from a Native partition written this way.

**Limitations:**

- In partitions of type **1581 CP/M**, the boot block (track 1, sector 0) is not written. The normal write command of the
  HD DOS does not change it either.
- **Parking:** on the tested HD, the drive started again at once, also with the original program from CMD. According to
  the manual, the built-in drive parks itself when it is switched off.
- `hdcopy` cannot create or delete partitions. Use the CMD HD-TOOLS for this.

## cmdread and cmdwrite: single files

These two programs copy single files and work with the **FD-2000, FD-4000 and CMD HD**. They detect the drive themselves.

| Task | Command |
|---|---|
| Show the directory | `cmdread -p 8 13` |
| Get a file | `cmdread -p 8 13 "PACMAN"` |
| Get several files into a folder | `cmdread -p 8 13 "LEVEL*" D:\Games` |
| Show a subdirectory | `cmdread -p 8 13 /ACTION/` |
| Get a file from a subdirectory | `cmdread -p 8 13 "/ACTION/PACMAN"` |
| Write a file | `cmdwrite -p 8 pacman.prg 13` |
| Write several files to a subdirectory | `cmdwrite -p 8 *.prg 13 /ACTION/` |
| Write with another name | `cmdwrite -p 8 --name="PACMAN" pm2.prg 13` |
| Replace an existing file | `cmdwrite -p 8 --replace pacman.prg 13` |
| Write fast, without the DOS (see below) | `cmdwrite -p 8 --fast pacman.prg 13` |
| Delete files | `cmdwrite -p 8 --delete 13 "PAC*"` |
| Create a subdirectory | `cmdwrite -p 8 --mkdir 13 /ACTION/` |

`13` is the device number. Without `-p`, the current partition is used. Never use `-p` with 1581 disks.

- **File types:** PRG, SEQ and USR. When reading, the extension `.prg`, `.seq` or `.usr` is added; when writing, it
  selects the type and is removed. REL files are not supported.
- **Names** are converted to capitals when writing and have up to 16 characters. `*` and `?` are wildcards. Use `?` for a
  slash in a file name.
- **Safety:** existing files are not simply overwritten, neither on the PC nor on the drive. `--replace` and `--delete`
  ask before, unless `--yes` is given. Every written file is read back and compared; when replacing, the old file is only deleted after that.
- **Speed:** reading with the fast loader 5 to 6 KB/s, writing 0.7 to 0.9 KB/s. When writing, the DOS of the drive manages
  everything itself. For many files, a complete image with `fdcopy` or `hdcopy` is faster.
- **`--fast`** (experimental) writes the blocks directly with the fast loader instead of using the DOS of the drive. The data goes to free
  blocks first and is checked with checksums, then the BAM and the directory are written. After an error, `cmdwrite` restores the old state
  or asks for a Validate. Speed including the check: 1.5 to 3.2 KB/s, about two to four times as fast. Date and time of
  the file stay empty.
- **Unclosed files** (marked with `*` in the directory) are not deleted by `cmdwrite`. Use the Validate command of the
  DOS, for example `cbmctrl command 13 "V8"` for partition 8. Then wait until the LED of the drive is off. This can take
  some minutes, and the drive does not answer during that time.

**Tested** on a real CMD HD-200 (HD DOS V1.92) with a Native partition: reading, writing, replacing and deleting, also in
subdirectories. The same on an FD-2000 (HD disk) and an FD-4000 (HD and ED disk), with one 1541, 1571, Native and 1581
partition each. `--fast` on all three drives with files up to 439 KB: identical content, and a Validate did not change the
number of free blocks. For `cmdread` and `cmdwrite`, 1541, 1571 and 1581 partitions of a
CMD HD are only simulated so far.

## Creating empty images

`fdcopy` and `hdcopy` can create empty, formatted images, which can be filled with DirMaster, for example. The extension
selects the type. No drive is needed for this.

| Command | Result |
|---|---|
| `fdcopy -C "NAME,01" new.d64` | 1541, 664 blocks free |
| `fdcopy -C "NAME,01" new.d71` | 1571, 1328 blocks free |
| `fdcopy -C "NAME,01" new.d81` | 1581, 3160 blocks free |
| `fdcopy -C "NAME,01" new.d2m` | HD disk, one Native partition (`.d1m` and `.d4m` likewise) |
| `fdcopy -C 1581 "NAME,01" new.d2m` | HD disk, two 1581 partitions (`.d1m` one, `.d4m` four) |
| `hdcopy -C 50 "NAME,01" new.dnp` | Native partition with 50 tracks, see `hdcopy -i` for the size |

The ID after the comma is optional. Existing files are never overwritten.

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
| Creating mixed partition layouts (1541, 1571, Native, 1581) | yes (HD and ED), written and verified | yes (HD), written, verified and read, identical to the original image | yes |

**Practical test:** a game (Metal Dust) loads on real hardware without problems from ED, HD and DD disks written with
fdcopy.

Reports are welcome.

### Known limitations

- **Custom layouts:** everything except one large Native partition or only 1581 partitions is created by writing the
  partition table in the system area of the disk directly. The table is checked before and after writing. You may be
  asked to remove and reinsert the disk, so that the drive reads the new table. This works on a real FD-2000 and
  FD-4000 with HD disks and on the FD-4000 with ED disks; mixed layouts on DD disks are not yet confirmed. If the partitions on the disk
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
| `src/hdcopy.c` | hdcopy, shares the drive functions of `fdcopy.c` |
| `src/cmdread.c`, `src/cmdwrite.c` | cmdread and cmdwrite, likewise |
| `src/turbo.s` | fast loader, 65C02 code for FD and HD |
| `src/check.s` | fast verify, 65C02 code for the drive |
| `src/turbo_inc.h`, `src/turbohd_inc.h` | assembled drive code, generated by `src/mkturbo.py` |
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
