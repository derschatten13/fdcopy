/*
 * fdcopy - copy D1M/D2M/D4M/D81 disk images to a CMD FD-2000/FD-4000 and vice versa,
 * using OpenCBM and a ZoomFloppy (xum1541).
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -static -s -o fdcopy.exe fdcopy.c
 * The drive code is in turbo.s (fast loader) and check.s (fast verify); turbo_inc.h is
 * generated from these files by mkturbo.py.
 *
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation;
 * either version 2 of the License, or (at your option) any later version.
 */
#include <windows.h>
#include <ctype.h>
#include <getopt.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VERSION "2.23"
/* HD: the drive is a CMD HD. fdcopy and fdformat only accept an FD, hdcopy only an HD; with ANYDRIVE
 * defined (cmdread, cmdwrite), check_drive() detects the drive. */
#if defined ANYDRIVE
static int is_hd;
#define HD is_hd
#define WITH_HD
#define DRIVE_NAME "CMD FD-2000/FD-4000 or CMD HD"
#elif defined HDCOPY
#define HD 1
#define WITH_HD
#define DRIVE_NAME "CMD HD"
#else
#define HD 0
#define DRIVE_NAME "CMD FD-2000/FD-4000"
#endif
#define DRIVE_ID (HD ? "CMD HD" : "CMD FD")
#define BLOCK   256
#ifdef _WIN32
#define SEP "\\"
#else
#define SEP "/"
#endif
#define CHANNEL 2          /* secondary address of the direct access channel */
static int retries = 3, no_progress; static char *adapter;
#define RETRIES retries
#define D81SIZE 819200L

typedef unsigned char u8;
/* nr 0 = whole disk in true 1581 format; start/size in 512 byte blocks */
typedef struct { int nr, type; u8 name[16]; long start, size; } Part;
typedef struct { const char *name; long size, sysoff; int kind; } Fmt;
static const Fmt FMT[] = { {"D1M", 829440, 0x0C8000, 1}, {"D2M", 1658880, 0x190000, 2},
                           {"D4M", 3317760, 0x320000, 4} };

/* ---- opencbm.dll ---- */
static int  (__cdecl *p_open_ex)(HANDLE *, char *);
static void (__cdecl *p_drvclose)(HANDLE);
static int  (__cdecl *p_open)(HANDLE, u8, u8, const void *, size_t);
static int  (__cdecl *p_close)(HANDLE, u8, u8);
static int  (__cdecl *p_listen)(HANDLE, u8, u8);
static int  (__cdecl *p_talk)(HANDLE, u8, u8);
static int  (__cdecl *p_unlisten)(HANDLE);
static int  (__cdecl *p_untalk)(HANDLE);
static int  (__cdecl *p_read)(HANDLE, void *, size_t);
static int  (__cdecl *p_write)(HANDLE, const void *, size_t);

static void*(__cdecl *p_plugin)(const char *);
static int  (__cdecl *p_iec_get)(HANDLE, int);
static void (__cdecl *p_iec_set)(HANDLE, int);
static void (__cdecl *p_iec_rel)(HANDLE, int);
static int  (__cdecl *p_s2r)(HANDLE, u8 *, unsigned);
static int  (__cdecl *p_s2w)(HANDLE, const u8 *, unsigned);
#include "turbo_inc.h"
#ifdef WITH_HD
#include "turbohd_inc.h"
static int hd_write;        /* 1 = load the variant of the fast loader that can write */
#ifdef CMDWRITE
#include "turbochk_inc.h"
static int with_crc;        /* 1 = load the variant that can write and calculate checksums */
#endif
#endif

static int turbo = 1;        /* fast loader, disabled by --transfer=original */
static HANDLE drv; static int drv_ok, chan_open; static u8 dev;
static volatile LONG stop;
static char err[400];

static char trace[16][100]; static unsigned ntrace;
static void note(const char *dir, int sec, const void *d, int n)
{
    char *o = trace[ntrace++ % 16]; const u8 *b = d; int i, k;
    k = sprintf(o, "%s %2d [%3d] ", dir, sec, n);
    for (i = 0; i < n && i < 40 && k < 92; i++)
        k += b[i] >= 32 && b[i] < 127 && b[i] != '<' ? sprintf(o + k, "%c", b[i]) : sprintf(o + k, "<%02X>", b[i]);
}
static void show_trace(void)
{
    unsigned i = ntrace > 16 ? ntrace - 16 : 0;
    fprintf(stderr, "\nLast steps (please include in a bug report):\n");
    for (; i < ntrace; i++) fprintf(stderr, "  %s\n", trace[i % 16]);
}

/* The cursor would jump around in the progress lines: it is hidden from drive_open() until the program
 * ends (every way out calls cursor(1)) and only shown while the user is asked, see read_line() */
static int cursor_hidden;
static void cursor(int show)
{
    CONSOLE_CURSOR_INFO ci; HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (show == !cursor_hidden || !GetConsoleCursorInfo(h, &ci)) return;    /* fails if redirected */
    ci.bVisible = show; SetConsoleCursorInfo(h, &ci); cursor_hidden = !show;
}

static char *read_line(char *line, int size)
{ char *r; cursor(1); r = fgets(line, size, stdin); cursor(0); return r; }

/* The first Ctrl+C ends gracefully, the second one immediately (if the drive hangs) */
static BOOL WINAPI on_ctrl(DWORD t) { (void)t; if (stop) { cursor(1); ExitProcess(3); } stop = 1; return TRUE; }

static volatile LONG guard_rc = -1;
static DWORD WINAPI guard(LPVOID x)
{
    (void)x; Sleep(20000);
    printf("\nThe drive does not respond during cleanup. The result above is still valid.\n"
           "Please remove the disk and power-cycle the drive.\n");
    fflush(stdout); cursor(1); ExitProcess((UINT)guard_rc); return 0;
}

static int fail(const char *f, ...)
{ va_list a; va_start(a, f); vsnprintf(err, sizeof err, f, a); va_end(a); return -1; }

static void close_channel(void)
{ if (chan_open) { p_close(drv, dev, CHANNEL); chan_open = 0; } }

static int turbo_on; static void drive_verify(int on);
static void finish(int rc)
{ cursor(1); if (drv_ok) { close_channel(); if (!turbo_on) drive_verify(1); p_drvclose(drv); drv_ok = 0; } fflush(stdout); exit(rc); }

static void clock_stop(void); static volatile DWORD step_end;
static void die(const char *f, ...)
{ va_list a; clock_stop(); fflush(stdout); fprintf(stderr, "\nERROR: ");
  va_start(a, f); vfprintf(stderr, f, a); va_end(a); fprintf(stderr, "\n");
  if (ntrace && (!stop || step_end)) show_trace();
  finish(2); }

#define MUST(x) do { if ((x) < 0) die("%s", err); } while (0)

/* Never continue with anything but a CMD FD: the format command would erase the current partition
 * of a CMD HD or RAMLink. */
static void mem_read(int adr, u8 *d, int n); static int drain(void);
static void check_drive(void)
{
    u8 id[7] = { 0 }; int i;
    MUST(drain());
    mem_read(0xFEA0, id, 6);
    MUST(drain());
#ifdef ANYDRIVE
    is_hd = !memcmp(id, "CMD HD", 6);
#endif
    if (!memcmp(id, DRIVE_ID, 6)) return;
    for (i = 0; i < 6; i++) if (id[i] < 32 || id[i] > 126) id[i] = '.';
    ntrace = 0;
    die("Device %d is not a " DRIVE_NAME " (it reports \"%s\"). Nothing was changed.", dev, id);
}

static void drive_open(const char *dll)
{
    char path[MAX_PATH], dir[MAX_PATH], *s; HMODULE m; DWORD n;
    cursor(0);
    if (dll) { n = GetFullPathNameA(dll, sizeof path, path, NULL);
               if (!n || n >= sizeof path) die("Invalid DLL path"); }
    else { const char *pf = getenv("ProgramFiles");
           snprintf(path, sizeof path, "%s\\opencbm\\opencbm.dll", pf ? pf : "C:\\Program Files"); }
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
        die("Not found: %s\nIs OpenCBM installed? Otherwise give its path with --library.", path);
    strcpy(dir, path); s = strrchr(dir, '\\'); if (s) *s = 0;
    SetDllDirectoryA(dir);                       /* for opencbm-xum1541.dll */
    m = LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) { n = GetLastError();
        die("Cannot load opencbm.dll (Windows error %lu)%s", (unsigned long)n,
            n == ERROR_BAD_EXE_FORMAT ? "\nThe 64 bit (amd64) version of OpenCBM is required." : ""); }
#define GET(v, name) do { FARPROC fp = GetProcAddress(m, name); memcpy(&v, &fp, sizeof v); \
                          if (!fp) die("opencbm.dll: function %s is missing", name); } while (0)
    GET(p_open_ex, "cbm_driver_open_ex"); GET(p_drvclose, "cbm_driver_close");
    GET(p_open, "cbm_open");              GET(p_close, "cbm_close");
    GET(p_listen, "cbm_listen");          GET(p_talk, "cbm_talk");
    GET(p_unlisten, "cbm_unlisten");      GET(p_untalk, "cbm_untalk");
    GET(p_read, "cbm_raw_read");          GET(p_write, "cbm_raw_write");
    { FARPROC f;      /* only needed by the fast loader, may be missing */
      f = GetProcAddress(m, "cbm_get_plugin_function_address"); memcpy(&p_plugin, &f, sizeof f);
      f = GetProcAddress(m, "cbm_iec_get");     memcpy(&p_iec_get, &f, sizeof f);
      f = GetProcAddress(m, "cbm_iec_set");     memcpy(&p_iec_set, &f, sizeof f);
      f = GetProcAddress(m, "cbm_iec_release"); memcpy(&p_iec_rel, &f, sizeof f); }
    if (p_open_ex(&drv, adapter) != 0)
        die("ZoomFloppy not found. Is it plugged in and the WinUSB driver installed?");
    drv_ok = 1;
    check_drive();
}

/* ---- Drive: basic functions ---- */
static int send_data(int sec, const void *d, int n)
{
    int ok = p_listen(drv, dev, (u8)sec) == 0;
    if (ok) ok = p_write(drv, d, n) == n;
    p_unlisten(drv);
    note(ok ? "->" : "-> ERROR", sec, d, n);
    return ok ? 0 : fail("Device %d does not respond", dev);
}

static int receive(int sec, void *d, int n)
{
    int got = -1;
    if (p_talk(drv, dev, (u8)sec) == 0) got = p_read(drv, d, n);
    p_untalk(drv);
    note("<-", sec, d, got);
    return got < 0 ? fail("Device %d does not respond", dev) : got;
}

static char stat_text[84];
#define GARBLED (-2)
static int status(void)           /* DOS code, -1 or GARBLED */
{
    int n, i; char *c;
    /* The ZoomFloppy returns 0 bytes after 1 s without a reply: the drive is still busy */
    for (i = 0; (n = receive(15, stat_text, 80)) == 0 && i < 30 && !stop; i++) Sleep(200);
    if (n < 0) return -1;
    stat_text[n] = 0;
    if ((c = strchr(stat_text, '\r'))) *c = 0;
    if (stat_text[0] < '0' || stat_text[0] > '9' || stat_text[1] < '0' || stat_text[1] > '9')
        { fail("Unintelligible drive status"); return GARBLED; }
    return (stat_text[0] - '0') * 10 + stat_text[1] - '0';
}

static int ok_status(void)        /* codes below 20 are not errors */
{
    int c = status();
    if (c < 0) return c;
    if (c >= 20) { fail("Drive reports: %s", stat_text); return -c - 100; }
    return 0;
}

/* Get back to a readable status. After the reply to G-P or M-R, a drive may keep sending the
 * last byte of that reply (shifted by one bit each time, finally only zeros) instead of its
 * status. A harmless command makes it prepare a new status message: B-P if one of our direct
 * access channels is open, because I would close them, otherwise I. */
static int table_channels;
static int drain(void)
{
    char k[16]; int i, n, c = -1;
    for (i = 0; i < 12; i++) {
        if (i) Sleep(i < 4 ? 50 : 500);
        if ((c = status()) >= 0) return 0;
        if (c == GARBLED && i) {
            n = chan_open ? sprintf(k, "B-P %d 0", CHANNEL)
              : table_channels ? sprintf(k, "B-P %d 0", table_channels) : sprintf(k, "I");
            send_data(15, k, n);
        }
    }
    return c;
}

/* All commands used here can safely be repeated. */
static int command(const char *f, ...)
{
    char b[64]; int n, i, rc = -1; va_list a;
    va_start(a, f); n = vsnprintf(b, sizeof b, f, a); va_end(a);
    for (i = 0; i < 4; i++) {
        if (i && drain() < 0) return -1;
        if (send_data(15, b, n) < 0) return -1;
        if ((rc = ok_status()) != GARBLED) return rc;
    }
    return rc;
}

/* The FD reads everything back after writing. That is not necessary if we verify the disk
 * afterwards, so switch it off meanwhile. finish() restores it. */
static int verify_off;
static void drive_verify(int on)
{
    if (on == !verify_off) return;
    verify_off = !on;
    send_data(15, on ? "U0>V1" : "U0>V0", 5); drain();
}

/* G-P: 30 bytes + CR; nr 255 = current partition. Returns the disk info byte. */
static int part_info(int nr, Part *p)
{
    /* Request more than will arrive, so that the drive ends the reply itself (EOI);
       otherwise a leftover byte may corrupt the next status message. */
    u8 q[5] = { 'G', '-', 'P', 0, 13 }, r[64]; int n = 0, i;
    int len = 5;
    q[3] = (u8)nr;
    if (HD && nr == 255) { q[3] = 13; len = 4; }        /* no number = current partition */
    for (i = 0; i < 4; i++) {
        if (i && drain() < 0) return -1;
        if (send_data(15, q, len) < 0) return -1;
        n = receive(15, r, sizeof r);
        if (HD && n >= 30 && !r[0] && nr != 255) { memset(p, 0, sizeof *p); return 0; }       /* unused number */
        if (n >= 30 && (r[0] <= 7 || r[0] == 255) && (nr == 255 || r[2] == nr)) break;
    }
    if (i == 4) return fail("No valid reply to G-P (not a CMD drive?)");
    p->type = r[0]; p->nr = r[2]; memcpy(p->name, r + 3, 16);
    p->start = (long)r[19] << 16 | r[20] << 8 | r[21];
    p->size  = (long)r[27] << 16 | r[28] << 8 | r[29];
    return r[1];
}

static int current_part(void)
{ Part p; MUST(part_info(255, &p)); MUST(drain()); return p.nr; }

static int cur_sel;
static void select_part(int nr)
{
    cur_sel = nr;
    close_channel();
    if (nr) {
        MUST(command("CP%d", nr));
        if (current_part() != nr) die("Cannot select partition %d", nr);
    }
#ifdef WITH_HD
    {   /* An error message is no obstacle: a damaged or empty partition can be written, too, and
         * unreadable blocks are reported when they are read. */
        int rc = command("I");
        if (rc < 0 && rc > -120) die("%s", err);
    }
#else
    if (command("I") < 0) die("%s\nThe disk is damaged or incompletely formatted. Try --format, or use another disk.", err);
#endif
              /* read the disk again; 1581: return to the root directory */
    chan_open = 1;
    if (p_open(drv, dev, CHANNEL, "#", 1) != 0) die("Cannot open direct access channel");
    note("OPEN", CHANNEL, "#", 1);
    { int rc = ok_status(); if (rc == GARBLED) rc = drain(); MUST(rc); }
}

static void restore(int old)
{ close_channel(); if (old) MUST(command("CP%d", old)); }

static int block_io(int write, int t, int s, u8 *d)
{
    int i, rc = -1; char why[300];
    for (i = 0; i < RETRIES; i++) {
        if (i) Sleep(200);
        if (write) {
            char bp[16];           /* do not fetch the status of B-P, U2 reports errors */
            int bn = sprintf(bp, "B-P %d 0", CHANNEL);
            if ((rc = send_data(15, bp, bn)) == 0 && (rc = send_data(CHANNEL, d, BLOCK)) == 0)
                rc = command("U2 %d 0 %d %d", CHANNEL, t, s);
        } else if ((rc = command("U1 %d 0 %d %d", CHANNEL, t, s)) == 0) {
            rc = receive(CHANNEL, d, BLOCK);
            if (rc >= 0) rc = rc == BLOCK ? 0 : fail("received only %d bytes", rc);
        }
        if (rc == 0) return 0;
        if (rc == -126 || rc == -174) break;     /* write protected / not ready */
    }
    snprintf(why, sizeof why, "%s", err);
    return fail("%s track %d, sector %d: %s", write ? "Writing" : "Reading", t, s, why);
}

/* ---- Geometry ---- */
static const char *tname(int t)
{ return t == 1 ? "Native" : t == 2 ? "1541" : t == 3 ? "1571" : t == 4 ? "1581" : "?"; }

static int spt41(int t) { return t <= 17 ? 21 : t <= 24 ? 19 : t <= 30 ? 18 : 17; }

static long nblocks(const Part *p)
{ return p->type == 2 ? 683 : p->type == 3 ? 1366 : p->type == 4 ? 3200 : p->size * 2; }

static void block_ts(const Part *p, long i, int *t, int *s)
{
    if (p->type == 1)      { *t = i / 256 + 1; *s = i % 256; }
    else if (p->type == 4) { *t = i / 40 + 1;  *s = i % 40; }
    else { int side = 0, tr = 1;
        if (i >= 683) { side = 35; i -= 683; }
        while (i >= spt41(tr)) i -= spt41(tr++);
        *t = tr + side; *s = i; }
}

/* Mark the blocks allocated in the BAM and return their number; *filled = free blocks
 * containing data (e.g. deleted files). With an implausible BAM, all count as allocated. */
static long used_blocks(const Part *p, const u8 *img, u8 *use, long *filled, int mark)
{
    const u8 *d = img + p->start * 512; long n = nblocks(p), i, cnt = 0; int t, s, k, ok, fr;
    const u8 *b41 = d + 357 * 256, *b71 = d + (683 + 357) * 256, *b81 = d + (39 * 40 + 1) * 256;
    *filled = 0;
    ok = p->type == 1 ? d[512 + 2] == 'H' && d[512 + 3] == 0xB7 && d[512 + 8] == p->size / 128
       : p->type == 4 ? b81[2] == 'D' && b81[3] == 0xBB && b81[256 + 2] == 'D'
       : b41[2] == 'A' && (p->type == 2 || (b41[3] & 0x80));
    for (i = 0; i < n; i++) {
        block_ts(p, i, &t, &s);
        if (!ok) fr = 0;
        else if (p->type == 1) fr = t > 1 && (d[512 + t * 32 + s / 8] & (0x80 >> (s % 8)));
        else if (p->type == 4) fr = t != 40 && (b81[(t > 40) * 256 + 16 + (t - 1) % 40 * 6 + 1 + s / 8] >> (s % 8) & 1);
        else if (t <= 35) fr = t != 18 && (b41[4 + (t - 1) * 4 + 1 + s / 8] >> (s % 8) & 1);
        else fr = t != 53 && (b71[(t - 36) * 3 + s / 8] >> (s % 8) & 1);
        use[i] = !fr; cnt += !fr;
        if (fr) { for (k = 1; k < 256 && d[i * 256 + k] == d[i * 256 + 1]; k++) ;
                  if (k < 256) { ++*filled; if (mark) use[i] = 2; } }
    }
    return cnt;
}

static void check_parts(const Part *p, int n, long limit)
{
    int i, k;
    for (i = 0; i < n; i++) {
        long z = p[i].size;
        if (p[i].type < 1 || p[i].type > 4) die("Partition %d: unknown type %d", p[i].nr, p[i].type);
        if ((p[i].type == 2 && z != 342) || (p[i].type == 3 && z != 684) || (p[i].type == 4 && z != 1600)
            || (p[i].type == 1 && (z <= 0 || z % 128 || z > 255 * 128)))
            die("Partition %d: unexpected size %ld", p[i].nr, z);
        if ((p[i].start + z) * 512 > limit) die("Partition %d exceeds the data area", p[i].nr);
        for (k = 0; k < i; k++)
            if (p[i].start < p[k].start + p[k].size && p[k].start < p[i].start + z)
                die("Partitions %d and %d overlap", p[k].nr, p[i].nr);
    }
}

/* ---- Image ---- */
static const Part WHOLE = { 0, 4, "", 0, 1600 };

static u8 *load_image(const char *path, Part *parts, int *n, const char **name)
{
    FILE *f = fopen(path, "rb"); long len; u8 *d, *e; int i; const Fmt *m = NULL;
    if (!f) die("Cannot open %s", path);
    fseek(f, 0, SEEK_END); len = ftell(f); rewind(f);
    for (i = 0; i < 3; i++)                      /* possibly with appended error bytes */
        if (len == FMT[i].size || len == FMT[i].size + FMT[i].size / BLOCK) m = &FMT[i];
    if (!m && len != D81SIZE && len != D81SIZE + D81SIZE / BLOCK)
        die("%s: file size %ld does not match any D1M/D2M/D4M/D81 image", path, len);
    d = malloc(len);
    if (!d || fread(d, 1, len, f) != (size_t)len) die("%s: read error", path);
    fclose(f);
    *n = 0;
    if (!m) { parts[(*n)++] = WHOLE; *name = "D81"; return d; }
    if (memcmp(d + m->sysoff + 0x5F0, "CMD FD SERIES", 13))
        die("No CMD signature found in the image (not in CMD format?)");
    for (i = 1; i < 32; i++) {
        e = d + m->sysoff + 0x800 + i * 32;
        if (!e[2]) continue;
        parts[*n].nr = i; parts[*n].type = e[2]; memcpy(parts[*n].name, e + 5, 16);
        parts[*n].start = (long)e[21] << 16 | e[22] << 8 | e[23];
        parts[*n].size  = (long)e[29] << 16 | e[30] << 8 | e[31];
        (*n)++;
    }
    if (!*n) die("The image contains no partitions");
    check_parts(parts, *n, m->sysoff);
    *name = m->name;
    return d;
}

static void build_system(u8 *a, long sysoff, const Part *p, int n)
{
    static const u8 link[4][2] = { {1,1}, {1,2}, {1,3}, {0,255} };
    u8 *e; int i;
    memset(a + 0x501, 0xFF, 0xDF);
    a[0x538] = a[0x539] = a[0x570] = a[0x5A8] = 0;
    a[0x571] = (u8)(sysoff / 512 >> 8); a[0x5A9] = (u8)(sysoff / 512);
    a[0x5E2] = a[0x5E3] = 1; memcpy(a + 0x5F0, "CMD FD SERIES   ", 16);
    for (i = 0; i < 4; i++) memcpy(a + 0x800 + i * 256, link[i], 2);
    e = a + 0x800; e[2] = 255; memset(e + 5, 0xA0, 16); memcpy(e + 5, "SYSTEM", 6);
    for (i = 0; i < n; i++) {
        e = a + 0x800 + p[i].nr * 32; e[2] = (u8)p[i].type; memcpy(e + 5, p[i].name, 16);
        e[21] = p[i].start >> 16; e[22] = p[i].start >> 8; e[23] = p[i].start;
        e[29] = p[i].size >> 16;  e[30] = p[i].size >> 8;  e[31] = p[i].size;
    }
}

/* ---- Output ---- */
static void show(const Part *p, int n)
{
    int i, k;
    printf("  No  Type     Blocks  Name\n");
    for (i = 0; i < n; i++) {
        printf("  %2d  %-6s  %7ld  ", p[i].nr, tname(p[i].type), p[i].size * 2);
        if (!p[i].nr) printf("(whole 1581 disk)");
        else for (k = 0; k < 16 && p[i].name[k] != 0xA0 && p[i].name[k]; k++) {
            int c = p[i].name[k] & 0x7F; putchar(c >= 32 && c < 127 ? c : '?'); }
        putchar('\n');
    }
    fflush(stdout);
}

#define BAR 20              /* the whole line must fit in 79 columns */
static DWORD t0, tlast;
static void progress(const char *what, int nr, long i, long n)     /* i = blocks done */
{
    DWORD now = GetTickCount(); long rest; char bar[BAR + 1]; int k;
    if (no_progress) return;
    if (!i) { t0 = now; tlast = now; return; }
    if (now - tlast < 500 && i != n) return;
    tlast = now;
    rest = (long)((double)(now - t0) / i * (n - i) / 1000);
    for (k = 0; k < BAR; k++) bar[k] = k < i * BAR / n ? '#' : '.';
    bar[BAR] = 0;
    printf("\r  Partition %d %s [%s] %3ld%%  %ld/%ld  ETA %ld:%02ld ",
           nr, what, bar, i * 100 / n, i, n, rest / 60, rest % 60);
    if (i == n) printf("\r%78s\r  Partition %d %s: %ld blocks in %ld:%02ld\n", "",
                       nr, what, n, (long)(now - t0) / 60000, (long)(now - t0) / 1000 % 60);
    fflush(stdout);
}

static void info_usage(const Part *p, int n, const u8 *d)
{
    int i, k; long c, fl; u8 *use;
    for (i = 0; i < n; i++) {
        if (!(use = malloc(nblocks(&p[i])))) die("Out of memory");
        c = used_blocks(&p[i], d, use, &fl, 1);
        printf("\nPartition %d: %ld blocks allocated, %ld blocks marked free still contain data.\n", p[i].nr, c, fl);
        if (p[i].type == 1) {              /* boot sector and root directory */
            const u8 *o = d + p[i].start * 512, *e; int t = 1, s = 1, hops = 0, files = 0;
            for (k = 0; k < 256 && !o[k]; k++) ;
            printf("  Block 1/0 (boot sector): %s\n", k == 256 ? "empty" : "contains data");
            t = o[256]; s = o[257];
            while (t && t <= p[i].size / 128 && hops++ < 2000) {
                const u8 *b = o + ((t - 1) * 256L + s) * 256;
                for (e = b; e < b + 256; e += 32) if (e[2]) {
                    if (files++ < 30) { printf("  %5d  ", e[30] | e[31] << 8);
                        for (k = 5; k < 21 && e[k] != 0xA0; k++) { int x = e[k] & 0x7F; putchar(x >= 32 && x < 127 ? x : '?'); }
                        putchar('\n'); } }
                t = b[0]; s = b[1];
            }
            printf("  Entries in root directory: %d\n", files);
        }
        free(use);
    }
}

/* ---- Actions ---- */
/* Returns the format id; with soft != 0: 0 for an unformatted disk. */
static int disk(int *is1581, Part *p, int *n, int soft)
{
    Part q; int info, i, rc, tries;
    *n = 0; *is1581 = 0;
    MUST(drain());                                /* fetch the power-on message */
    /* A drive that was just powered on or got a new disk may report "not ready" for a
       while. Never take a single such reply as "not formatted": that would erase the disk. */
    for (tries = 0; ; tries++) {
        rc = command("I");
        if (rc == -1) die("%s", err);
        MUST(info = part_info(255, &q));
        MUST(drain());
        if ((info & 0xE0) == 0xE0 || tries == 5 || stop) break;
        if (!tries) { printf("Waiting for the disk ...\n"); fflush(stdout); }
        Sleep(1500);
    }
    if (stop) die("Aborted");
    if (!(info & 0x80)) die("No disk in drive");
    if ((info & 0x60) != 0x60) {
        if (!soft) die("The disk is not in CMD or 1581 format");
        return 0;
    }
    if (rc < 0 && !soft) die("%s\nThe disk is damaged. Try --format, or use another disk.", err);
    *is1581 = !!(info & 0x10);
    if (*is1581) p[(*n)++] = WHOLE;
    else for (i = 1; i < 32; i++) {
        MUST(part_info(i, &q));
        if (!q.type) continue;
        if (q.nr != i) die("Drive returned partition %d instead of %d", q.nr, i);
        p[(*n)++] = q;
    }
    MUST(drain());
    check_parts(p, *n, 0x320000);
    return info & 15;
}

static int do_drive(void)
{
    Part p[32]; int n, f81, k = disk(&f81, p, &n, 0);
    printf("Disk: %s\n", f81 ? "1581 format" : k == 1 ? "CMD 800K" : k == 2 ? "CMD 1.6M"
                             : k == 4 ? "CMD 3.2M" : "unknown format");
    show(p, n); return 0;
}

/* ---- Formatting and creating partitions ---- */
static int same_layout(const Part *a, int na, const Part *b, int nb)
{
    int i, k;
    for (i = 0; i < na; i++) {
        for (k = 0; k < nb && b[k].nr != a[i].nr; k++) ;
        if (k == nb || b[k].type != a[i].type || b[k].size != a[i].size) return 0;
    }
    return 1;
}

/* The drive does not answer while it is formatting, so there is no real progress to show. A
 * second thread displays an estimate from the usual duration or, if that is unknown, the
 * elapsed time and a moving mark. It is a thread because the DLL call may block. */
/* Seconds, measured: HD 85 (FD-2000) and 86 (FD-4000), ED 85, 1581 format 99 (FD-4000)
 * and 82 (FD-2000). There is no safe way to tell the drives apart, so use the longer time.
 * DD8 and DDN are assumed to take as long as the 1581 format. */
#define FORMAT_FAST 85
#define FORMAT_DD   99
static volatile int clock_on, clock_busy; static long clock_est; static DWORD clock_t0;
static DWORD WINAPI clock_run(LPVOID x)
{
    char bar[BAR + 1]; int k, n = 0, pos; long sec, pc;
    (void)x;
    while (clock_on) {
        sec = (long)(GetTickCount() - clock_t0) / 1000;
        if (clock_est) {
            pc = sec * 100 / clock_est; if (pc > 99) pc = 99;
            for (k = 0; k < BAR; k++) bar[k] = k < pc * BAR / 100 ? '#' : '.';
            bar[BAR] = 0;
            if (sec < clock_est) printf("\r  Formatting [%s] %ld%%  about %ld:%02ld left ", bar, pc,
                                        (clock_est - sec) / 60, (clock_est - sec) % 60);
            else printf("\r  Formatting [%s] %ld%%  finishing, %ld:%02ld so far ", bar, pc, sec / 60, sec % 60);
            fflush(stdout);
            for (k = 0; k < 5 && clock_on; k++) Sleep(50);
            continue;
        }
        pos = n++ % (2 * (BAR - 3)); if (pos > BAR - 3) pos = 2 * (BAR - 3) - pos;
        for (k = 0; k < BAR; k++) bar[k] = k >= pos && k < pos + 3 ? '#' : '.';
        bar[BAR] = 0;
        printf("\r  Drive is working [%s] %ld:%02ld ", bar, sec / 60, sec % 60); fflush(stdout);
        for (k = 0; k < 5 && clock_on; k++) Sleep(50);
    }
    printf("\r%78s\r", ""); fflush(stdout);
    clock_busy = 0;
    return 0;
}
static void clock_start(void)
{
    clock_t0 = GetTickCount();
    if (no_progress) return;
    clock_on = clock_busy = 1;
    CreateThread(NULL, 0, clock_run, NULL, 0, NULL);
}
static void clock_stop(void)
{ int k; clock_on = 0; for (k = 0; k < 100 && clock_busy; k++) Sleep(10); }

static void long_command(const u8 *cmd, int n, const char *what);
/* Format with time display; returns after the drive has reported success */
static void format_command(const u8 *cmd, int len)
{
    long sec;
    clock_est = len > 4 && (!memcmp(cmd + len - 4, ",HD", 3) || !memcmp(cmd + len - 4, ",ED", 3)) ? FORMAT_FAST
              : len > 4 && (!memcmp(cmd + len - 4, ",DD", 3) || !memcmp(cmd + len - 3, ",81", 3)) ? FORMAT_DD : 0;
    clock_start(); long_command(cmd, len, "Formatting"); clock_stop();
    sec = (long)(GetTickCount() - clock_t0) / 1000;
    printf("Formatting took %ld:%02ld.\n", sec / 60, sec % 60); fflush(stdout);
}

/* The drive may be busy for minutes: keep asking for up to 15 minutes */
static void long_command(const u8 *cmd, int n, const char *what)
{
    DWORD start = GetTickCount(); int rc;
    MUST(send_data(15, cmd, n));
    for (;;) {
        rc = ok_status();
        if (rc == GARBLED) rc = drain();        /* it answers, so it is no longer busy */
        if (rc == 0) return;
        if (rc <= -120) die("%s: %s", what, err);
        if (stop) die("%s: aborted. The disk is incompletely formatted.", what);
        if (GetTickCount() - start > 15 * 60000u) die("%s: drive no longer responds", what);
        Sleep(1000);
    }
}

static char disk_id[3] = "FD";
static int new_command(u8 *c, int nr, const u8 *name, const char *suffix)
{
    int n = 0, i;
    c[n++] = 'N'; if (nr) n += sprintf((char *)c + n, "%d", nr);
    c[n++] = ':';
    for (i = 0; i < 16 && name[i] && name[i] != 0xA0; i++)
        c[n++] = (name[i] == ' ' || (name[i] >= '0' && name[i] <= '9') ||
                  (name[i] >= 'A' && name[i] <= 'Z')) ? name[i] : '-';
    if (c[n - 1] == ':') c[n++] = 'D';
    n += sprintf((char *)c + n, ",%s%s%s", disk_id, suffix ? "," : "", suffix ? suffix : "");
    return n;
}

/* CMD memory map (manual, "Job Queue"): buffer k is at $0300 + k * $100 */
static void mem_write(int adr, const u8 *d, int n)
{
    u8 c[40] = { 'M', '-', 'W' };
    c[3] = (u8)adr; c[4] = (u8)(adr >> 8); c[5] = (u8)n; memcpy(c + 6, d, n);
    MUST(send_data(15, c, n + 6));
}

static void mem_read(int adr, u8 *d, int n)
{
    u8 c[6] = { 'M', '-', 'R' }, r[80]; int g;
    c[3] = (u8)adr; c[4] = (u8)(adr >> 8); c[5] = (u8)n;
    MUST(send_data(15, c, 6)); MUST(g = receive(15, r, sizeof r));
    if (g < n) die("Drive memory not readable");
    memcpy(d, r, n);
}

#define TCH 3                 /* channels 3-6 reserve four adjacent buffers */
static int tbuf = -1;

/* Do not close the channels one by one: that hung on a real FD-2000 and FD-4000. I releases them
 * all; its result does not matter here, a new partition may still be unformatted. */
static void table_close(void)
{
    if (tbuf >= 0) { tbuf = -1; table_channels = 0; command("I"); drain(); }
}

static void table_open(void)
{
    static const int base[] = { 20, 16, 12, 8 };
    int b, i, rc = -1, retry; char nm[8]; u8 pat[16], got[16];
    for (retry = 0; rc && retry < 2; retry++) {
        if (retry) {                  /* leftovers of earlier runs: reset the DOS */
            table_channels = 0;
            MUST(send_data(15, "UI", 2)); Sleep(2000); MUST(drain());
            if (cur_sel) MUST(command("CP%d", cur_sel));
            MUST(command("I"));
        }
        table_channels = TCH;
        for (b = 0; b < 4 && rc; b++) {
            for (i = 0, rc = 0; i < 4 && !rc; i++) {
                sprintf(nm, "#%d", base[b] + i);
                if (p_open(drv, dev, (u8)(TCH + i), nm, strlen(nm))) die("Device %d does not respond", dev);
                rc = ok_status();
                if (rc == GARBLED) rc = drain();
            }
            if (rc) for (i -= 2; i >= 0; i--) p_close(drv, dev, (u8)(TCH + i));
            else tbuf = base[b];
        }
    }
    if (rc) die("No free buffers in the drive: %s", err);
    /* Are the buffers really there? Write a pattern via the channel, read it from memory */
    for (i = 0; i < 4; i++) {
        for (b = 0; b < 16; b++) pat[b] = (u8)(0x35 + 7 * b + 31 * i);
        MUST(command("B-P %d 0", TCH + i)); MUST(send_data(TCH + i, pat, 16));
        mem_read(0x300 + (tbuf + i) * 256, got, 16);
        if (memcmp(pat, got, 16)) { table_close(); die("Unexpected buffer addresses in the drive"); }
    }
    MUST(drain());
}

/* Creating partitions is not proven on all drives: name each step and give up when one takes too
 * long, even if a DLL call blocks. */
static const char *volatile step_name; static int step_dog;
static DWORD WINAPI step_watch(LPVOID x)
{
    (void)x;
    for (;;) {
        DWORD end;
        Sleep(500);
        end = step_end;                 /* read it only once: the main thread may clear it now */
        if (end && (int)(GetTickCount() - end) > 0) {
            fflush(stdout);
            fprintf(stderr, "\nERROR: No progress while %s.\n"
                    "Please power-cycle the drive%s.\n", step_name, HD ? "" : " (remove the disk before)");
            show_trace(); fflush(stderr); cursor(1); ExitProcess(4);
        }
    }
    return 0;
}
static void step(const char *name, int seconds)     /* NULL = finished */
{
    step_end = 0;
    if (!name) return;
    if (!step_dog) { step_dog = 1; CreateThread(NULL, 0, step_watch, NULL, 0, NULL); }
    step_name = name; if (seconds > 0) { printf("  %s ...\n", name); fflush(stdout); }
    if (seconds < 0) seconds = -seconds;        /* negative: do not print the step */
    step_end = (GetTickCount() + seconds * 1000u) | 1;
}

static void upload(int adr, const u8 *code, int len);
/* Read ($FC) or write ($FE) 1 KB of the system area, which is on the physical track 80, after the
 * data of all partitions. rel = offset in 512 byte blocks. The jobs $EC/$EE are no alternative: they
 * only accept blocks of the data area, and with others they continue with random parameters. */
static void sys_job(int write, int rel, u8 *d)
{
    u8 c[] = { 0xD8, 0x58, 0xA2, 0, 0xA9, 0, 0x95, 0x28, 0xB5, 0x28, 0x30, 0xFC, 0x8D, 0x00, 0x3E, 0x60 };
    u8 h[2], v, size, first, last, part[64]; int i, k;
    mem_read(0x2F01, &size, 1); mem_read(0x2F22, &first, 1); mem_read(0x2F23, &last, 1);
    k = size == 3;                                  /* physical sectors: 2 = 512, 3 = 1024 bytes */
    if ((size != 2 && size != 3) || first != 1 || last != 10 * (k ? last / 10 : 1) || !last || (rel & 1))
        die("System area: unexpected sector format (%d, %d-%d), nothing changed", size, first, last);
    if (write) {
        for (i = 0; i < 1024; i += 256) {
            MUST(command("B-P %d 0", TCH + i / 256)); MUST(send_data(TCH + i / 256, d + i, 256));
        }
        for (i = 0; i < 1024; i += 64) {            /* never write anything unchecked */
            mem_read(0x300 + tbuf * 256 + i, part, 64);
            if (memcmp(part, d + i, 64)) die("System area: data did not arrive correctly, not written");
        }
    }
    h[0] = 80; h[1] = (u8)(first + (rel >> k));  mem_write(0x2800 + 2 * tbuf, h, 2);
    v = 0;                                      mem_write(0x2840 + tbuf, &v, 1);    /* side */
    v = (u8)(3 + tbuf);                         mem_write(0x2860 + tbuf, &v, 1);
    v = 0;                                      mem_write(0x2880 + tbuf, &v, 1);
    v = (u8)(2 >> k);                           mem_write(0x28A0 + tbuf, &v, 1);    /* sectors */
    /* Let the drive itself start the job and wait for it, without any bus traffic meanwhile:
     *   cld; cli; ldx #tbuf; lda #job; sta $28,x; wait: lda $28,x; bmi wait; sta $3e00; rts */
    c[3] = (u8)tbuf; c[5] = write ? 0xFE : 0xFC;
    upload(0x3800, c, sizeof c);
    MUST(send_data(15, "M-E\x00\x38", 5));
    MUST(drain());
    mem_read(0x3E00, &v, 1);
    if (v > 1) die("System area (%s): drive error $%02X", write ? "writing" : "reading", v);
    /* Not via the channels: once 256 bytes were written to one, it only returns a single byte */
    if (!write) for (i = 0; i < 1024; i += 64) mem_read(0x300 + tbuf * 256 + i, d + i, 64);
}

static void sys_check(u8 *a);

static void write_table(const Part *p, int n, long sysoff)
{
    u8 a[1024], b[1024], full[0x1000]; int i;
    step("reserving buffers and reading the system area", 90);
    sys_check(a);
    memset(full, 0, sizeof full); build_system(full, sysoff, p, n);
    for (i = 1; i < 32; i++) {                  /* leave entry 0 and the links unchanged */
        u8 *e = a + i * 32, *f = full + 0x800 + i * 32;
        memcpy(e + (i % 8 ? 0 : 2), f + (i % 8 ? 0 : 2), i % 8 ? 32 : 30);
    }
    step("writing the partition table", 60);
    sys_job(1, 4, a);
    step("reading the partition table back", 60);
    sys_job(0, 4, b);
    if (memcmp(a, b, sizeof a)) { table_close(); die("Partition table was not written correctly"); }
    step("releasing the buffers", 60);
    table_close(); MUST(drain());
    step(NULL, 0);
}

/* Reserve buffers and prove that system blocks are addressed correctly.
 * Afterwards, a contains the partition table. */
static void sys_check(u8 *a)
{
    mem_read(0xFEA0, a, 6);
    if (memcmp(a, "CMD FD", 6)) die("This is not a CMD FD drive");
    table_open();
    sys_job(0, 2, a);
    if (memcmp(a + 0x1F0, "CMD FD SERIES", 13)) { table_close(); die("System area not found, nothing changed"); }
    sys_job(0, 4, a);
    if (a[2] != 255 || memcmp(a + 5, "SYSTEM", 6)) { table_close(); die("Partition table not found, nothing changed"); }
}

static unsigned crc16(const u8 *d, int n)
{ unsigned c = 0xFFFF; int i; while (n--) { c ^= *d++ << 8; for (i = 0; i < 8; i++) c = (c << 1 ^ (c & 0x8000 ? 0x1021 : 0)) & 0xFFFF; } return c; }

/* Load a program or data to the drive RAM and check it */
static void upload(int adr, const u8 *code, int len)
{
    u8 back[1024]; int k, m;
    for (k = 0; k < len; k += m) {
        m = len - k > 32 ? 32 : len - k;
        while (m > 1 && code[k + m - 1] == 13) m--;         /* a CR at the end would get lost */
        mem_write(adr + k, code + k, m);
    }
    for (k = 0; k < len; k += 32) mem_read(adr + k, back + k, len - k > 32 ? 32 : len - k);
    if (memcmp(code, back, len)) die("Drive code was not uploaded correctly");
}

/* ---- Fast loader ("serial 2" protocol of the stock ZoomFloppy firmware) ---- */
static volatile DWORD beat; static u8 turbo_hdr[8];
static DWORD WINAPI watchdog(LPVOID x)
{
    (void)x;
    for (;;) {
        DWORD last;
        Sleep(1000);
        last = beat;                    /* read it only once: the main thread may clear it now */
        if (last && (int)(GetTickCount() - last) > 20000) {
            printf("\n\nERROR: The fast loader no longer responds.\n"
                   "Please remove the disk, power-cycle the drive and briefly unplug the ZoomFloppy.\n"
                   "Then continue with --transfer=original.\n");
            fflush(stdout); cursor(1); ExitProcess(4);
        }
    }
    return 0;
}

static void turbo_put(const u8 *d, unsigned n)
{ beat = GetTickCount(); if (p_s2w(drv, d, n) != (int)n) die("Fast loader: sending failed"); }
static void turbo_get(u8 *d, unsigned n)
{ beat = GetTickCount(); if (p_s2r(drv, d, n) != (int)n) die("Fast loader: receiving failed"); }

/* cmd 1: write n blocks to disk, 2: echo. Returns the drive status. */
static int turbo_packet(int cmd, int t, int s, const u8 *d, int n)
{
    u8 b[4 + 1024 + 2], st; unsigned v, c1 = 0, c2 = 0; int i;
    b[0] = (u8)cmd; b[1] = (u8)t; b[2] = (u8)s; b[3] = (u8)n;
    for (i = 0; i < n * 256; i++) { b[4 + i] = d[i]; v = c1 + d[i]; c1 = v & 255; c2 = (c2 + c1 + (v >> 8)) & 255; }
    b[4 + n * 256] = (u8)c1; b[5 + n * 256] = (u8)c2;
    turbo_put(b, 6 + n * 256); turbo_get(&st, 1);
    return st;
}

/* Read n blocks of a track; 0 = ok, otherwise a drive error */
static int turbo_read(int t, int s, u8 *d, int n)
{
    u8 q[4], st, b[1026]; unsigned v, c1 = 0, c2 = 0; int i;
    q[0] = 3; q[1] = (u8)t; q[2] = (u8)s; q[3] = (u8)n;
    turbo_put(q, 4); turbo_get(&st, 1);
    if (st > 1) return st;
    turbo_get(b, n * 256 + 2);
    for (i = 0; i < n * 256; i++) { v = c1 + b[i]; c1 = v & 255; c2 = (c2 + c1 + (v >> 8)) & 255; }
    if (b[i] != c1 || b[i + 1] != c2) return 0xF0;
    memcpy(d, b, n * 256);
    return 0;
}

static void turbo_start(void)
{
    static int dog; const u8 *c; int len; DWORD t; void *f; u8 id[6];
    if (p_plugin) { f = p_plugin("opencbm_plugin_s2_read_n");  memcpy(&p_s2r, &f, sizeof f);
                    f = p_plugin("opencbm_plugin_s2_write_n"); memcpy(&p_s2w, &f, sizeof f); }
    if (!p_s2r || !p_s2w || !p_iec_get || !p_iec_set || !p_iec_rel)
        die("This OpenCBM does not support serial2; please use --transfer=original");
    mem_read(0xFEA0, id, 6);
    if (memcmp(id, DRIVE_ID, 6)) die("serial2 needs a " DRIVE_NAME " drive");
    close_channel(); table_open();
#ifdef WITH_HD
#define T(b) if (tbuf == b) { c = !HD ? turbo_##b : hd_write ? hdw_##b : hd_##b; \
                              len = !HD ? sizeof turbo_##b : hd_write ? sizeof hdw_##b : sizeof hd_##b; }
#else
#define T(b) if (tbuf == b) { c = turbo_##b; len = sizeof turbo_##b; }
#endif
    T(20) else T(16) else T(12) else T(8) else die("Fast loader: unexpected buffer %d", tbuf);
#ifdef CMDWRITE
#define K(b) if (with_crc && tbuf == b) { c = HD ? hdc_##b : fdc_##b; len = HD ? sizeof hdc_##b : sizeof fdc_##b; }
    K(20) K(16) K(12) K(8)
#endif
#ifdef WITH_HD
    if (HD) {   /* keep the state of the other two output bits of the serial port */
        static u8 code[0x400]; u8 port; unsigned i;
        mem_read(0x8000, &port, 1); memcpy(code, c, len); c = code;
#ifdef CMDWRITE
        if (with_crc) for (i = 0; i < sizeof hdc_base / sizeof *hdc_base; i++) code[hdc_base[i]] |= port & 0x60;
        else
#endif
        if (hd_write) for (i = 0; i < sizeof hdw_base / sizeof *hdw_base; i++) code[hdw_base[i]] |= port & 0x60;
        else for (i = 0; i < sizeof hd_base / sizeof *hd_base; i++) code[hd_base[i]] |= port & 0x60;
    }
#endif
    upload(0x3800, c, len);
    mem_read(0x2800 + 2 * tbuf, turbo_hdr, 8);
    if (!dog) { dog = 1; CreateThread(NULL, 0, watchdog, NULL, 0, NULL); }
    beat = GetTickCount();
    MUST(send_data(15, "M-E\x00\x38", 5));
    p_iec_rel(drv, 2);                              /* release CLK, the drive replies with CLK */
    for (t = GetTickCount(); !p_iec_get(drv, 2); )
        if (GetTickCount() - t > 5000) die("Fast loader does not start. Please power-cycle the drive.");
    p_iec_set(drv, 4); Sleep(20);                   /* ATN */
    turbo_on = 1;
}

static void turbo_end(int t, int s)
{
    u8 q[4] = { 0, 0, 0, 0 }, st; int i;
    q[1] = (u8)t; q[2] = (u8)s;
    turbo_put(q, 4); turbo_get(&st, 1);
    p_iec_rel(drv, 1); p_iec_rel(drv, 4); Sleep(5); p_iec_set(drv, 2);
    turbo_on = 0; beat = 0; Sleep(100);
    if (st > 1) die("Fast loader: cache not written, drive error $%02X", st);
    MUST(drain());
    for (i = 0; i < 8; i += 2) mem_write(0x2800 + 2 * tbuf + i, turbo_hdr + i, 2);
    tbuf = -1; table_channels = 0;
    i = command("I"); if (i < 0 && i > -120) die("%s", err);   /* releases the channels */
}

/* Test the connection without disk access; returns bytes/s in both directions */
static void turbo_echo(int packets, double *up, double *down)
{
    u8 d[1024], e[1024]; int i, k; DWORD t, a = 0, b = 0;
    for (i = 0; i < packets; i++) {
        for (k = 0; k < 1024; k++) d[k] = (u8)(k * 7 + i * 31 + (k >> 5) + (k & i));
        t = GetTickCount(); k = turbo_packet(2, 0, 0, d, 4); a += GetTickCount() - t;
        if (k) die("Fast loader: checksum error (packet %d), unreliable connection", i);
        t = GetTickCount(); turbo_get(e, 1024); b += GetTickCount() - t;
        if (memcmp(d, e, 1024)) die("Fast loader: data came back corrupted (packet %d)", i);
    }
    *up = packets * 1024.0 * 1000 / (a ? a : 1); *down = packets * 1024.0 * 1000 / (b ? b : 1);
}

static int do_read(const char *path, int ignore)
{
    Part p[32]; int n, f81, k, i, old, t, s; long size = D81SIZE, sysoff = 0, b, bad = 0;
    const char *want = "D81", *ext = strrchr(path, '.'); u8 *d; FILE *f;
    if ((f = fopen(path, "rb"))) die("%s already exists; please choose another name", path);
    k = disk(&f81, p, &n, 0);
    if (!f81) {
        for (i = 0; i < 3 && FMT[i].kind != k; i++) ;
        if (i == 3) die("Unknown disk format %d", k);
        size = FMT[i].size; sysoff = FMT[i].sysoff; want = FMT[i].name;
        check_parts(p, n, sysoff);
    }
    if (!ext || _stricmp(ext + 1, want)) die("This disk yields a .%s image, please adjust the file extension", want);
    if (!n) die("The disk has no partitions");
    show(p, n);
    old = f81 ? 0 : current_part();
    if (!(d = calloc(1, size))) die("Out of memory");
    if (sysoff) build_system(d + sysoff, sysoff, p, n);
    for (i = 0; i < n; i++) {
        long cnt = nblocks(&p[i]);
        if (turbo) {
            double u1, d1; int m, k2, t2, s2, e, r;
            select_part(p[i].nr); turbo_start(); turbo_echo(4, &u1, &d1);
            progress("reading", p[i].nr, 0, cnt);
            for (b = 0; b < cnt; b += m) {
                u8 *o = d + p[i].start * 512 + b * BLOCK;
                block_ts(&p[i], b, &t, &s);
                if (stop) { turbo_end(t, s); die("Aborted, no image saved."); }
                for (m = 1; m < 4 && b + m < cnt; m++) { block_ts(&p[i], b + m, &t2, &s2); if (t2 != t) break; }
                for (r = 0, e = 1; r < RETRIES && e; r++) e = turbo_read(t, s, o, m);
                for (k2 = 0; e && k2 < m; k2++) {              /* find the bad block */
                    int e1 = 1;
                    for (r = 0; r < RETRIES && e1; r++) e1 = turbo_read(t, s + k2, o + k2 * BLOCK, 1);
                    if (!e1) continue;
                    if (!ignore) { turbo_end(t, s); die("Reading track %d, sector %d: drive error $%02X", t, s + k2, e1); }
                    printf("\n  Reading track %d, sector %d: drive error $%02X\n", t, s + k2, e1);
                    memset(o + k2 * BLOCK, 0, BLOCK); bad++;
                }
                progress("reading", p[i].nr, b + m, cnt);
            }
            turbo_end(t, s);
            continue;
        }
        select_part(p[i].nr); progress("reading", p[i].nr, 0, cnt);
        for (b = 0; b < cnt; b++) {
            u8 *o = d + p[i].start * 512 + b * BLOCK;
            if (stop) die("Aborted, no image saved.");
            block_ts(&p[i], b, &t, &s);
            if (block_io(0, t, s, o) < 0) {
                if (!ignore) die("%s", err);
                printf("\n  %s\n", err); memset(o, 0, BLOCK); bad++;
            }
            progress("reading", p[i].nr, b + 1, cnt);
        }
    }
    restore(old);
    f = fopen(path, "wb");
    if (!f || fwrite(d, 1, size, f) != (size_t)size || fclose(f)) die("Cannot write %s", path);
    printf("Saved: %s\n", path);
    if (bad) printf("WARNING: %ld blocks were unreadable and are empty in the image.\n", bad);
    return bad ? 1 : 0;
}

static int do_speed(void)
{
    double u, d;
    MUST(drain());
    printf("Testing the connection with 64 KB, the disk is not touched ...\n"); fflush(stdout);
    turbo_start(); turbo_echo(64, &u, &d);
    printf("No errors. Sending %.1f KB/s, receiving %.1f KB/s\n", u / 1024, d / 1024); fflush(stdout);
    turbo_end(1, 0);
    printf("Fast loader terminated cleanly, the drive responds normally.\n");
    return 0;
}

/* ---- Fast verify: the drive calculates a CRC-16 for each block, see check.s ---- */
static void check_load(void)
{
    const u8 *c; int len, i; u8 tab[512]; unsigned v; int k;
#define C(b) if (tbuf == b) { c = check_##b; len = sizeof check_##b; }
    C(20) else C(16) else C(12) else C(8) else die("Fast verify: unexpected buffer %d", tbuf);
    for (i = 0; i < 256; i++) {
        for (v = (unsigned)i << 8, k = 0; k < 8; k++) v = (v << 1 ^ (v & 0x8000 ? 0x1021 : 0)) & 0xFFFF;
        tab[i] = (u8)v; tab[i + 256] = (u8)(v >> 8);
    }
    upload(0x3800, c, len);
    upload(0x3A00, tab, 512);
}

/* Compare n blocks from track t, sector s (all on the same track) with d. Returns 0 if they
 * are identical; otherwise crc[] contains the CRCs of the blocks on the disk. */
static int check_blocks(int t, int s, int n, const u8 *d, unsigned *crc)
{
    u8 par[4], r[3], b[256]; int k, m, try; unsigned v;
    for (try = 0; try < RETRIES; try++) {
        par[0] = (u8)t; par[1] = (u8)s; par[2] = (u8)n; par[3] = 0;
        mem_write(0x3E00, par, 4);
        long_command((const u8 *)"M-E\x00\x38", 5, "Checking");
        mem_read(0x3E03, r, 3);
        if (r[0] == 0xA5) break;
        Sleep(300);
    }
    if (try == RETRIES) die("Checking from track %d, sector %d: drive error $%02X", t, s, r[0]);
    for (k = 0; k < n; k++) { v = crc16(d + k * BLOCK, BLOCK); b[k] = (u8)v; b[n + k] = (u8)(v >> 8); }
    if (crc16(b, 2 * n) == (unsigned)(r[2] << 8 | r[1])) return 0;
    for (k = 0; k < n; k += 64) {
        m = n - k > 64 ? 64 : n - k;
        mem_read(0x3C00 + k, b + k, m); mem_read(0x3D00 + k, b + n + k, m);
    }
    for (k = 0; k < n; k++) crc[k] = (unsigned)b[n + k] << 8 | b[k];
    return 1;
}

static long quick_check(const u8 *d, const Part *p, const Part *q, int n)
{
    u8 buf[BLOCK], hdr[8], *use; unsigned crc[128];
    int i, k, m, t, s, t2, s2; long b, wrong = 0, other = 0, fl;
    mem_read(0xFEA0, buf, 6);
    if (memcmp(buf, "CMD FD", 6)) die("This is not a CMD FD drive");
    for (i = 0; i < n; i++) {
        const u8 *o = d + p[i].start * 512; long cnt = nblocks(&p[i]);
        select_part(q[i].nr); close_channel();
        table_open();
        mem_read(0x2800 + 2 * tbuf, hdr, 8);
        check_load();
        /* Cross-check: does the method agree with blocks that are read normally? */
        for (k = 0; k < 3; k++) {
            block_ts(&p[i], k == 0 ? 0 : k == 1 ? cnt / 2 + 1 : cnt - 1, &t, &s);
            MUST(command("U1 %d 0 %d %d", TCH + 1, t, s));
            if (receive(TCH + 1, buf, BLOCK) != BLOCK) die("Cross-check block not readable");
            if (check_blocks(t, s, 1, buf, crc)) { table_close();
                die("The checksum method does not work correctly on this drive (track %d, sector %d).\n"
                    "Please use --check with --transfer=original instead.", t, s); }
        }
        if (!(use = malloc(cnt))) die("Out of memory");
        used_blocks(&p[i], d, use, &fl, 1);
        progress("verifying", q[i].nr, 0, cnt);
        for (b = 0; b < cnt; b += m) {
            if (stop) { table_close(); die("Verification aborted."); }
            block_ts(&p[i], b, &t, &s);
            for (m = 1; m < 128 && b + m < cnt; m++) {      /* until end of track */
                block_ts(&p[i], b + m, &t2, &s2); if (t2 != t) break; }
            if (check_blocks(t, s, m, o + b * BLOCK, crc)) for (k = 0; k < m; k++) if (crc16(o + (b + k) * 256, 256) != crc[k]) {
                if (!use[b + k]) { other++; continue; }
                if (++wrong <= 20) printf("\n  Mismatch: partition %d, track %d, sector %d\n", q[i].nr, t, s + k);
            }
            progress("verifying", q[i].nr, b + m, cnt);
        }
        free(use);
        if (i == n - 1) break;              /* at the end, show the result first */
        for (k = 0; k < 8; k += 2) mem_write(0x2800 + 2 * tbuf + k, hdr + k, 2);
        tbuf = -1; table_channels = 0; MUST(command("I"));
    }
    if (wrong) printf("ERROR: %ld blocks containing data differ!\n", wrong);
    else if (other) printf("All blocks containing data are identical (%ld empty free blocks have different filler).\n", other);
    else printf("Verify OK, everything is identical.\n");
    fflush(stdout);
    guard_rc = wrong ? 1 : 0;
    CreateThread(NULL, 0, guard, NULL, 0, NULL);
    /* Do not close the channels one by one (this hung on a real FD-4000): I releases them */
    for (k = 0; k < 8; k += 2) mem_write(0x2800 + 2 * tbuf + k, hdr + k, 2);
    tbuf = -1; table_channels = 0;
    MUST(command("I"));
    return wrong;
}

/* Format code that matches the image or comes closest */
static const char *format_code(const Part *p, int n, const Fmt *m, int *exact)
{
    static char c[4]; int i, all81 = 1, cnt = m ? m->kind : 0;
    if (!m) { *exact = 1; return "81"; }
    for (i = 0; i < n; i++) if (p[i].type != 4 || p[i].nr != i + 1) all81 = 0;
    if (n != cnt) all81 = 0;
    sprintf(c, "%s%c", m->kind == 1 ? "DD" : m->kind == 2 ? "HD" : "ED", all81 ? '8' : 'N');
    *exact = all81 || (n == 1 && p[0].nr == 1 && p[0].type == 1 && p[0].size == m->kind * 1600L / 128 * 128);
    return c;
}

static void format_disk(const Part *p, int n, const Fmt *m)
{
    Part dk[32]; int nd, f81, k, i, len, exact, tries; u8 c[64]; static char line[48];
    const char *code = format_code(p, n, m, &exact);
    printf("Formatting (%s) ...\n", code); fflush(stdout);
    len = new_command(c, 0, m ? p[0].name : (const u8 *)"FDCOPY", code);
    format_command(c, len);
    k = disk(&f81, dk, &nd, 0);
    if (m ? (f81 || k != m->kind) : !f81)
        die("After formatting, the disk does not have the required format.\n"
            "Is the right type of disk (DD/HD/ED) inserted? ED needs an FD-4000.");
    if (same_layout(p, n, dk, nd)) { printf("Formatted.\n"); return; }
    if (exact) printf("Layout still differs, creating partition table ...\n");
    else printf("Creating the partitions of the image ...\n");
    fflush(stdout);
    write_table(p, n, m->sysoff);
    for (tries = 0; ; tries++) {
        step("checking the new partitions", 90);
        disk(&f81, dk, &nd, 1);
        step(NULL, 0);
        if (nd == n && same_layout(p, n, dk, nd)) break;
        if (tries == 3 || stop) die("The drive does not accept the new partition table");
        printf("Please remove the disk, reinsert it and press Enter: "); fflush(stdout);
        if (!read_line(line, sizeof line)) die("Aborted");
    }
    for (i = 0; i < n; i++) {     /* empty directory, so that the drive accepts the partition */
        len = new_command(c, p[i].nr, p[i].name, NULL);
        sprintf(line, "preparing partition %d (%s)", p[i].nr, tname(p[i].type));
        step(line, 240);
        long_command(c, len, "Preparing partition");
        step(NULL, 0);
    }
    printf("Partitions created.\n");
}

static long compare(const u8 *d, const Part *p, const Part *q, int n, u8 **use, const long *ucnt)
{
    long b, wrong = 0, done, part = 0; int i, t, s; u8 buf[BLOCK];
    for (i = 0; i < n; i++) {
        long cnt = nblocks(&p[i]);
        select_part(q[i].nr); progress("verifying", q[i].nr, 0, ucnt[i]);
        part += cnt - ucnt[i];
        for (b = done = 0; b < cnt; b++) {
            if (!use[i][b]) continue;
            if (stop) die("Verification aborted.");
            block_ts(&p[i], b, &t, &s);
            MUST(block_io(0, t, s, buf));
            if (memcmp(buf, d + p[i].start * 512 + b * BLOCK, BLOCK) && ++wrong <= 20)
                printf("\n  Mismatch: partition %d, track %d, sector %d\n", q[i].nr, t, s);
            progress("verifying", q[i].nr, ++done, ucnt[i]);
        }
    }
    if (wrong) printf("ERROR: %ld blocks differ!\n", wrong); else printf("%s\n", part ? "All allocated blocks are identical." : "Verify OK, everything is identical.");
    return wrong;
}

/* All programs ask before existing data could get lost, unless --yes is given. The question goes to stderr,
 * so that it is also visible with --quiet. */
static int yes;
#define FORMAT_QUESTION(k) ((k) ? "ALL DATA on this disk will be lost." : "If there is data on this disk that the drive cannot read at the moment, it will be lost.")
static int confirm(const char *what)
{
    char line[32];
    if (yes) return !stop;
    fflush(stdout); fprintf(stderr, "%s Type \"YES\" to continue: ", what); fflush(stderr);
    if (!read_line(line, sizeof line)) return 0;
    line[strcspn(line, "\r\n")] = 0;
    return !strcmp(line, "YES") && !stop;
}

static const char *kind_name(int k)
{ return k == 1 ? "DD (800K)" : k == 2 ? "HD (1.6M)" : k == 4 ? "ED (3.2M)" : "unknown"; }

static int do_write(const char *path, const char *dll, int only, int to, long from,
                    int probe, int nocheck, int cmponly, int force, int all)
{
    Part p[32], q[32], dk[32]; int n, nd, m = 0, i, j, k, f81, old, t, s; long b; const char *name;
    u8 *d = load_image(path, p, &n, &name), buf[BLOCK];
    const Fmt *m81 = NULL; int whole = only < 0 && to < 0 && !from, need, x; u8 *use[32]; long ucnt[32], fl, done;
    for (i = 0; i < 3; i++) if (!strcmp(name, FMT[i].name)) m81 = &FMT[i];
    if (force && !whole) die("--format cannot be combined with --partition, --target-partition or --resume");
    if (only >= 0) {
        for (i = 0; i < n && p[i].nr != only; i++) ;
        if (i == n) die("The image has no partition %d", only);
        p[0] = p[i]; n = 1;
    }
    if (to >= 0 && n != 1) die("--target-partition needs exactly one partition (--partition=N)");
    if (from && n != 1) die("--resume needs --partition=N");
    drive_open(dll);
    k = disk(&f81, dk, &nd, !cmponly && whole);
    need = !cmponly && whole && (force || !same_layout(p, n, dk, nd));
    if (need) {
        printf("%s\n", !k ? "The disk is not formatted." : force ? "Formatting requested."
               : "The layout of the disk differs from the image. Currently on the disk:");
        if (nd) show(dk, nd);
        printf("The WHOLE disk in device %d will be FORMATTED (%s) and written with:\n",
               dev, format_code(p, n, m81, &x));
        show(p, n);
        if (!x) printf("This layout is created by writing the system area of the disk.\n");
        if (k && !force) {      /* the disk is already formatted: do not erase it by accident */
            int want = m81 ? m81->kind : 1;
            if (k != want)
                ntrace = 0, die("Wrong type of disk or wrong format: the image needs %s, but the disk is formatted as %s.\n"
                    "Nothing was changed. If the disk itself is the right type, use --format to reformat it.",
                    kind_name(want), kind_name(k));
        }
        if (probe) { printf("Dry run: nothing was written.\n"); return 0; }
        /* A real FD-4000 once reported a formatted disk as not formatted, so ask in any case */
        if (!confirm(FORMAT_QUESTION(k))) { printf("Aborted, nothing written.\n"); return 1; }
        format_disk(p, n, m81);
        disk(&f81, dk, &nd, 0);
    }
    for (i = 0; i < n; i++) {
        int nr = to >= 0 ? to : p[i].nr;
        for (j = 0; j < nd && dk[j].nr != nr; j++) ;
        if (j == nd) {
            printf("Currently on the disk:\n"); show(dk, nd); ntrace = 0;
            die("There is no partition %d on the disk. Nothing was changed.\n"
                "The image needs a partition of type %s with %ld blocks.%s", nr, tname(p[i].type), p[i].size * 2,
                n == 1 ? " Select it with --target-partition=N." : "");
        }
        if (dk[j].type != p[i].type || dk[j].size != p[i].size)
            ntrace = 0, die("Partition %d does not match: image %s/%ld blocks, disk %s/%ld blocks", nr,
                tname(p[i].type), p[i].size * 2, tname(dk[j].type), dk[j].size * 2);
        q[m++] = dk[j];
    }
    old = f81 ? 0 : current_part();
    if (cmponly == 2) {
        b = quick_check(d, p, q, n); restore(old); return b ? 1 : 0;
    }
    for (i = 0; i < n; i++) {
        long cnt = nblocks(&p[i]);
        if (!(use[i] = malloc(cnt))) die("Out of memory");
        if (all) { memset(use[i], 1, cnt); ucnt[i] = cnt; continue; }
        ucnt[i] = used_blocks(&p[i], d, use[i], &fl, 0);
        printf("Partition %d: %ld of %ld blocks allocated, only these will be %s.\n", p[i].nr, ucnt[i], cnt,
               cmponly ? "verified" : "written");
        if (fl) printf("  WARNING: %ld blocks marked free contain data and are skipped!\n", fl);
    }
    if (cmponly) { b = compare(d, p, q, n, use, ucnt); restore(old); return b ? 1 : 0; }

    if (!need) { printf("These partitions on device %d will be OVERWRITTEN:\n", dev); show(q, n); }
    for (i = 0; i < n; i++) {     /* does addressing work at the start and the end? */
        if (from >= nblocks(&p[i])) die("--resume is too large");
        select_part(q[i].nr);
        block_ts(&p[i], 0, &t, &s); MUST(block_io(0, t, s, buf));
        block_ts(&p[i], nblocks(&p[i]) - 1, &t, &s); MUST(block_io(0, t, s, buf));
    }
    printf("Pre-check OK.\n");
    if (probe) { restore(old); printf("Dry run: nothing was written.\n"); return 0; }
    if (!need && !confirm("ALL DATA in these partitions will be lost.")) { restore(old); printf("Aborted, nothing written.\n"); return 1; }

    if (!nocheck) drive_verify(0);
    for (i = 0; i < n; i++) {
        long cnt = nblocks(&p[i]);
        long todo = 0;
        for (b = from; b < cnt; b++) todo += use[i][b];
        select_part(q[i].nr); progress("writing", q[i].nr, 0, todo);
        if (turbo) {
            double u1, d1; const u8 *o = d + p[i].start * 512; int e, r = 0, m2;
            turbo_start(); turbo_echo(4, &u1, &d1);
            for (b = from, done = 0; b < cnt; b += m2) {
                m2 = 1; if (!use[i][b]) continue;
                block_ts(&p[i], b, &t, &s);
                for (; m2 < 4 && b + m2 < cnt && use[i][b + m2]; m2++) {
                    int t2, s2; block_ts(&p[i], b + m2, &t2, &s2); if (t2 != t) break; }
                for (r = 0, e = 1; r < RETRIES && e > 0 && !stop; r++) {
                    e = turbo_packet(1, t, s, o + b * BLOCK, m2);
                    if (e == 1) e = 0;
                    if (e == 8) break;                      /* write protected */
                }
                if (e || stop) {
                    fprintf(stderr, "\nAborted. Partition %d is INCOMPLETE. Resume with:\n"
                           "  --partition=%d", q[i].nr, p[i].nr);
                    if (q[i].nr != p[i].nr) fprintf(stderr, " --target-partition=%d", q[i].nr);
                    fprintf(stderr, " --resume=%ld\n", b);
                    if (i < n - 1) fprintf(stderr, "Then write the remaining partitions one by one with --partition=N.\n");
                    turbo_end(t, s);
                    if (stop) finish(3);
                    die(e == 8 ? "The disk is write protected" : "Writing track %d, sector %d: drive error $%02X", t, s, e);
                }
                progress("writing", q[i].nr, done += m2, todo);
            }
            turbo_end(t, s);
            continue;
        }
        for (b = from, done = 0; b < cnt; b++) {
            if (!use[i][b]) continue;
            block_ts(&p[i], b, &t, &s);
            if (stop) fail("Aborted by user");
            if (stop || block_io(1, t, s, d + p[i].start * 512 + b * BLOCK) < 0) {
                fprintf(stderr, "\nAborted. Partition %d is INCOMPLETE. Resume with:\n"
                       "  --partition=%d", q[i].nr, p[i].nr);
                if (q[i].nr != p[i].nr) fprintf(stderr, " --target-partition=%d", q[i].nr);
                fprintf(stderr, " --resume=%ld\n", b);
                if (i < n - 1) fprintf(stderr, "Then write the remaining partitions one by one with --partition=N.\n");
                die("%s", err);
            }
            progress("writing", q[i].nr, ++done, todo);
        }
        close_channel(); MUST(command("I"));      /* discard buffers, read the BAM again */
    }
    drive_verify(1);
    b = 0;
    if (nocheck) printf("Written, but not verified.\n"); else if (turbo) b = quick_check(d, p, q, n);
    else b = compare(d, p, q, n, use, ucnt);
    restore(old);
    return b ? 1 : 0;
}

/* ---- Create empty, formatted images ---- */
static u8 new_name[16], new_id[2]; static int new_len;
static void put_name(u8 *d) { memset(d, 0xA0, 16); memcpy(d, new_name, new_len); }

static void new_1541(u8 *d, int sides)          /* 1541 and 1571 */
{
    u8 *b = d + 357 * 256, *b2 = d + (683 + 357) * 256; int t, i, n; unsigned long m;
    b[0] = 18; b[1] = 1; b[2] = 'A'; b[3] = sides == 2 ? 0x80 : 0;
    for (t = 1; t <= 35; t++) {
        n = spt41(t); m = (1UL << n) - 1;
        if (sides == 2) {                       /* second side; track 53 is reserved */
            unsigned long m2 = t == 18 ? 0 : m;
            b[0xDD + t - 1] = (u8)(t == 18 ? 0 : n);
            for (i = 0; i < 3; i++) b2[(t - 1) * 3 + i] = (u8)(m2 >> 8 * i);
        }
        if (t == 18) { m &= ~3UL; n -= 2; }
        b[t * 4] = (u8)n;
        for (i = 0; i < 3; i++) b[t * 4 + 1 + i] = (u8)(m >> 8 * i);
    }
    memset(b + 0x90, 0xA0, 27); put_name(b + 0x90); memcpy(b + 0xA2, new_id, 2); b[0xA5] = '2'; b[0xA6] = 'A';
    d[358 * 256 + 1] = 0xFF;                    /* 18/1: empty directory block */
}

static void new_1581(u8 *d)
{
    u8 *h = d + 39 * 40 * 256, *b; int k, t;
    h[0] = 40; h[1] = 3; h[2] = 'D'; memset(h + 4, 0xA0, 25); put_name(h + 4);
    memcpy(h + 22, new_id, 2); h[25] = '3'; h[26] = 'D';
    for (k = 0; k < 2; k++) {
        b = h + 256 + k * 256; b[0] = k ? 0 : 40; b[1] = k ? 0xFF : 2; b[2] = 'D'; b[3] = 0xBB;
        memcpy(b + 4, new_id, 2); b[6] = 0xC0;
        for (t = 0; t < 40; t++) { b[16 + t * 6] = 40; memset(b + 17 + t * 6, 0xFF, 5); }
    }
    h[256 + 16 + 39 * 6] = 36; h[256 + 17 + 39 * 6] = 0xF0;     /* track 40: 4 blocks used */
    h[3 * 256 + 1] = 0xFF;
}

static void new_native(u8 *d, int tracks)       /* layout: CMD FD manual, appendix C */
{
    u8 *h = d + 256, *m = d + 2 * 256; int b;
    h[0] = 1; h[1] = 34; h[2] = 'H'; memset(h + 4, 0xA0, 25); put_name(h + 4);
    memcpy(h + 22, new_id, 2); h[25] = '1'; h[26] = 'H'; h[32] = h[33] = 1;
    m[2] = 'H'; m[3] = 0xB7; memcpy(m + 4, new_id, 2); m[6] = 0xC0; m[8] = (u8)tracks;
    memset(m + 32, 0xFF, 8192 - 32);
    for (b = 0; b < 35; b++) m[32 + b / 8] &= (u8)~(0x80 >> b % 8);
    d[34 * 256 + 1] = 0xFF;
}

/* The file extension selects the type. opt = number of tracks for .dnp, "1581" for .d1m/.d2m/.d4m
 * with 1581 partitions instead of one Native partition, NULL = not given; title = NAME or NAME,ID */
static int create_image(const char *opt, const char *title, const char *path)
{
    const char *id = strchr(title, ','), *ext = strrchr(path, '.'); int i, n = 0, tracks = 0; long size; u8 *d; FILE *f;
    size_t len = id ? (size_t)(id - title) : strlen(title); Part p[4]; const Fmt *m = NULL;
    if (!ext) die("The image name needs an extension: .d64, .d71, .d81, .dnp, .d1m, .d2m or .d4m");
    ext++;
    for (i = 0; i < 3; i++) if (!_stricmp(ext, FMT[i].name)) m = &FMT[i];
    if (len < 1 || len > 16) die("The disk name must have 1 to 16 characters");
    if (id && strlen(id + 1) != 2) die("The disk ID must have two characters");
    for (i = 0; title[i]; i++) { int c = toupper((u8)title[i]);
        if (c < 32 || c > 95 || strchr("\":=*?$@\\_^", c) || (c == ',' && &title[i] != id)) die("The disk name contains an invalid character"); }
    new_len = (int)len; for (i = 0; i < new_len; i++) new_name[i] = (u8)toupper((u8)title[i]);
    for (i = 0; i < 2; i++) new_id[i] = id ? (u8)toupper((u8)id[1 + i]) : (u8)("01"[i]);
    if (!_stricmp(ext, "d64")) size = 683 * 256L;
    else if (!_stricmp(ext, "d71")) size = 1366 * 256L;
    else if (!_stricmp(ext, "d81")) size = D81SIZE;
    else if (!_stricmp(ext, "dnp")) {
        if (!opt) die("A .dnp image needs its size in tracks (1-255), which is the number of blocks divided by 256");
        for (i = 0; opt[i]; i++) if (!isdigit((u8)opt[i])) break;
        tracks = i && !opt[i] && i < 4 ? atoi(opt) : 0;
        if (tracks < 1 || tracks > 255) die("Invalid number of tracks: %s (1-255)", opt);
        size = tracks * 65536L;
    } else if (m) size = m->size;
    else die("Unknown image type: .%s", ext);
    if (opt && !tracks && (!m || strcmp(opt, "1581"))) die(m ? "Only 1581 can be given here for a .%s image" : "The size of a .%s image is fixed", ext);
    if ((f = fopen(path, "rb"))) die("%s already exists; please choose another name", path);
    if (!(d = calloc(1, size))) die("Out of memory");
    if (m) {
        long full = m->sysoff / 512;
        memset(p, 0, sizeof p);
        for (i = 0; i < 4; i++) {
            char nm[17]; if (opt ? (i + 1) * 1600L > full : i) break;
            p[i].nr = i + 1; p[i].type = opt ? 4 : 1; p[i].start = i * 1600L; p[i].size = opt ? 1600 : full / 128 * 128;
            memset(p[i].name, 0xA0, 16); sprintf(nm, "PARTITION %d", i + 1); memcpy(p[i].name, nm, strlen(nm));
            if (opt) new_1581(d + p[i].start * 512); else new_native(d, (int)(p[i].size / 128));
        }
        n = i; build_system(d + m->sysoff, m->sysoff, p, n);
    }
    else if (tracks) new_native(d, tracks);
    else if (size == D81SIZE) new_1581(d);
    else new_1541(d, size > 200000 ? 2 : 1);
    f = fopen(path, "wb");
    if (!f || fwrite(d, 1, size, f) != (size_t)size || fclose(f)) die("Cannot write %s", path);
    free(d);
    printf("Created: %s (empty, %ld bytes)\n", path, size);
    if (m) show(p, n);
    if (tracks) printf("It fits a Native partition with %d tracks = %d blocks.\n", tracks, tracks * 256);
    return 0;
}
#define CREATE_HELP(prog) \
"  -C, --create              create an empty image; the extension selects the type:\n" \
"                              " prog " -C NAME[,ID] IMAGE         .d64 .d71 .d81\n" \
"                              " prog " -C TRACKS NAME[,ID] IMAGE  .dnp\n" \
"                              " prog " -C [1581] NAME[,ID] IMAGE  .d1m .d2m .d4m\n" \
"                            TRACKS = size of the Native partition (1-255);\n" \
"                            1581 = 1581 partitions instead of a Native partition\n"

static long number(const char *s, long lo, long hi, const char *what)
{ char *e; long v = strtol(s, &e, 10);
  if (!*s || *e || v < lo || v > hi) die("%s: number from %ld to %ld expected", what, lo, hi);
  return v; }

static int is_device(const char *s) { return *s && strspn(s, "0123456789") == strlen(s); }

#ifndef FDFORMAT
static void usage(FILE *f)
{
    fprintf(f,
"Usage: fdcopy [OPTION]... SOURCE TARGET\n"
"       fdcopy --info IMAGE|DEVICE\n"
"       fdcopy --check IMAGE DEVICE\n"
"       fdcopy --speed-test DEVICE\n"
"       fdcopy --create [TRACKS|1581] NAME[,ID] IMAGE\n"
"Copy .d1m/.d2m/.d4m/.d81 disk images to a CMD FD-2000/FD-4000 and vice versa\n"
"\n"
"SOURCE and TARGET are an image file and a device number (4-30), in either order.\n"
"An unformatted disk is formatted automatically, and also a disk of the right type with\n"
"another layout than the image. fdcopy asks before it writes.\n"
"\n"
"Options:\n"
"  -h, --help                display this help and exit\n"
"  -V, --version             display version information and exit\n"
"  -@, --adapter=plugin:bus  tell OpenCBM which backend plugin and bus to use\n"
"  -q, --quiet               quiet output, errors only\n"
"  -n, --no-progress         do not display progress information\n"
"\n"
"  -i, --info                show partitions and contents of an image, or the\n"
"                            partitions of the disk in DEVICE\n"
"  -c, --check               compare a disk with an image, do not write\n"
"  -S, --speed-test          test the fast loader without touching the disk\n"
CREATE_HELP("fdcopy")
"\n"
"  -t, --transfer=TRANSFER   set transfermode; valid modes:\n"
"                              auto (default, same as serial2)\n"
"                              original       (slowest)\n"
"                              serial2 or s2  (fast loader)\n"
"                            `serial2' won't work if more than one device is\n"
"                            connected to the IEC bus\n"
"  -r, --retry-count=COUNT   set retry count (default 3)\n"
"\n"
"  -b, --bam-only            BAM-only copy; only allocated blocks are written.\n"
"                            Do not use for disks with data outside the directory\n"
"                            (see --info). Use with caution.\n"
"  -f, --format              always format the disk before writing, without checking\n"
"                            the type of the inserted disk\n"
"  -N, --no-verify           do not verify after writing\n"
"  -y, --yes                 do not ask before writing\n"
"  -d, --dry-run             check everything, but do not write\n"
"  -I, --ignore-errors       replace unreadable blocks by empty ones when reading\n"
"\n"
"  -p, --partition=N         write or check only partition N of the image\n"
"  -P, --target-partition=N  use partition N of the disk instead\n"
"  -R, --resume=BLOCK        resume an aborted write (needs --partition)\n"
"  -L, --library=PATH        use this opencbm.dll\n"
"\n"
"Examples:\n"
"  fdcopy game.d4m 12        write the image to the disk in device 12 and verify\n"
"  fdcopy 12 backup.d4m      read the disk in device 12 into an image\n");
}

int main(int argc, char **argv)
{
    static const struct option lo[] = {
        {"help", 0, 0, 'h'}, {"version", 0, 0, 'V'}, {"adapter", 1, 0, '@'}, {"quiet", 0, 0, 'q'},
        {"no-progress", 0, 0, 'n'}, {"info", 0, 0, 'i'}, {"check", 0, 0, 'c'}, {"speed-test", 0, 0, 'S'}, {"create", 0, 0, 'C'},
        {"transfer", 1, 0, 't'}, {"retry-count", 1, 0, 'r'}, {"bam-only", 0, 0, 'b'}, {"format", 0, 0, 'f'},
        {"no-verify", 0, 0, 'N'}, {"ask", 0, 0, 'a'}, {"yes", 0, 0, 'y'}, {"dry-run", 0, 0, 'd'}, {"ignore-errors", 0, 0, 'I'},
        {"partition", 1, 0, 'p'}, {"target-partition", 1, 0, 'P'}, {"resume", 1, 0, 'R'},
        {"library", 1, 0, 'L'}, {0, 0, 0, 0} };
    const char *dll = NULL, *a, *b, *img; size_t l;
    int o, mode = 0, quiet = 0, bam = 0, force = 0, nocheck = 0, dry = 0, ign = 0, only = -1, to = -1, n, rc, reading;
    long from = 0;

    if (argc < 2) { usage(stdout); printf("\nThis is a command line tool. Press Enter to exit ..."); fflush(stdout); getchar(); return 2; }
    while ((o = getopt_long(argc, argv, "hV@:qnicSCt:r:bfNaydIp:P:R:L:", lo, NULL)) != -1) switch (o) {
        case 'h': usage(stdout); return 0;
        case 'V': printf("fdcopy %s\n", VERSION); return 0;
        case '@': adapter = optarg; break;
        case 'q': quiet = no_progress = 1; break;
        case 'n': no_progress = 1; break;
        case 'i': case 'c': case 'S': case 'C':
            if (mode && mode != o) die("Only one of --info, --check, --speed-test and --create can be used");
            mode = o; break;
        case 't':
            l = strlen(optarg);
            if (!l) die("--transfer: mode is missing");
            if (!strncmp(optarg, "auto", l) || !strncmp(optarg, "serial2", l) || !strcmp(optarg, "s2")) turbo = 1;
            else if (!strncmp(optarg, "original", l)) turbo = 0;
            else die("Unknown transfer mode: %s (valid: auto, original, serial2)", optarg);
            break;
        case 'r': retries = (int)number(optarg, 1, 99, "--retry-count"); break;
        case 'b': bam = 1; break;
        case 'f': force = 1; break;
        case 'N': nocheck = 1; break;
        case 'a': break;                /* up to 2.21, now the default */
        case 'y': yes = 1; break;
        case 'd': dry = 1; break;
        case 'I': ign = 1; break;
        case 'p': only = (int)number(optarg, 1, 31, "--partition"); break;
        case 'P': to = (int)number(optarg, 1, 31, "--target-partition"); break;
        case 'R': from = number(optarg, 0, 65279, "--resume"); break;
        case 'L': dll = optarg; break;
        default: fprintf(stderr, "Try `fdcopy --help' for more information.\n"); return 2;
    }
    n = argc - optind; a = n > 0 ? argv[optind] : ""; b = n > 1 ? argv[optind + 1] : "";
    if (mode == 'C') {
        if (n != 2 && n != 3) { fprintf(stderr, "fdcopy: --create needs a disk name and an image name\nTry `fdcopy --help' for more information.\n"); return 2; }
        if (quiet && !freopen("NUL", "w", stdout)) return 2;
        printf("fdcopy %s\n", VERSION);
        return create_image(n == 3 ? argv[optind] : NULL, argv[argc - 2], argv[argc - 1]);
    }
    if (n != (mode == 'i' || mode == 'S' ? 1 : 2)) {
        fprintf(stderr, "fdcopy: wrong number of arguments\nTry `fdcopy --help' for more information.\n"); return 2; }
    if (n == 2 && is_device(a) == is_device(b)) die("Exactly one of SOURCE and TARGET must be a device number");
    reading = !mode && is_device(a);
    if ((mode || reading) && (force || nocheck || dry || from)) die("--format, --no-verify, --dry-run and --resume are for writing only");
    if ((mode == 'i' || mode == 'S' || reading) && (only >= 0 || to >= 0 || bam)) die("--partition, --target-partition and --bam-only are for writing and checking only");
    if (mode == 'c' && bam && turbo) die("--check --bam-only needs --transfer=original");
    if (ign && !reading) die("--ignore-errors is for reading only");
    if (quiet && !freopen("NUL", "w", stdout)) return 2;
    printf("fdcopy %s\n", VERSION); fflush(stdout);

    if (mode == 'i' && !is_device(a)) {
        Part p[32]; const char *nm; u8 *im = load_image(a, p, &n, &nm);
        printf("%s: %s image\n", a, nm); show(p, n); info_usage(p, n, im); return 0;
    }
    img = n == 2 && is_device(a) ? b : a;
    dev = (u8)number(is_device(a) ? a : b, 4, 30, "Device number");
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    if (mode == 'S') { drive_open(dll); rc = do_speed(); }
    else if (mode == 'i') { drive_open(dll); rc = do_drive(); }
    else if (reading) { drive_open(dll); rc = do_read(img, ign); }
    else rc = do_write(img, dll, only, to, from, dry, nocheck, mode == 'c' ? (turbo ? 2 : 1) : 0, force, !bam);
    finish(rc);
    return rc;
}
#endif /* FDFORMAT */
