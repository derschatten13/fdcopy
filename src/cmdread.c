/*
 * cmdread - show directories of a CMD FD or CMD HD and copy single files to the PC, using OpenCBM
 * and a ZoomFloppy. The type of the drive is detected automatically. It only reads.
 *
 * It shares the drive functions of fdcopy.c.
 *
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation;
 * either version 2 of the License, or (at your option) any later version.
 */
#define ANYDRIVE            /* FD and HD */
#define FDFORMAT            /* leave out main() of fdcopy.c */
#include "fdcopy.c"
#define RVERSION "0.7"
#ifdef CMDWRITE
#define PROG "cmdwrite"
#else
#define PROG "cmdread"
#endif
#define DRIVE "CMD FD-2000/FD-4000 or CMD HD"
#define EX_DEV "12"

typedef struct { u8 type, t, s, name[16]; int blocks; } Entry;
static Part part; static long part_blocks;

/* Like die(), but terminate the fast loader first, so that the drive responds again */
static void quit(const char *f, ...)
{
    char m[600]; va_list a;
    va_start(a, f); vsnprintf(m, sizeof m, f, a); va_end(a);
    if (turbo_on) { ntrace = 0; turbo_end(1, 0); ntrace = 0; }
    die("%s", m);
}

/* ---- Blocks ---- */
static int sectors(int t)       /* number of sectors of track t, 0 = no such track */
{
    if (t < 1) return 0;
    if (part.type == 1) return t <= part.size / 128 ? 256 : 0;
    if (part.type == 4) return t <= 80 ? 40 : 0;
    if (t > (part.type == 3 ? 70 : 35)) return 0;
    return spt41(t > 35 ? t - 35 : t);
}

static u8 ahead[4][BLOCK]; static int ah_t, ah_s, ah_n;
/* Read a block; with the fast loader, up to n blocks at once are kept for the next calls */
static int get_block(int t, int s, int n, u8 *d)
{
    int r, e = 1, max = sectors(t);
    if (s >= max) return fail("Illegal track or sector: %d, %d", t, s);
    if (t == ah_t && s >= ah_s && s < ah_s + ah_n) { memcpy(d, ahead[s - ah_s], BLOCK); return 0; }
    if (!turbo) return block_io(0, t, s, d);
    if (n > 4) n = 4;
    if (n > max - s) n = max - s;
    ah_n = 0;
    for (r = 0; r < RETRIES && e; r++) e = turbo_read(t, s, ahead[0], n);
    if (e && n > 1) { n = 1; for (r = 0; r < RETRIES && e; r++) e = turbo_read(t, s, ahead[0], 1); }
    if (e) return fail("Reading track %d, sector %d: drive error $%02X", t, s, e);
    ah_t = t; ah_s = s; ah_n = n; memcpy(d, ahead[0], BLOCK);
    return 0;
}

/* ---- Names ---- */
static int ascii(int c)         /* PETSCII: unshifted letters are shown as capitals */
{
    if (c >= 0xC1 && c <= 0xDA) return c - 0xC1 + 'a';
    if (c >= 0x61 && c <= 0x7A) return c;
    if (c == 0xA4) return '_';
    return c >= 32 && c <= 0x5D ? c : '?';
}

static void name_text(const u8 *n, char *o)
{ int i; for (i = 0; i < 16 && n[i] != 0xA0; i++) o[i] = (char)ascii(n[i]); o[i] = 0; }

static int match(const char *p, const char *n)      /* * and ? as wildcards, upper case = lower case */
{
    if (*p == '*') return match(p + 1, n) || (*n && match(p, n + 1));
    if (!*p || !*n) return !*p && !*n;
    return (*p == '?' || toupper((u8)*p) == toupper((u8)*n)) && match(p + 1, n + 1);
}

static void host_name(const char *n, char *o)       /* make a valid Windows file name */
{
    static const char *const dev[] = { "CON", "PRN", "AUX", "NUL", NULL }; int i, l; char *p = o;
    for (i = 0; dev[i]; i++) if (!_stricmp(n, dev[i])) *p++ = '_';
    if ((!_strnicmp(n, "COM", 3) || !_strnicmp(n, "LPT", 3)) && isdigit((u8)n[3]) && !n[4]) *p++ = '_';
    for (; *n; n++) *p++ = strchr("/\\:*?\"<>|", *n) ? '_' : *n;
    *p = 0;
    for (l = (int)strlen(o); l && (o[l - 1] == ' ' || o[l - 1] == '.'); l--) o[l - 1] = '_';
    if (!*o) strcpy(o, "_");
}

/* ---- Directory ---- */
static const char *type_name(int t)
{ static const char *const n[] = { "DEL", "SEQ", "PRG", "USR", "REL", "CBM", "DIR" }; t &= 15; return t < 7 ? n[t] : "???"; }

/* Header block t,s (for 1541/1571: BAM); returns the entries in a malloc'ed list */
static Entry *read_dir(int t, int s, int *count, u8 *head)
{
    u8 b[BLOCK]; Entry *e = NULL; int n = 0, i; long guard = 0;
    if (get_block(t, s, 1, head) < 0) quit("%s", err);
    t = head[0]; s = head[1];
    if (part.type == 2 || part.type == 3) { t = 18; s = 1; }
    while (t) {
        if (++guard > part_blocks) quit("The directory is damaged (endless chain)");
        if (get_block(t, s, 4, b) < 0) quit("The directory is damaged: %s", err);
        for (i = 0; i < 8; i++) {
            const u8 *x = b + i * 32;
            if (!x[2]) continue;
            if (!(e = realloc(e, (n + 1) * sizeof *e))) quit("Out of memory");
            e[n].type = x[2]; e[n].t = x[3]; e[n].s = x[4]; memcpy(e[n].name, x + 5, 16); e[n].blocks = x[30] | x[31] << 8; n++;
        }
        t = b[0]; s = b[1];
    }
    *count = n;
    return e;
}

static long blocks_free(void)
{
    u8 b[BLOCK]; long n = 0; int t, i;
    if (part.type == 1) {
        for (t = 0; t <= part.size / 128; t++) {
            if (t % 8 == 0 && get_block(1, 2 + t / 8, 4, b) < 0) return -1;
            if (t) for (i = 0; i < 32; i++) { int v = b[t % 8 * 32 + i]; for (; v; v &= v - 1) n++; }
        }
    } else if (part.type == 4) {
        for (t = 1; t <= 80; t++) {
            if (t % 40 == 1 && get_block(40, 1 + t / 40, 1, b) < 0) return -1;
            if (t != 40) n += b[16 + (t - 1) % 40 * 6];
        }
    } else {
        if (get_block(18, 0, 1, b) < 0) return -1;
        for (t = 1; t <= 35; t++) if (t != 18) n += b[t * 4];
        if (part.type == 3 && b[3] & 0x80) for (t = 36; t <= 70; t++) if (t != 53) n += b[0xDD + t - 36];
    }
    return n;
}

static void show_dir(const Entry *e, int n, const u8 *head)
{
    int i, o = part.type == 2 || part.type == 3 ? 0x90 : 4; char nm[17]; long f;
    name_text(head + o, nm);
    printf("\nPartition %d: \"%s\"\n  Blocks  Type  Name\n", part.nr, nm);
    for (i = 0; i < n; i++) {
        name_text(e[i].name, nm);
        printf("  %6d  %s%c%c %s\n", e[i].blocks, type_name(e[i].type), e[i].type & 0x40 ? '<' : ' ', e[i].type & 0x80 ? ' ' : '*', nm);
    }
    if ((f = blocks_free()) >= 0) printf("  %ld blocks free\n", f);
}

/* ---- Files ---- */
/* Read a file completely; returns malloc'ed data or NULL (err is set; stop: aborted) */
static u8 *load_file(const Entry *e, const char *nm, long *size)
{
    u8 b[BLOCK], *d = malloc(65536); long len = 0, cap = 65536, cnt = 0; int t = e->t, s = e->s, n = 1, k;
    if (!d) quit("Out of memory");
    while (t) {
        if (++cnt > part_blocks) { fail("endless chain, the file is damaged"); free(d); return NULL; }
        if (get_block(t, s, n, b) < 0 || stop) { free(d); return NULL; }
        if (len + BLOCK > cap && !(d = realloc(d, cap = cap * 2))) quit("Out of memory");
        n = b[0] == t && b[1] == s + 1 ? 4 : 1;         /* consecutive blocks: read ahead */
        k = b[0] ? 254 : b[1] < 1 ? 0 : b[1] - 1;
        memcpy(d + len, b + 2, k); len += k;
        t = b[0]; s = b[1];
        if (!no_progress && cnt % 16 == 0) { printf("\r  %-16s  %ld blocks ", nm, cnt); fflush(stdout); }
        if (turbo_on) beat = GetTickCount();
    }
    *size = len;
    return d;
}

#ifndef CMDWRITE
static int save_file(const Entry *e, const char *dir)
{
    char nm[17], hn[24], path[MAX_PATH]; u8 *d; long len = 0; FILE *f;
    size_t l = strlen(dir); DWORD t1 = GetTickCount(), ms;
    name_text(e->name, nm); host_name(nm, hn);
    snprintf(path, sizeof path, "%s%s%s.%c%c%c", dir, !l || strchr("/\\", dir[l - 1]) ? "" : SEP, hn,
             type_name(e->type)[0] | 32, type_name(e->type)[1] | 32, type_name(e->type)[2] | 32);
    if ((f = fopen(path, "rb"))) { fclose(f); printf("  %-16s  %s already exists, skipped\n", nm, path); return 1; }
    d = load_file(e, nm, &len);
    if (!no_progress) printf("\r%60s\r", "");
    if (stop) return 1;
    if (!d) { printf("  %-16s  NOT SAVED: %s\n", nm, err); return 1; }
    ms = GetTickCount() - t1;
    f = fopen(path, "wb");
    if (!f || (len && fwrite(d, 1, len, f) != (size_t)len) || fclose(f)) quit("Cannot write %s", path);
    free(d);
    printf("  %-16s  %ld bytes, %.1f KB/s -> %s\n", nm, len, len / 1.024 / (ms ? ms : 1), path); fflush(stdout);
    return 0;
}
#endif

/* Select the partition (0 = current) and start the fast loader; returns the partition to restore */
static int open_part(int nr)
{
    int old = 0, ht, hs, r, e; u8 a[BLOCK], b[BLOCK]; double u, d;
    if (!HD) { Part p[32]; int f81, n; if (nr > 31) die("This drive has no partition %d", nr); disk(&f81, p, &n, 0); if (f81) { if (nr > 0) die("This is a 1581 disk without partitions"); nr = -1; part = WHOLE; } }
    if (nr >= 0) {
        old = current_part(); if (!nr) nr = old;
        MUST(part_info(nr, &part)); MUST(drain());
        if (!part.type) ntrace = 0, die("There is no partition %d", nr);
        if (part.nr != nr) die("Drive returned partition %d instead of %d", part.nr, nr);
        if (part.type > 4) ntrace = 0, die("Partition %d has no Commodore directory (type %s)", nr, part.type == 5 ? "1581 CP/M" : "unknown");
    }
    part_blocks = nblocks(&part);
    select_part(part.nr);
    if (!turbo) return old;
    /* the fast loader must read the same data as the drive itself */
    ht = part.type == 1 ? 1 : part.type == 4 ? 40 : 18; hs = part.type == 1;
    if (block_io(0, ht, hs, a) < 0) die("%s", err);
    turbo_start(); turbo_echo(4, &u, &d);
    for (r = 0, e = 1; r < RETRIES && e; r++) e = turbo_read(ht, hs, b, 1);
    if (e || memcmp(a, b, BLOCK)) { turbo_end(ht, hs); die("The fast loader does not read the same data as the drive. Please use --transfer=original."); }
    return old;
}

/* Follow the subdirectories in pat; *rest = what remains behind the last slash. Returns the entries
 * of the last directory. If dos is given, it gets the path as the DOS needs it: //DIR/SUB/ */
static int dir_t, dir_s;        /* header of the directory found by follow_path() */
static Entry *follow_path(char *pat, char **rest, int *count, u8 *head, char *dos)
{
    Entry *e; char *p, *q; int i, n, l;
    dir_t = part.type == 1 ? 1 : part.type == 4 ? 40 : 18; dir_s = part.type == 1;
    e = read_dir(dir_t, dir_s, &n, head);
    if (dos) *dos = 0;
    for (p = pat; *p == '/'; p++) ;
    while ((q = strchr(p, '/'))) {
        char nm[17]; int t, s; *q = 0;
        for (i = 0; i < n; i++) { name_text(e[i].name, nm); if ((e[i].type & 0x8F) == 0x86 && match(p, nm)) break; }
        if (i == n) { ntrace = 0; quit("There is no subdirectory \"%s\"", p); }
        if (dos) {
            if (strlen(dos) > 150) quit("The path is too long");
            if (!*dos) strcpy(dos, "//");
            for (l = (int)strlen(dos), t = 0; t < 16 && e[i].name[t] != 0xA0; t++) dos[l++] = (char)e[i].name[t];
            dos[l++] = '/'; dos[l] = 0;
        }
        t = dir_t = e[i].t; s = dir_s = e[i].s; free(e); e = read_dir(t, s, &n, head);
        for (p = q + 1; *p == '/'; p++) ;
    }
    *rest = p; *count = n;
    return e;
}

#ifndef CMDWRITE
static void rusage(FILE *f)
{
    fputs(
"Usage: " PROG " [OPTION]... DEVICE [NAME [FOLDER]]\n"
"Show a directory of a " DRIVE " or copy files from it to the PC\n"
"\n"
PROG " only reads, it never writes to the drive.\n"
"\n"
"Without NAME, the directory is shown. NAME may contain * and ? as wildcards and a path to a\n"
"subdirectory of a Native partition: /DIR/NAME. /DIR/ shows this subdirectory.\n"
"PRG, SEQ and USR files are supported. Existing files on the PC are never overwritten.\n"
"\n"
"Options:\n"
"  -h, --help                display this help and exit\n"
"  -V, --version             display version information and exit\n"
"  -@, --adapter=plugin:bus  tell OpenCBM which backend plugin and bus to use\n"
"  -n, --no-progress         do not display progress information\n"
"  -p, --partition=N         partition; without this option, the current one is used\n"
"  -t, --transfer=TRANSFER   auto or serial2 (fast loader, default), original (slow)\n"
"  -r, --retry-count=COUNT   set retry count (default 3)\n"
"  -L, --library=PATH        use this opencbm.dll\n"
"\n"
"Examples:\n"
"  " PROG " -p 1 " EX_DEV "                       show the directory of partition 1\n"
"  " PROG " -p 1 " EX_DEV " \"METAL DUST\"          copy a file to the current folder\n"
"  " PROG " -p 1 " EX_DEV " \"LEVEL*\" D:\\Games     copy several files to a folder\n"
"  " PROG " -p 1 " EX_DEV " \"/ACTION/PACMAN\"      copy a file from a subdirectory\n", f);
}

int main(int argc, char **argv)
{
    static const struct option lo[] = {
        {"help", 0, 0, 'h'}, {"version", 0, 0, 'V'}, {"adapter", 1, 0, '@'}, {"no-progress", 0, 0, 'n'}, {"partition", 1, 0, 'p'},
        {"transfer", 1, 0, 't'}, {"retry-count", 1, 0, 'r'}, {"library", 1, 0, 'L'}, {0, 0, 0, 0} };
    const char *dll = NULL, *dir = "."; char pat[256] = "", *p; size_t l; u8 head[BLOCK]; Entry *e;
    int o, nr = 0, n, i, old, rc = 0, found = 0;
    if (argc < 2) { rusage(stdout); printf("\nThis is a command line tool. Press Enter to exit ..."); fflush(stdout); getchar(); return 2; }
    while ((o = getopt_long(argc, argv, "hV@:np:t:r:L:", lo, NULL)) != -1) switch (o) {
        case 'h': rusage(stdout); return 0;
        case 'V': printf(PROG " " RVERSION "\n"); return 0;
        case '@': adapter = optarg; break;
        case 'n': no_progress = 1; break;
        case 'p': nr = (int)number(optarg, 1, 254, "--partition"); break;
        case 't':
            l = strlen(optarg);
            if (l && (!strncmp(optarg, "auto", l) || !strncmp(optarg, "serial2", l) || !strcmp(optarg, "s2"))) turbo = 1;
            else if (l && !strncmp(optarg, "original", l)) turbo = 0;
            else die("Unknown transfer mode: %s (valid: auto, original, serial2)", optarg);
            break;
        case 'r': retries = (int)number(optarg, 1, 99, "--retry-count"); break;
        case 'L': dll = optarg; break;
        default: fprintf(stderr, "Try `" PROG " --help' for more information.\n"); return 2;
    }
    n = argc - optind;
    if (n < 1 || n > 3) { fprintf(stderr, PROG ": wrong number of arguments\nTry `" PROG " --help' for more information.\n"); return 2; }
    if (!is_device(argv[optind])) die("The device number comes first");
    dev = (u8)number(argv[optind], 4, 30, "Device number");
    if (n > 1) { if (strlen(argv[optind + 1]) >= sizeof pat) die("The name is too long"); strcpy(pat, argv[optind + 1]); }
    if (n > 2) { dir = argv[optind + 2]; if (strlen(dir) > MAX_PATH - 40) die("The folder name is too long"); }
    printf(PROG " " RVERSION "\n"); fflush(stdout);
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    drive_open(dll);
    old = open_part(nr);
    e = follow_path(pat, &p, &n, head, NULL);
    if (!*p) show_dir(e, n, head);
    else {
        if (n && strcmp(dir, ".")) CreateDirectoryA(dir, NULL);
        for (i = 0; i < n && !stop; i++) {
            char nm[17]; int ty = e[i].type & 15; name_text(e[i].name, nm);
            if (!match(p, nm)) continue;
            found++;
            if (ty < 1 || ty > 3) { printf("  %-16s  type %s is not supported, skipped\n", nm, type_name(ty)); rc = 1; continue; }
            if (!(e[i].type & 0x80)) { printf("  %-16s  was not closed properly, skipped\n", nm); rc = 1; continue; }
            rc |= save_file(&e[i], strcmp(dir, ".") ? dir : "");
        }
        if (!found) { printf("No file matches \"%s\".\n", p); rc = 1; }
    }
    free(e);
    if (turbo) turbo_end(1, 0);
    if (stop) { printf("Aborted.\n"); rc = 3; }
    restore(old);
    finish(rc);
    return rc;
}
#endif /* CMDWRITE */
