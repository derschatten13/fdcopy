/*
 * cmdwrite - copy single files from the PC to a CMD FD or CMD HD, replace and delete files, create
 * subdirectories, using OpenCBM and a ZoomFloppy. The type of the drive is detected automatically.
 *
 * Normally, all changes are made by the DOS of the drive (OPEN, SCRATCH, RENAME, MD). With --fast, new
 * files are written with the fast loader: first the data to free blocks, which are checked, then the
 * BAM, and finally the directory entry. New files are checked again at the end. For these checks, the
 * drive reads the blocks and sends a CRC-16 for each one. Without --fast, files are read back.
 *
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation;
 * either version 2 of the License, or (at your option) any later version.
 */
#define CMDWRITE
#include "cmdread.c"
#define WCH 8               /* channel for writing */
#define MAXFILES 1000

typedef struct { char *path, name[17], old; int type; u8 *data; long size; int *bt, *bs; u8 *img; } Job;    /* bt, bs, img: blocks written with --fast */
static char dos_dir[200]; static Entry *ent; static int nent; static long nfree;

/* "8//DIR/:NAME" */
static void dos_name(char *o, const char *name)
{ sprintf(o, "%d%s:%s", part.nr, dos_dir, name); }

/* Text -> PETSCII; all letters become unshifted. Returns 0 if the DOS cannot use the name. */
static int petscii(const char *n, size_t len, char *o)
{
    size_t i;
    if (len < 1 || len > 16) return 0;
    for (i = 0; i < len; i++) {
        int c = toupper((u8)n[i]);
        if (c < 32 || c > 0x5F || strchr("\",:=*?$@/\\^", c)) return 0;
        o[i] = (char)(c == '_' ? 0xA4 : c);
    }
    o[i] = 0;
    return 1;
}

static int raw_name(const Entry *e, char *o)    /* name as in the directory; 0 = not usable in commands */
{
    int i, ok = 1;
    for (i = 0; i < 16 && e->name[i] != 0xA0; i++) { o[i] = (char)e->name[i]; if (!o[i] || strchr("\",:=*?", o[i]) || o[i] == 13) ok = 0; }
    o[i] = 0;
    return ok && i;
}

static Entry *find_entry(const char *pet)
{ char r[17]; int i; for (i = 0; i < nent; i++) { raw_name(&ent[i], r); if (!strcmp(r, pet)) return &ent[i]; } return NULL; }

/* Read the target directory again. Afterwards, the fast loader is still active. */
static void look(int nr, const char *dir)
{
    char pat[256], *rest; u8 head[BLOCK];
    strcpy(pat, dir); ah_n = 0;
    open_part(nr); free(ent);
    ent = follow_path(pat, &rest, &nent, head, dos_dir);
    nfree = blocks_free();
    if (nfree < 0) quit("%s", err);
}
static void leave(void) { if (turbo) turbo_end(1, 0); else close_channel(); }

static int confirm(const char *what)
{
    char line[32];
    printf("%s Type \"YES\" to continue: ", what); fflush(stdout);
    return fgets(line, sizeof line, stdin) && !strcmp(strtok(line, "\r\n") ? line : "", "YES");
}

/* After CLOSE, SCRATCH, RENAME and MD the DOS updates BAM and directory. A real CMD HD got stuck when
 * it was asked for the status at once, so leave it alone for a while. */
static void settle(void) { Sleep(1500); }

/* SCRATCH exactly one file; returns 0 if it was deleted */
static int scratch(const char *pet)
{
    char c[260] = "S"; int rc;
    dos_name(c + 1, pet);
    step("sending a command to the drive", -90);
    if (send_data(15, c, (int)strlen(c)) < 0) die("%s", err);
    settle();
    rc = ok_status(); if (rc == GARBLED) rc = drain();
    step(NULL, 0);
    if (rc < 0) return -1;
    if (!strncmp(stat_text, "01", 2) && strstr(stat_text, ",01,")) return 0;
    return fail("Drive reports: %s (the file may be locked)", stat_text);
}

/* Status while a file is open. No drain() here: its I command would close the file. */
static int open_status(void)
{
    int i, rc = -1;
    for (i = 0; i < 5; i++) { if ((rc = ok_status()) != GARBLED) return rc; Sleep(100); }
    return fail("Unintelligible drive status");
}

static int put_file(const Job *j, const char *pet)
{
    char c[260]; long pos, m; int rc = 0; DWORD last = GetTickCount(), t1 = last;
    dos_name(c, pet); sprintf(c + strlen(c), ",%c,W", type_name(j->type)[0]);
    note("OPEN", WCH, c, (int)strlen(c));
    step("opening the file on the drive", -45);
    if (p_open(drv, dev, WCH, c, strlen(c))) die("Device %d does not respond", dev);
    step("waiting for the drive status after opening the file", -45);
    Sleep(500);
    rc = open_status();
    step(NULL, 0);
    if (rc < 0) { p_close(drv, dev, WCH); return -1; }              /* nothing was created */
    for (pos = 0; pos < j->size && !rc; pos += m) {
        m = j->size - pos > 254 ? 254 : j->size - pos;              /* 1 block */
        if (stop) { rc = fail("Aborted"); break; }
        step("sending data", -45);
        if (send_data(WCH, j->data + pos, (int)m) < 0) { rc = -1; break; }
        if (pos / 254 % 64 == 0) { step("waiting for the drive status while writing", -45); Sleep(200); rc = open_status(); }     /* e.g. DISK FULL */
        step(NULL, 0);
        if (!no_progress && GetTickCount() - last > 300) {
            long k = pos + m; last = GetTickCount();
            printf("\r  %-16s  %3ld%%  %ld/%ld bytes, %.1f KB/s ", j->name, k * 100 / j->size, k, j->size, k / 1.024 / (last - t1 ? last - t1 : 1)); fflush(stdout);
        }
    }
    if (!no_progress) printf("\r%74s\r", "");
    { char why[400]; strcpy(why, err);
      step("closing the file on the drive", -90);
      p_close(drv, dev, WCH); note("CLOSE", WCH, "", 0);
      step("waiting for the drive status after closing the file", -90);
      settle();
      if (!rc && (rc = ok_status()) == GARBLED) rc = drain();
      else if (rc < 0) { drain(); strcpy(err, why); }
      step(NULL, 0);
      if (rc < 0) {                                                  /* remove the incomplete file */
          strcpy(why, err);
          if (scratch(pet)) fail("%s\nThe incomplete file could not be removed; please delete it: %s", why, j->name);
          else fail("%s (the incomplete file was removed)", why);
          return -2;
      } }
    return 0;
}

/* ---- Fast writing. All functions need the active fast loader (variant that can write). ---- */
static u8 bam[32][BLOCK], bam_old[32][BLOCK]; static int bam_t[32], bam_s[32], bam_n;

static void bam_load(void)
{
    int k, ok; const u8 *b = bam[0];
    if (part.type == 1) { bam_n = (int)(part.size / 128 / 8) + 1; for (k = 0; k < bam_n; k++) { bam_t[k] = 1; bam_s[k] = 2 + k; } }
    else if (part.type == 4) { bam_n = 2; bam_t[0] = bam_t[1] = 40; bam_s[0] = 1; bam_s[1] = 2; }
    else { bam_n = part.type == 3 ? 2 : 1; bam_t[0] = 18; bam_s[0] = 0; bam_t[1] = 53; bam_s[1] = 0; }
    ah_n = 0;
    for (k = 0; k < bam_n; k++) if (get_block(bam_t[k], bam_s[k], 1, bam[k]) < 0) quit("%s", err);
    memcpy(bam_old, bam, sizeof bam);
    ok = part.type == 1 ? b[2] == 'H' && b[3] == 0xB7 && b[8] == part.size / 128
       : part.type == 4 ? b[2] == 'D' && b[3] == 0xBB && bam[1][2] == 'D' && bam[1][3] == 0xBB
       : b[2] == 'A' && (part.type == 2 || b[3] & 0x80);
    if (!ok) { ntrace = 0; quit("This partition has an unusual format, please write without --fast. Nothing was changed."); }
}

/* Is block t,s free? With use = 1, it is marked as used (in memory only). */
static int bam_free(int t, int s, int use)
{
    u8 *m, *c = NULL, bit = (u8)(1 << s % 8);
    if (part.type == 1) { m = bam[t / 8] + t % 8 * 32 + s / 8; bit = (u8)(0x80 >> s % 8); }
    else if (part.type == 4) { c = bam[t > 40] + 16 + (t - 1) % 40 * 6; m = c + 1 + s / 8; }
    else if (t <= 35) { c = bam[0] + t * 4; m = c + 1 + s / 8; }
    else { c = bam[0] + 0xDD + t - 36; m = bam[1] + (t - 36) * 3 + s / 8; }
    if (!(*m & bit) || (c && !*c)) return 0;
    if (use) { *m &= (u8)~bit; if (c) --*c; }
    return 1;
}

static int dir_track(int t) { return part.type == 4 ? t == 40 : part.type != 1 && (t == 18 || t == 53); }

/* Find the next free block behind *t,*s and mark it as used; dir = for the directory */
static int bam_alloc(int *t, int *s, int dir)
{
    int a = *t, b = *s;
    for (;;) {
        if (++b >= sectors(a)) { b = 0; if (!sectors(++a)) return fail("No free blocks"); }
        if (part.type == 1 && a == 1 && b < (dir ? 36 : 64)) continue;      /* like the DOS */
        if (part.type != 1 && (dir ? a != *t : dir_track(a))) { if (dir) return fail("The directory is full"); continue; }
        if (bam_free(a, b, 1)) { *t = a; *s = b; return 0; }
    }
}

static int put_blocks(int t, int s, const u8 *d, int n)
{
    int r, e = 1;
    ah_n = 0;
    for (r = 0; r < RETRIES && e > 0; r++) { e = turbo_packet(1, t, s, d, n); if (e == 1) e = 0; if (e == 8) break; }
    if (e == 8) return fail("The drive is write protected");
    return e ? fail("Writing track %d, sector %d: drive error $%02X", t, s, e) : 0;
}

static int same_blocks(int t, int s, const u8 *d, int n)        /* read back and compare */
{
    u8 b[4 * BLOCK]; int r, e = 1;
    for (r = 0; r < RETRIES && e; r++) e = turbo_read(t, s, b, n);
    if (e) return fail("Reading track %d, sector %d: drive error $%02X", t, s, e);
    return memcmp(b, d, n * BLOCK) ? fail("Track %d, sector %d was not written correctly", t, s) : 0;
}

/* The same for the data of files, but the drive only sends a checksum for each block. If that does
 * not match, the blocks are read and compared normally, which decides. */
static long crc_bad;
static int check_sums(int t, int s, const u8 *d, int n)
{
    u8 q[4], st, c[8]; int r, k, bad = 1;
    q[0] = 4; q[1] = (u8)t; q[2] = (u8)s; q[3] = (u8)n;
    for (r = 0; r < 2 && bad; r++) {
        turbo_put(q, 4); turbo_get(&st, 1);
        if (st > 1) continue;
        turbo_get(c, 2 * n);
        for (bad = k = 0; k < n; k++) if (crc16(d + k * BLOCK, BLOCK) != ((unsigned)c[2 * k + 1] << 8 | c[2 * k])) bad = 1;
    }
    if (!bad) return 0;
    if (same_blocks(t, s, d, n) < 0) return -1;
    crc_bad++;
    return 0;
}

static int run(const int *bt, const int *bs, long i, long cnt)   /* number of consecutive blocks from i */
{ int m; for (m = 1; m < 4 && i + m < cnt && bt[i + m] == bt[i] && bs[i + m] == bs[i] + m; m++) ; return m; }

static void percent(const char *name, const char *what, long done, long all, DWORD *last)
{
    if (no_progress || GetTickCount() - *last <= 300) return;
    *last = GetTickCount(); printf("\r  %-16s  %s %3ld%% ", name, what, done * 100 / all); fflush(stdout);
}

/* Check a file written by fast_file() in a new session */
static int fast_verify(const Job *j, const Entry *e)
{
    long i, cnt = (j->size + 253) / 254; int m; DWORD last = GetTickCount();
    if (e->t != j->bt[0] || e->s != j->bs[0] || e->blocks != (cnt & 0xFFFF)) return fail("wrong directory entry");
    for (i = 0; i < cnt; i += m) {
        if (stop) return fail("Aborted");
        m = run(j->bt, j->bs, i, cnt);
        if (check_sums(j->bt[i], j->bs[i], j->img + i * BLOCK, m) < 0) return -1;
        percent(j->name, "verifying", i + m, cnt, &last);
    }
    return 0;
}

/* BAM and directory blocks: write and compare, up to 3 times */
static int put_sure(int t, int s, const u8 *d)
{
    int r;
    for (r = 0; r < 3; r++) if (put_blocks(t, s, d, 1) == 0 && same_blocks(t, s, d, 1) == 0) return 0;
    return -1;
}

/* Returns 0, -1 = nothing was changed, or -2 = blocks may be marked as used without a file */
static int fast_file(Job *j, const char *pet)
{
    long cnt = (j->size + 253) / 254, i, m, k; int t = 1, s = -1, *bt = malloc(cnt * sizeof(int)), *bs = malloc(cnt * sizeof(int)), pass, rc = -1;
    int et, es, ei = -1, nt = 0, ns = 0, x; u8 *d = calloc(cnt, BLOCK), e[BLOCK], olde[BLOCK], ne[BLOCK]; long guard = 0; DWORD last = GetTickCount();
    if (!bt || !bs || !d) quit("Out of memory");
    memcpy(bam_old, bam, sizeof bam);
    /* find a free directory entry, or prepare another directory block */
    if (part.type == 2 || part.type == 3) { et = 18; es = 1; }
    else { if (get_block(dir_t, dir_s, 1, e) < 0) goto out; et = e[0]; es = e[1]; }
    for (;;) {
        if (++guard > part_blocks) { fail("The directory is damaged"); goto out; }
        if (get_block(et, es, 1, e) < 0) goto out;
        for (x = 0; x < 8 && ei < 0; x++) if (!e[x * 32 + 2]) ei = x;
        if (ei >= 0 || !e[0]) break;
        et = e[0]; es = e[1];
    }
    if (ei < 0) {
        nt = part.type == 1 ? 1 : et; ns = part.type == 1 ? 35 : 0;
        if (bam_alloc(&nt, &ns, 1) < 0) goto out;
        memset(ne, 0, BLOCK); ne[1] = 0xFF;
    }
    for (i = 0; i < cnt; i++) { if (bam_alloc(&t, &s, 0) < 0) goto out; bt[i] = t; bs[i] = s; }
    for (i = 0; i < cnt; i++) {
        long l = j->size - i * 254; if (l > 254) l = 254;
        d[i * BLOCK] = (u8)(i + 1 < cnt ? bt[i + 1] : 0); d[i * BLOCK + 1] = (u8)(i + 1 < cnt ? bs[i + 1] : l + 1);
        memcpy(d + i * BLOCK + 2, j->data + i * 254, l);
    }
    for (pass = 0; pass < 2; pass++) for (i = 0; i < cnt; i += m) {         /* write, then compare */
        m = run(bt, bs, i, cnt);
        if (stop) { fail("Aborted"); goto out; }
        if ((pass ? check_sums(bt[i], bs[i], d + i * BLOCK, (int)m) : put_blocks(bt[i], bs[i], d + i * BLOCK, (int)m)) < 0) goto out;
        percent(j->name, pass ? "checking" : "writing ", i + m, cnt, &last);
    }
    /* From here on, the disk structure changes: first the BAM, then the directory */
    rc = -2;
    for (k = 0; k < bam_n; k++) if (memcmp(bam[k], bam_old[k], BLOCK))
        if (put_sure(bam_t[k], bam_s[k], bam[k]) < 0) goto undo;
    memcpy(olde, e, BLOCK);
    {
        u8 *b = nt ? ne : e, *p = b + (nt ? 0 : ei) * 32, link[2]; memcpy(link, b, 2);
        memset(p, 0, 32); memcpy(b, link, 2);
        p[2] = (u8)(0x80 | j->type); p[3] = (u8)bt[0]; p[4] = (u8)bs[0]; memset(p + 5, 0xA0, 16); memcpy(p + 5, pet, strlen(pet));
        p[30] = (u8)cnt; p[31] = (u8)(cnt >> 8);
        if (nt) {
            if (put_sure(nt, ns, ne) < 0) goto undo;
            e[0] = (u8)nt; e[1] = (u8)ns;
        }
        if (put_sure(et, es, e) < 0) {
            char keep[sizeof err]; strcpy(keep, err);
            if (put_sure(et, es, olde) < 0) { strcpy(err, keep); goto out; }
            strcpy(err, keep);
        }
        else rc = 0;
    }
undo:
    if (rc) {               /* put the old BAM back */
        char keep[sizeof err]; int bad = 0; strcpy(keep, err);
        for (k = 0; k < bam_n; k++) if (memcmp(bam[k], bam_old[k], BLOCK) && put_sure(bam_t[k], bam_s[k], bam_old[k]) < 0) bad = 1;
        strcpy(err, keep);
        if (!bad) rc = -1;
    }
out:
    if (rc) { free(bt); free(bs); free(d); } else { j->bt = bt; j->bs = bs; j->img = d; }
    if (!no_progress) printf("\r%60s\r", "");
    if (rc == -1) memcpy(bam, bam_old, sizeof bam);
    return rc;
}

/* Read files back; names in tmp or, if NULL, the final names. Returns the number of bad files. */
static int verify(int nr, const char *dir, const Job *j, int n, char (*tmp)[17], char *bad)
{
    int i, wrong = 0; Entry *e; u8 *d; long len = 0; char pet[17];
    look(nr, dir);
    for (i = 0; i < n; i++) {
        if (bad[i]) continue;
        if (tmp) strcpy(pet, tmp[i]); else petscii(j[i].name, strlen(j[i].name), pet);
        e = find_entry(pet); d = NULL;
        if (!e) fail("not found in the directory");
        else if (!(e->type & 0x80) || (e->type & 15) != j[i].type) fail("wrong file type");
        else if (j[i].img) { if (fast_verify(&j[i], e) == 0) d = malloc(1); }
        else if ((d = load_file(e, j[i].name, &len)) && (len != j[i].size || memcmp(d, j[i].data, len))) { fail("the contents are different"); free(d); d = NULL; }
        if (!no_progress) printf("\r%60s\r", "");
        if (d) { free(d); printf("  %-16s  verify OK\n", j[i].name); }
        else { printf("  %-16s  VERIFY ERROR: %s\n", j[i].name, stop ? "aborted" : err); bad[i] = 1; wrong++; }
    }
    leave();
    return wrong;
}

/* Take file names apart: type from the extension, name from the rest */
static void add_job(Job *j, const char *path, const char *name)
{
    const char *b = path, *p, *ext; char pet[17]; FILE *f; size_t l; int k;
    for (p = path; *p; p++) if (*p == '/' || *p == '\\' || *p == ':') b = p + 1;
    ext = strrchr(b, '.'); l = strlen(b); j->type = 2;
    if (ext) for (k = 1; k <= 3; k++) if (!_stricmp(ext + 1, type_name(k))) { j->type = k; l = ext - b; }
    if (name) { b = name; l = strlen(name); }
    if (!petscii(b, l, pet)) die("\"%.*s\" cannot be used as a file name: 1 to 16 characters, without \" , : = * ? $ @ / \\ ^\n"
                                 "Use --name=NAME to select another name.", (int)l, b);
    for (k = 0; pet[k]; k++) j->name[k] = (char)ascii((u8)pet[k]);
    j->name[k] = 0;
    j->path = strdup(path);
    if (!(f = fopen(path, "rb"))) die("Cannot open %s", path);
    fseek(f, 0, SEEK_END); j->size = ftell(f); rewind(f);
    if (j->size < 1 || j->size > 16700000) die("%s is empty or too large", path);
    if (!(j->data = malloc(j->size)) || fread(j->data, 1, j->size, f) != (size_t)j->size) die("Cannot read %s", path);
    fclose(f);
}

static int expand(Job *j, int n, const char *arg, const char *name)
{
#ifdef _WIN32
    if (strpbrk(arg, "*?")) {
        WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(arg, &fd); char path[MAX_PATH]; int n0 = n, l = 0, i;
        for (i = 0; arg[i]; i++) if (arg[i] == '/' || arg[i] == '\\' || arg[i] == ':') l = i + 1;
        if (h != INVALID_HANDLE_VALUE) {
            do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                if (n == MAXFILES) die("Too many files");
                snprintf(path, sizeof path, "%.*s%s", l, arg, fd.cFileName); add_job(&j[n++], path, name);
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
        if (n == n0) die("No file matches %s", arg);
        return n;
    }
#endif
    if (n == MAXFILES) die("Too many files");
    add_job(&j[n], arg, name);
    return n + 1;
}

static int do_put(int nr, const char *dir, Job *j, int n, int replace, int fast)
{
    char (*tmp)[17] = calloc(n, 17), *bad = calloc(n, 1), pet[17], old[17], c[520]; long need = 0; int i, k, rc = 0, olds = 0, full = 0; Entry *e;
    if (!tmp || !bad) die("Out of memory");
    for (i = 0; i < n; i++) for (k = 0; k < i; k++) if (!strcmp(j[i].name, j[k].name)) die("The name %s occurs twice", j[i].name);
    hd_write = with_crc = fast; look(nr, dir); nr = part.nr;
    for (i = 0; i < n; i++) {
        petscii(j[i].name, strlen(j[i].name), pet); need += (j[i].size + 253) / 254;
        if ((e = find_entry(pet))) {
            ntrace = 0;
            if (!replace) quit("%s already exists. Nothing was changed. Use --replace to replace it.", j[i].name);
            if ((e->type & 0x40) || (e->type & 15) < 1 || (e->type & 15) > 3) quit("%s is locked or not a normal file. Nothing was changed.", j[i].name);
            j[i].old = 1; olds++;
        }
        strcpy(tmp[i], pet);
        if (j[i].old) for (k = i; ; k++) { sprintf(tmp[i], "CMDWRITE.%d", k); if (!find_entry(tmp[i])) break; }
    }
    /* DOS needs further blocks for the directory; native partitions count reserved blocks as free */
    if (need + 1 + (nent + n) / 8 > nfree) { ntrace = 0; quit("Not enough space: %ld blocks needed, %ld blocks free. Nothing was changed.", need, nfree); }
    if (!fast || olds) leave();
    printf("Partition %d, %ld blocks free:\n", nr, nfree);
    for (i = 0; i < n; i++) printf("  %-16s  %s  %5ld blocks%s\n", j[i].name, type_name(j[i].type), (j[i].size + 253) / 254, j[i].old ? "  REPLACES the existing file" : "");
    if (olds && !confirm("The existing files will be deleted after the new ones have been verified.")) { printf("Aborted, nothing changed.\n"); return 1; }
    if (fast) {
        int broken = 0; if (olds) look(nr, dir);
        bam_load();
        for (i = 0; i < n; i++) {
            DWORD t1 = GetTickCount(); int r;
            if (stop || broken) { bad[i] = 1; rc = 1; continue; }
            if ((r = fast_file(&j[i], tmp[i])) < 0) {
                printf("  %-16s  NOT WRITTEN: %s\n", j[i].name, err); bad[i] = 1; rc = 1;
                if (r == -2) { broken = 1; printf("    Please validate the partition (command V%d).\n", nr); }
                continue;
            }
            t1 = GetTickCount() - t1;
            printf("  %-16s  written, %.1f KB/s\n", j[i].name, j[i].size / 1.024 / (t1 ? t1 : 1)); fflush(stdout);
        }
        leave();
    }
    else for (i = 0; i < n; i++) {
        DWORD t1 = GetTickCount();
        if (stop || full) { bad[i] = 1; rc = 1; continue; }
        if (put_file(&j[i], tmp[i]) < 0) { printf("  %-16s  NOT WRITTEN: %s\n", j[i].name, err); bad[i] = 1; rc = 1; full = !strncmp(err, "Drive reports: 72", 17); continue; }
        t1 = GetTickCount() - t1;
        printf("  %-16s  written, %.1f KB/s\n", j[i].name, j[i].size / 1.024 / (t1 ? t1 : 1)); fflush(stdout);
    }
    k = stop; stop = 0;
    for (i = 0; i < n && bad[i]; i++) ;
    if (i < n) rc |= verify(nr, dir, j, n, tmp, bad) > 0;
    if (crc_bad) printf("Note: %ld times, the checksum of the drive was wrong although the data was correct.\n", crc_bad);
    for (i = 0; i < n; i++) if (j[i].old && bad[i]) printf("  %-16s  the old file was kept\n", j[i].name);
    for (i = 0; i < n; i++) if (j[i].old && !bad[i]) {
        petscii(j[i].name, strlen(j[i].name), old);
        if (scratch(old)) { printf("  %-16s  The old file could not be deleted: %s\n    The new file is there as %s.\n", j[i].name, err, tmp[i]); rc = 1; continue; }
        c[0] = 'R'; dos_name(c + 1, old); strcat(c, "="); dos_name(c + strlen(c), tmp[i]);
        step("renaming the file", -90);
        if (send_data(15, c, (int)strlen(c)) < 0) die("%s", err);
        settle();
        { int r = ok_status(); if (r == GARBLED) r = drain();
          step(NULL, 0);
          if (r < 0) { printf("  %-16s  Renaming failed: %s\n    The new file is there as %s.\n", j[i].name, err, tmp[i]); rc = 1; continue; } }
        printf("  %-16s  replaced\n", j[i].name);
    }
    if (k) { printf("Aborted.\n"); rc = 3; }
    return rc;
}

static int do_delete(int nr, char *arg)
{
    char *rest, nm[17], raw[17]; u8 head[BLOCK]; int i, n = 0, rc = 0; char *sel;
    open_part(nr); ent = follow_path(arg, &rest, &nent, head, dos_dir); leave();
    if (!*rest) die("Please name the files to delete");
    sel = calloc(nent + 1, 1);
    for (i = 0; i < nent; i++) {
        name_text(ent[i].name, nm);
        if (!match(rest, nm)) continue;
        if ((ent[i].type & 15) < 1 || (ent[i].type & 15) > 4) { printf("  %-16s  type %s, skipped\n", nm, type_name(ent[i].type)); rc = 1; continue; }
        if (!(ent[i].type & 0x80)) {            /* SCRATCH could free blocks of other files */
            printf("  %-16s  was not closed properly, skipped. Please validate the partition (command V%d).\n", nm, part.nr); rc = 1; continue; }
        if ((ent[i].type & 0x40) || !raw_name(&ent[i], raw)) { printf("  %-16s  is locked or has a special name, skipped\n", nm); rc = 1; continue; }
        if (!n) printf("These files in partition %d will be DELETED:\n", part.nr);
        printf("  %-16s  %s  %5d blocks\n", nm, type_name(ent[i].type), ent[i].blocks); sel[i] = 1; n++;
    }
    if (!n) { printf("No file to delete matches \"%s\".\n", rest); return 1; }
    if (!confirm("This cannot be undone.")) { printf("Aborted, nothing changed.\n"); return 1; }
    for (i = 0; i < nent && !stop; i++) if (sel[i]) {
        name_text(ent[i].name, nm); raw_name(&ent[i], raw);
        if (scratch(raw)) { printf("  %-16s  NOT DELETED: %s\n", nm, err); rc = 1; }
        else printf("  %-16s  deleted\n", nm);
    }
    if (stop) { printf("Aborted.\n"); rc = 3; }
    return rc;
}

static int do_mkdir(int nr, char *arg)
{
    char *rest, pet[17], c[260] = "MD"; u8 head[BLOCK]; size_t l = strlen(arg); int rc;
    while (l && arg[l - 1] == '/') arg[--l] = 0;
    open_part(nr);
    if (part.type != 1) { ntrace = 0; quit("Only Native partitions can contain subdirectories"); }
    ent = follow_path(arg, &rest, &nent, head, dos_dir); leave();
    ntrace = 0;
    if (!petscii(rest, strlen(rest), pet)) die("\"%s\" cannot be used as a name", rest);
    if (find_entry(pet)) die("%s already exists", rest);
    if (!*dos_dir) strcpy(dos_dir, "//");
    dos_name(c + 2, pet);
    step("sending a command to the drive", -90);
    if (send_data(15, c, (int)strlen(c)) < 0) die("%s", err);
    settle();
    rc = ok_status(); if (rc == GARBLED) rc = drain();
    step(NULL, 0);
    if (rc < 0) die("%s", err);
    printf("Subdirectory %s created in partition %d.\n", rest, part.nr);
    return 0;
}

static void wusage(FILE *f)
{
    fputs(
"Usage: " PROG " [OPTION]... FILE... DEVICE [/DIR/]\n"
"       " PROG " [OPTION]... --delete DEVICE NAME\n"
"       " PROG " [OPTION]... --mkdir DEVICE /DIR/\n"
"Copy files from the PC to a " DRIVE ", or delete files there\n"
"\n"
"The extension .prg, .seq or .usr selects the file type and is not part of the name on the\n"
"drive; other files are written as PRG. FILE may contain * and ?. Every file is verified.\n"
"Existing files are not overwritten without --replace. /DIR/ selects a subdirectory of a Native\n"
"partition. This is much slower than fdcopy and hdcopy, which write complete images.\n"
"\n"
"Options:\n"
"  -h, --help                display this help and exit\n"
"  -V, --version             display version information and exit\n"
"  -@, --adapter=plugin:bus  tell OpenCBM which backend plugin and bus to use\n"
"  -n, --no-progress         do not display progress information\n"
"  -p, --partition=N         partition; without this option, the current one is used\n"
"  -N, --name=NAME           name on the drive (for a single file)\n"
"  -R, --replace             replace existing files; asks before\n"
"  -F, --fast                write with the fast loader instead of the DOS (experimental)\n"
"  -D, --delete              delete files; NAME may contain * and ?; asks before\n"
"  -M, --mkdir               create a subdirectory in a Native partition\n"
"  -t, --transfer=TRANSFER   auto or serial2 (fast loader for reading, default), original\n"
"  -r, --retry-count=COUNT   set retry count for reading (default 3)\n"
"  -L, --library=PATH        use this opencbm.dll\n"
"\n"
"Examples:\n"
"  " PROG " -p 1 pacman.prg " EX_DEV "            copy a file to partition 1\n"
"  " PROG " -p 1 *.prg " EX_DEV " /ACTION/        copy several files to a subdirectory\n"
"  " PROG " -p 1 --replace pacman.prg " EX_DEV "  replace a file\n"
"  " PROG " -p 1 --delete " EX_DEV " \"PAC*\"       delete files\n", f);
}

int main(int argc, char **argv)
{
    static const struct option lo[] = {
        {"help", 0, 0, 'h'}, {"version", 0, 0, 'V'}, {"adapter", 1, 0, '@'}, {"no-progress", 0, 0, 'n'}, {"partition", 1, 0, 'p'},
        {"name", 1, 0, 'N'}, {"replace", 0, 0, 'R'}, {"fast", 0, 0, 'F'}, {"delete", 0, 0, 'D'}, {"mkdir", 0, 0, 'M'},
        {"transfer", 1, 0, 't'}, {"retry-count", 1, 0, 'r'}, {"library", 1, 0, 'L'}, {0, 0, 0, 0} };
    const char *dll = NULL, *name = NULL, *dir = ""; static Job jobs[MAXFILES]; static char arg[256];
    size_t l; int o, nr = 0, n, i, mode = 0, replace = 0, fast = 0, nj = 0, old, rc, d;
    if (argc < 2) { wusage(stdout); printf("\nThis is a command line tool. Press Enter to exit ..."); fflush(stdout); getchar(); return 2; }
    while ((o = getopt_long(argc, argv, "hV@:np:N:RFDMt:r:L:", lo, NULL)) != -1) switch (o) {
        case 'h': wusage(stdout); return 0;
        case 'V': printf(PROG " " RVERSION "\n"); return 0;
        case '@': adapter = optarg; break;
        case 'n': no_progress = 1; break;
        case 'p': nr = (int)number(optarg, 1, 254, "--partition"); break;
        case 'N': name = optarg; break;
        case 'R': replace = 1; break;
        case 'F': fast = 1; break;
        case 'D': case 'M': if (mode && mode != o) die("Only one of --delete and --mkdir can be used"); mode = o; break;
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
    argv += optind; n = argc - optind;
    if (mode) {
        if (replace || name || fast) die("--replace, --name and --fast are for copying files only");
        if (n != 2 || !is_device(argv[0])) die("--delete and --mkdir need a device number and a name");
        if (strlen(argv[1]) >= sizeof arg) die("The name is too long");
        strcpy(arg, argv[1]); d = 0;
    } else {
        d = n - 1;                              /* FILE... DEVICE [/DIR/] */
        if (n >= 3 && !is_device(argv[d])) dir = argv[d--];
        if (d < 1 || !is_device(argv[d])) die("Files, a device number and optionally a subdirectory are needed, in this order");
        if (*dir && (*dir != '/' || dir[strlen(dir) - 1] != '/')) die("The subdirectory must begin and end with a slash: /DIR/");
        if (strlen(dir) >= sizeof arg) die("The path is too long");
        for (i = 0; i < d; i++) nj = expand(jobs, nj, argv[i], name);
        if (name && nj != 1) die("--name is for a single file only");
    }
    if (fast && !turbo) die("--fast needs the fast loader, not --transfer=original");
    dev = (u8)number(argv[d], 4, 30, "Device number");
    printf(PROG " " RVERSION "\n"); fflush(stdout);
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    drive_open(dll);
    {   /* remember the current partition; a true 1581 disk has none */
        Part p[32]; int f81 = 0, cnt;
        if (!HD) disk(&f81, p, &cnt, 0);
        old = f81 ? 0 : current_part();
    }
    rc = mode == 'D' ? do_delete(nr, arg) : mode == 'M' ? do_mkdir(nr, arg) : do_put(nr, dir, jobs, nj, replace, fast);
    restore(old);
    finish(rc);
    return rc;
}
