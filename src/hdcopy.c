/*
 * hdcopy - copy partitions of a CMD HD to disk images and vice versa, using OpenCBM and a ZoomFloppy.
 * It only writes to an existing partition of the same type and size as the image, after a question.
 * For reading, a variant of the fast loader is used that contains no code for writing.
 *
 * It shares the drive functions of fdcopy.c.
 *
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation;
 * either version 2 of the License, or (at your option) any later version.
 */
#define HDCOPY
#define FDFORMAT            /* leave out main() of fdcopy.c */
#include "fdcopy.c"
#include <ctype.h>
#define HDVERSION "0.9"
#ifdef _WIN32
#define SEP "\\"
#else
#define SEP "/"
#endif

static const char *hd_type(int t)
{ return t == 5 ? "81 CP/M" : t == 6 ? "Printer" : t == 7 ? "Foreign" : t == 255 ? "System" : tname(t); }

static const char *hd_ext(int t)
{ return t == 1 ? "dnp" : t == 2 ? "d64" : t == 3 ? "d71" : t == 4 || t == 5 ? "d81" : NULL; }

static void hd_show(const Part *p)
{
    int k; char tr[12] = "-";               /* tracks: the size --create needs */
    if (p->type == 1) sprintf(tr, "%ld", p->size / 128);
    printf("  %3d  %-7s  %6ld  %6s  %6ld KB  ", p->nr, hd_type(p->type), p->size * 2, tr, p->size / 2);
    for (k = 0; k < 16 && p->name[k] != 0xA0 && p->name[k]; k++) {
        int c = p->name[k] & 0x7F; putchar(c >= 32 && c < 127 ? c : '?'); }
    putchar('\n'); fflush(stdout);
}
static int hd_cpm;           /* partition type 1581 CP/M */
static int hd_old;           /* partition that was current before */
#define HEAD "   No  Type     Blocks  Tracks       Size  Name\n"

static int hd_list(void)
{
    Part p; int i, n = 0; long sum = 0;
    printf(HEAD); fflush(stdout);
    for (i = 1; i < 255 && !stop; i++) {
        if (!no_progress) { printf("\r  checking partition %d ... ", i); fflush(stdout); }
        MUST(part_info(i, &p));
        if (!p.type) continue;
        if (!no_progress) printf("\r%40s\r", "");
        if (p.nr != i) die("Drive returned partition %d instead of %d", p.nr, i);
        hd_show(&p); n++; sum += p.size;
    }
    if (!no_progress) printf("\r%40s\r", "");
    MUST(drain());
    if (stop) { printf("Aborted.\n"); return 3; }
    printf("%d partitions, %.1f MB\n", n, sum / 2048.0);
    return 0;
}

/* Read partition p completely to d; returns the number of unreadable blocks. what = text for the
 * progress display. With the fast loader, three blocks are read in the normal way first and compared. */
static long hd_load(const Part *p, u8 *d, int ignore, const char *what)
{
    u8 chk[3][BLOCK]; long cnt = nblocks(p), b, bad = 0, pos[3]; int i, m, r, e, t, s, t2, s2; double u1, d1;
    select_part(p->nr);
    if (turbo) {
        pos[0] = 0; pos[1] = cnt / 2; pos[2] = cnt - 1;
        for (i = 0; i < 3; i++) { block_ts(p, pos[i], &t, &s); if (block_io(0, t, s, chk[i]) < 0) { if (!ignore) die("%s", err); pos[i] = -1; } }
        turbo_start(); turbo_echo(4, &u1, &d1);
        for (i = 0; i < 3; i++) if (pos[i] >= 0) {
            u8 x[BLOCK]; block_ts(p, pos[i], &t, &s);
            for (r = 0, e = 1; r < RETRIES && e; r++) e = turbo_read(t, s, x, 1);
            if (e || memcmp(x, chk[i], BLOCK)) { turbo_end(t, s);
                if (e) die("Fast loader: track %d, sector %d: drive error $%02X", t, s, e);
                die("The fast loader does not read the same data as the drive (track %d, sector %d).\n"
                    "Please use --transfer=original.", t, s); }
        }
    }
    progress(what, p->nr, 0, cnt);
    for (b = 0; b < cnt; b += m) {
        u8 *o = d + b * BLOCK;
        block_ts(p, b, &t, &s); m = 1;
        if (stop) { if (turbo) turbo_end(t, s); restore(hd_old); die("Aborted."); }
        if (turbo) {
            for (; m < 4 && b + m < cnt; m++) { block_ts(p, b + m, &t2, &s2); if (t2 != t) break; }
            for (r = 0, e = 1; r < RETRIES && e; r++) e = turbo_read(t, s, o, m);
            for (i = 0; e && i < m; i++) {                      /* find the bad block */
                int e1 = 1;
                for (r = 0; r < RETRIES && e1; r++) e1 = turbo_read(t, s + i, o + i * BLOCK, 1);
                if (!e1) continue;
                if (!ignore) { turbo_end(t, s); restore(hd_old); die("Reading track %d, sector %d: drive error $%02X", t, s + i, e1); }
                printf("\n  Reading track %d, sector %d: drive error $%02X\n", t, s + i, e1);
                memset(o + i * BLOCK, 0, BLOCK); bad++;
            }
        } else if (block_io(0, t, s, o) < 0) {
            if (!ignore) { char why[400]; strcpy(why, err); restore(hd_old); die("%s", why); }
            printf("\n  %s\n", err); memset(o, 0, BLOCK); bad++;
        }
        progress(what, p->nr, b + m, cnt);
    }
    if (turbo) turbo_end(t, s);
    return bad;
}

/* Get partition nr and check that path is a matching image name; returns the number of blocks */
static long hd_select(int nr, const char *path, Part *p)
{
    const char *ext = strrchr(path, '.'), *want;
    MUST(part_info(nr, p)); MUST(drain());
    if (!p->type) ntrace = 0, die("There is no partition %d on this drive", nr);
    if (p->nr != nr) die("Drive returned partition %d instead of %d", p->nr, nr);
    printf(HEAD); hd_show(p);
    if (!(want = hd_ext(p->type))) ntrace = 0, die("Partitions of this type cannot be copied");
    if (!ext || _stricmp(ext + 1, want)) ntrace = 0, die("This partition needs a .%s image", want);
    hd_cpm = p->type == 5; if (hd_cpm) p->type = 4;
    if (nblocks(p) > p->size * 2 || p->size > 32640 || (p->type == 1 && p->size % 128)) die("Partition %d has an unexpected size", nr);
    hd_old = current_part();
    return nblocks(p);
}

static int hd_read(int nr, const char *path, int ignore)
{
    Part p; u8 *d; long cnt, bad; FILE *f;
    if ((f = fopen(path, "rb"))) ntrace = 0, die("%s already exists; please choose another name", path);
    cnt = hd_select(nr, path, &p);
    if (!(d = calloc(cnt, BLOCK))) die("Out of memory");
    bad = hd_load(&p, d, ignore, "reading");
    f = fopen(path, "wb");
    if (!f || fwrite(d, BLOCK, cnt, f) != (size_t)cnt || fclose(f)) die("Cannot write %s", path);
    free(d);
    printf("Saved: %s\n", path);
    if (bad) printf("WARNING: %ld blocks were unreadable and are empty in the image.\n", bad);
    fflush(stdout);
    restore(hd_old);
    return bad ? 1 : 0;
}

/* Compare partition and image; returns the number of different blocks */
static long hd_compare(const Part *p, const u8 *img)
{
    long cnt = nblocks(p), b, wrong = 0; int t, s; u8 *d = calloc(cnt, BLOCK);
    if (!d) die("Out of memory");
    hd_load(p, d, 0, "verifying");
    for (b = 0; b < cnt; b++) if (memcmp(d + b * BLOCK, img + b * BLOCK, BLOCK)) {
        block_ts(p, b, &t, &s);
        if (++wrong <= 10) printf("  Mismatch: track %d, sector %d\n", t, s);
    }
    free(d);
    if (wrong) printf("%ld blocks are different.\n", wrong); else printf("Verify OK, everything is identical.\n");
    fflush(stdout);
    return wrong;
}

static const char *hd_error(int e)
{ static char b[60]; if (e == 8) return "the hard drive is write protected"; sprintf(b, "drive error $%02X", e); return b; }

/* Write one packet with retries */
static int hd_put(const Part *p, long b, int m, const u8 *img)
{
    int t, s, r, e = 1; block_ts(p, b, &t, &s);
    for (r = 0; r < RETRIES && e > 0; r++) { e = turbo_packet(1, t, s, img + b * BLOCK, m); if (e == 1) e = 0; if (e == 8) break; }
    return e;
}

static int hd_packet(const Part *p, long b, long cnt)       /* up to 4 blocks of the same track */
{
    int t, s, t2, s2, m; block_ts(p, b, &t, &s);
    for (m = 1; m < 4 && b + m < cnt; m++) { block_ts(p, b + m, &t2, &s2); if (t2 != t) break; }
    return m;
}

static void hd_dump(const char *what, const u8 *d)
{ int i; printf("    %s", what); for (i = 0; i < 16; i++) printf(" %02X", d[i]); putchar('\n'); }

/* On a real CMD HD, a fast write to a 1581 CP/M partition reported success, but track 1, sector 0 was
 * unchanged. Try this block again with the normal command; the final verify has the last word. */
static void hd_block0(const Part *p, const u8 *d, u8 *x)
{
    printf("  Track 1, sector 0 was not written by the fast loader:\n");
    hd_dump("image:    ", d); hd_dump("on drive: ", x);
    if (block_io(1, 1, 0, (u8 *)d) < 0) { printf("  Normal write command: %s\n", err); return; }
    if (block_io(0, 1, 0, x) < 0) { printf("  Reading it back: %s\n", err); return; }
    printf("  After the normal write command: %s\n", memcmp(x, d, BLOCK) ? "still different" : "correct");
    select_part(p->nr);
    if (block_io(0, 1, 0, x) < 0) { printf("  Reading it again: %s\n", err); return; }
    printf("  After selecting the partition again: %s\n", memcmp(x, d, BLOCK) ? "different" : "correct");
    fflush(stdout);
}

#define UNFINISHED "\nThe contents of partition %d are incomplete now. Please write the image again."
static int hd_copy(const char *path, int nr, int check)
{
    Part p; u8 *d, next[BLOCK], x[BLOCK]; long cnt, b = 0, size; int m, i, e, t, s, rc; double u1, d1; FILE *f; char line[32];
    if (!(f = fopen(path, "rb"))) ntrace = 0, die("Cannot open %s", path);
    cnt = hd_select(nr, path, &p);
    fseek(f, 0, SEEK_END); size = ftell(f); rewind(f);
    if (size != cnt * BLOCK) ntrace = 0, die("%s has %ld bytes, but partition %d needs exactly %ld bytes. Nothing was changed.", path, size, nr, cnt * BLOCK);
    if (!(d = malloc(size)) || fread(d, 1, size, f) != (size_t)size) die("Cannot read %s", path);
    fclose(f);
    if (check) { rc = hd_compare(&p, d) ? 1 : 0; restore(hd_old); return rc; }

    printf("\nALL DATA in this partition of the hard drive will be OVERWRITTEN with:\n  %s\n"
           "Type \"YES\" to write: ", path); fflush(stdout);
    if (!fgets(line, sizeof line, stdin) || strcmp(strtok(line, "\r\n") ? line : "", "YES")) {
        printf("Aborted, nothing changed.\n"); return 1; }

    if (turbo) {
        /* Prove the way of writing with the first packet: read it back in the normal way, and
         * the block behind it must not have changed. */
        select_part(nr); m = hd_packet(&p, 0, cnt);
        block_ts(&p, m, &t, &s); if (block_io(0, t, s, next) < 0) die("%s\nNothing was changed.", err);
        hd_write = 1; turbo_start(); turbo_echo(16, &u1, &d1);
        block_ts(&p, m, &t, &s);
        for (i = 0, e = 1; i < RETRIES && e; i++) e = turbo_read(t, s, x, 1);
        if (e || memcmp(x, next, BLOCK)) { turbo_end(t, s); die("The fast loader does not read the same data as the drive. Nothing was changed.\nPlease use --transfer=original."); }
        e = hd_put(&p, 0, m, d); block_ts(&p, 0, &t, &s); turbo_end(t, s); hd_write = 0;
        if (e) die("Test write: %s", hd_error(e));
        select_part(nr);
        for (i = m; i >= 0; i--) {                  /* block 0 last */
            block_ts(&p, i, &t, &s);
            if (block_io(0, t, s, x) < 0) die("%s", err);
            if (!memcmp(x, i < m ? d + i * BLOCK : next, BLOCK)) continue;
            if (hd_cpm && !i) hd_block0(&p, d, x);
            else
                die("Test write: track %d, sector %d is not as expected. Stopped." UNFINISHED "\nPlease try --transfer=original.", t, s, nr);
        }
        printf("Test write OK.\n"); fflush(stdout);
        hd_write = 1; turbo_start(); hd_write = 0;
        progress("writing", nr, 0, cnt); t = 1; s = 0;
        for (b = m; b < cnt; b += m) {
            block_ts(&p, b, &t, &s);
            if (stop) { turbo_end(t, s); restore(hd_old); die("Aborted." UNFINISHED, nr); }
            m = hd_packet(&p, b, cnt);
            if ((e = hd_put(&p, b, m, d))) { turbo_end(t, s); restore(hd_old); die("Writing track %d, sector %d: %s" UNFINISHED, t, s, hd_error(e), nr); }
            progress("writing", nr, b + m, cnt);
        }
        turbo_end(t, s);
    } else {
        select_part(nr); progress("writing", nr, 0, cnt);
        for (; b < cnt; b++) {
            block_ts(&p, b, &t, &s);
            if (stop) { restore(hd_old); die("Aborted." UNFINISHED, nr); }
            if (block_io(1, t, s, d + b * BLOCK) < 0) { char why[400]; strcpy(why, err); restore(hd_old); die("%s" UNFINISHED, why, nr); }
            progress("writing", nr, b + 1, cnt);
        }
    }
    rc = hd_compare(&p, d) ? 1 : 0;
    restore(hd_old);
    return rc;
}

/* Save all partitions to a folder; existing images are skipped, so an aborted backup can go on */
static int hd_all(const char *dir, int ignore)
{
    static Part p[255]; int n = 0, i, k, m, rc = 0, done = 0, skipped = 0; long sum = 0; DWORD t = GetTickCount(), sec;
    char path[MAX_PATH], name[17]; const char *ext; FILE *f; size_t l = strlen(dir);
    if (l > MAX_PATH - 40) die("The folder name is too long");
    CreateDirectoryA(dir, NULL);
    for (i = 1; i < 255 && !stop; i++) {
        if (!no_progress) { printf("\r  checking partition %d ... ", i); fflush(stdout); }
        MUST(part_info(i, &p[n]));
        if (p[n].type) { if (p[n].nr != i) die("Drive returned partition %d instead of %d", p[n].nr, i); n++; }
    }
    if (!no_progress) printf("\r%40s\r", "");
    MUST(drain());
    for (i = 0; i < n && !stop; i++) {
        if (!(ext = hd_ext(p[i].type))) { printf("Partition %d (%s) cannot be read, skipped.\n", p[i].nr, hd_type(p[i].type)); continue; }
        for (k = m = 0; k < 16 && p[i].name[k] != 0xA0 && p[i].name[k]; k++) {
            int c = p[i].name[k] & 0x7F; name[m++] = isalnum(c) || c == ' ' || c == '-' ? (char)c : '_'; }
        while (m && name[m - 1] == ' ') m--;
        name[m] = 0;
        snprintf(path, sizeof path, "%s%s%03d %s.%s", dir, l && strchr("/\\", dir[l - 1]) ? "" : SEP, p[i].nr, name, ext);
        if ((f = fopen(path, "rb"))) { fclose(f); printf("%s already exists, skipped.\n", path); skipped++; continue; }
        printf("\nPartition %d of this drive (%d of %d):\n", p[i].nr, i + 1, n);
        rc |= hd_read(p[i].nr, path, ignore); done++; sum += p[i].size;
    }
    sec = (GetTickCount() - t) / 1000;
    printf("\n%d partitions saved (%.1f MB) in %lu:%02lu, %d skipped.\n", done, sum / 2048.0,
           (unsigned long)sec / 60, (unsigned long)sec % 60, skipped);
    if (stop) { printf("Aborted.\n"); return 3; }
    return rc;
}

/* Create an empty, formatted Native partition image (layout: CMD FD manual, appendix C).
 * title = NAME or NAME,ID */
static int hd_create(int tracks, const char *title, const char *path)
{
    const char *id = strchr(title, ','); size_t len = id ? (size_t)(id - title) : strlen(title), i; long b;
    u8 *d, *h, *m, c1 = '0', c2 = '1'; FILE *f;
    const char *ext = strrchr(path, '.');
    if (!ext || _stricmp(ext + 1, "dnp")) die("The name of the image must end with .dnp");
    if (len < 1 || len > 16) die("The disk name must have 1 to 16 characters");
    if (id) { if (strlen(id + 1) != 2) die("The disk ID must have two characters");
              c1 = (u8)toupper((u8)id[1]); c2 = (u8)toupper((u8)id[2]); }
    for (i = 0; i < len; i++) { int c = toupper((u8)title[i]);
        if (c < 32 || c > 95 || strchr("\",:=*?$@\\_^", c)) die("The disk name contains an invalid character"); }
    if ((f = fopen(path, "rb"))) die("%s already exists; please choose another name", path);
    if (!(d = calloc(tracks, 65536))) die("Out of memory");
    h = d + 256;                                                    /* 1/1: header of the root directory */
    h[0] = 1; h[1] = 34; h[2] = 'H'; memset(h + 4, 0xA0, 25);
    for (i = 0; i < len; i++) h[4 + i] = (u8)toupper((u8)title[i]);
    h[22] = c1; h[23] = c2; h[25] = '1'; h[26] = 'H'; h[32] = h[33] = 1;
    m = d + 2 * 256;                                                /* 1/2 - 1/33: BAM, 1 = free */
    m[2] = 'H'; m[3] = 0xB7; m[4] = c1; m[5] = c2; m[6] = 0xC0; m[8] = (u8)tracks;
    memset(m + 32, 0xFF, 8192 - 32);
    for (b = 0; b < 35; b++) m[32 + b / 8] &= (u8)~(0x80 >> b % 8);
    d[34 * 256 + 1] = 0xFF;                                         /* 1/34: empty directory block */
    f = fopen(path, "wb");
    if (!f || fwrite(d, 65536, tracks, f) != (size_t)tracks || fclose(f)) die("Cannot write %s", path);
    free(d);
    printf("Created: %s\nEmpty Native image with %d tracks for a partition with %ld blocks, %ld blocks free.\n",
           path, tracks, tracks * 256L, tracks * 256L - 35);
    return 0;
}

/* Park or unpark the heads: job $FA (stop unit) or $F8 (start unit) in the first slot of the job
 * queue, for the drive that is selected there (normally the built-in one). The drive may be deaf
 * while it does this. No I command afterwards, because that would access the disk. */
static int hd_park(int park)
{
    u8 w[7] = { 'M', '-', 'W', 0x20, 0, 1, 0 }, q[6] = { 'M', '-', 'R', 0x20, 0, 1 }, r[8]; DWORD t = GetTickCount();
    w[6] = park ? 0xFA : 0xF8;
    printf(park ? "Parking the heads ...\n" : "Starting the hard drive ...\n"); fflush(stdout);
    MUST(send_data(15, w, 7));
    for (r[0] = 0x80; r[0] & 0x80; ) {
        if (GetTickCount() - t > 60000) die("The hard drive does not report the end of the operation");
        Sleep(500);
        if (send_data(15, q, 6) < 0 || receive(15, r, sizeof r) < 1) r[0] = 0x80;
    }
    if (r[0] > 1) die("The hard drive reports error $%02X", r[0]);
    if (park) printf("The heads are parked. You can switch off the hard drive now.\n"
                     "To use it again, switch it off and on or use --unpark.\n");
    else printf("The hard drive is ready again.\n");
    return 0;
}

static void hd_usage(FILE *f)
{
    fputs(
"Usage: hdcopy --info DEVICE\n"
"       hdcopy --partition=N DEVICE IMAGE        read\n"
"       hdcopy --partition=N IMAGE DEVICE        write\n"
"       hdcopy --partition=N --check IMAGE DEVICE\n"
"       hdcopy --all DEVICE FOLDER\n"
"       hdcopy --speed-test DEVICE\n"
"       hdcopy --park|--unpark DEVICE\n"
"       hdcopy --create=TRACKS NAME[,ID] IMAGE"
"\n"
"Copy partitions of a CMD HD to .d64/.d71/.d81/.dnp disk images and vice versa\n"
"\n"
"An image can only be written to an existing partition of the same type and size.\n"
"All data in this partition is overwritten; hdcopy always asks before.\n"
"\n"
"Options:\n"
"  -h, --help                display this help and exit\n"
"  -V, --version             display version information and exit\n"
"  -@, --adapter=plugin:bus  tell OpenCBM which backend plugin and bus to use\n"
"  -q, --quiet               quiet output, errors only\n"
"  -n, --no-progress         do not display progress information\n"
"\n"
"  -i, --info                show the partitions of the hard drive\n"
"  -S, --speed-test          test the fast loader without touching the disk\n"
"  -C, --create=TRACKS       create an empty .dnp image; TRACKS = size of the\n"
"                            partition as shown by --info (1-255)\n"
"  -P, --park                park the heads, e.g. before transport\n"
"  -U, --unpark              start the hard drive again after --park\n"
"  -c, --check               compare a partition with an image, do not write\n"
"  -p, --partition=N         partition to read, write or check (1-254)\n"
"  -a, --all                 save all partitions to a folder; images that already\n"
"                            exist there are skipped\n"
"  -t, --transfer=TRANSFER   set transfermode; valid modes:\n"
"                              auto (default, same as serial2)\n"
"                              original       (slowest)\n"
"                              serial2 or s2  (fast loader)\n"
"                            `serial2' won't work if more than one device is\n"
"                            connected to the IEC bus\n"
"  -r, --retry-count=COUNT   set retry count (default 3)\n"
"  -I, --ignore-errors       replace unreadable blocks by empty ones\n"
"  -L, --library=PATH        use this opencbm.dll\n"
"\n"
"Images: .d64 (1541), .d71 (1571), .d81 (1581), .dnp (Native)\n"
"\n"
"Examples:\n"
"  hdcopy -i 13              show all partitions of the hard drive in device 13\n"
"  hdcopy -p 5 13 games.dnp  save partition 5 as an image\n"
"  hdcopy -p 5 games.dnp 13  write the image to partition 5 and verify it\n"
"  hdcopy -C 50 GAMES games.dnp\n"
"                            create an empty image for a partition with 12800 blocks\n"
"  hdcopy -a 13 backup       save all partitions to the folder backup\n", f);
}

int main(int argc, char **argv)
{
    static const struct option lo[] = {
        {"help", 0, 0, 'h'}, {"version", 0, 0, 'V'}, {"adapter", 1, 0, '@'}, {"quiet", 0, 0, 'q'},
        {"no-progress", 0, 0, 'n'}, {"info", 0, 0, 'i'}, {"speed-test", 0, 0, 'S'}, {"all", 0, 0, 'a'},
        {"create", 1, 0, 'C'}, {"park", 0, 0, 'P'}, {"check", 0, 0, 'c'}, {"unpark", 0, 0, 'U'}, {"partition", 1, 0, 'p'},
        {"transfer", 1, 0, 't'}, {"retry-count", 1, 0, 'r'}, {"ignore-errors", 0, 0, 'I'},
        {"library", 1, 0, 'L'}, {0, 0, 0, 0} };
    const char *dll = NULL; size_t l; int o, mode = 0, quiet = 0, ign = 0, nr = 0, all = 0, check = 0, create = 0, writing, n, rc;
    if (argc < 2) { hd_usage(stdout); printf("\nThis is a command line tool. Press Enter to exit ..."); fflush(stdout); getchar(); return 2; }
    while ((o = getopt_long(argc, argv, "hV@:qniSPUC:cap:t:r:IL:", lo, NULL)) != -1) switch (o) {
        case 'h': hd_usage(stdout); return 0;
        case 'V': printf("hdcopy %s\n", HDVERSION); return 0;
        case '@': adapter = optarg; break;
        case 'q': quiet = no_progress = 1; break;
        case 'n': no_progress = 1; break;
        case 'i': case 'S': case 'P': case 'U':
            if (mode && mode != o) die("Only one of --info, --speed-test, --park and --unpark can be used"); mode = o; break;
        case 'a': all = 1; break;
        case 'c': check = 1; break;
        case 'C': create = (int)number(optarg, 1, 255, "--create"); break;
        case 'p': nr = (int)number(optarg, 1, 254, "--partition"); break;
        case 't':
            l = strlen(optarg);
            if (!l) die("--transfer: mode is missing");
            if (!strncmp(optarg, "auto", l) || !strncmp(optarg, "serial2", l) || !strcmp(optarg, "s2")) turbo = 1;
            else if (!strncmp(optarg, "original", l)) turbo = 0;
            else die("Unknown transfer mode: %s (valid: auto, original, serial2)", optarg);
            break;
        case 'r': retries = (int)number(optarg, 1, 99, "--retry-count"); break;
        case 'I': ign = 1; break;
        case 'L': dll = optarg; break;
        default: fprintf(stderr, "Try `hdcopy --help' for more information.\n"); return 2;
    }
    n = argc - optind;
    if (create) {
        if (mode || all || check || nr) die("--create cannot be combined with other actions");
        if (n != 2) { fprintf(stderr, "hdcopy: --create needs a disk name and an image name\nTry `hdcopy --help' for more information.\n"); return 2; }
        if (quiet && !freopen("NUL", "w", stdout)) return 2;
        printf("hdcopy %s\n", HDVERSION);
        return hd_create(create, argv[optind], argv[optind + 1]);
    }
    if (n != (mode ? 1 : 2)) { fprintf(stderr, "hdcopy: wrong number of arguments\nTry `hdcopy --help' for more information.\n"); return 2; }
    if (mode ? !is_device(argv[optind]) : is_device(argv[optind]) == is_device(argv[optind + 1]))
        die("Exactly one device number is needed");
    writing = !mode && is_device(argv[optind + 1]);
    if ((mode || all) && check) die("--check is for a single partition only");
    if (check && !writing) die("--check: the image file comes first, then the device");
    if (writing && all) die("--all is for reading only");
    if (writing && ign) die("--ignore-errors is for reading only");
    if (mode && (nr || all)) die("--partition and --all cannot be used with this option");
    if (all && nr) die("Only one of --partition and --all can be used");
    if (!mode && !nr && !all) die("Please select a partition with --partition=N or use --all; `hdcopy --info %s' shows them", argv[optind + writing]);
    dev = (u8)number(argv[optind + writing], 4, 30, "Device number");
    if (quiet && !freopen("NUL", "w", stdout)) return 2;
    printf("hdcopy %s\n", HDVERSION); fflush(stdout);
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    drive_open(dll);
    rc = mode == 'S' ? do_speed() : mode == 'P' || mode == 'U' ? hd_park(mode == 'P') : mode == 'i' ? hd_list() : writing ? hd_copy(argv[optind], nr, check) : all ? hd_all(argv[optind + 1], ign) : hd_read(nr, argv[optind + 1], ign);
    finish(rc);
    return rc;
}
