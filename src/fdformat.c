/*
 * fdformat - format disks in a CMD FD-2000/FD-4000, using OpenCBM and a ZoomFloppy (xum1541).
 *
 * Shares its drive functions with fdcopy.c.
 * Build: x86_64-w64-mingw32-gcc -O2 -static -s -o fdformat.exe fdformat.c
 *
 * This program is free software; you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation;
 * either version 2 of the License, or (at your option) any later version.
 */
#define FDFORMAT
#include "fdcopy.c"
#include <ctype.h>

static const struct { const char *name; int kind, is1581, parts, type; const char *text; } TYPES[] = {
    {"81",  1, 1, 1, 4, "true 1581 disk, no partitions"},
    {"DD8", 1, 0, 1, 4, "CMD 800K, one 1581 partition"},
    {"DDN", 1, 0, 1, 1, "CMD 800K, one Native partition"},
    {"HD8", 2, 0, 2, 4, "CMD 1.6M, two 1581 partitions"},
    {"HDN", 2, 0, 1, 1, "CMD 1.6M, one Native partition"},
    {"ED8", 4, 0, 4, 4, "CMD 3.2M, four 1581 partitions (FD-4000 only)"},
    {"EDN", 4, 0, 1, 1, "CMD 3.2M, one Native partition (FD-4000 only)"} };
#define NTYPES ((int)(sizeof TYPES / sizeof *TYPES))

static void usage(FILE *f)
{
    int i;
    fprintf(f,
"Usage: fdformat [OPTION]... --type=TYPE DEVICE NAME[,ID]\n"
"Format a disk in a CMD FD-2000/FD-4000\n"
"\n"
"All data on the disk is erased. If it is already formatted, fdformat asks before.\n"
"\n"
"Options:\n"
"  -h, --help                display this help and exit\n"
"  -V, --version             display version information and exit\n"
"  -@, --adapter=plugin:bus  tell OpenCBM which backend plugin and bus to use\n"
"  -q, --quiet               quiet output, errors only\n"
"  -t, --type=TYPE           disk type (required), see below\n"
"  -y, --yes                 do not ask before formatting\n"
"  -f, --force               do not check the type of the inserted disk\n"
"  -L, --library=PATH        use this opencbm.dll\n"
"\n"
"Types:\n");
    for (i = 0; i < NTYPES; i++) fprintf(f, "  %-4s %s disk: %s\n", TYPES[i].name,
        TYPES[i].kind == 1 ? "DD" : TYPES[i].kind == 2 ? "HD" : "ED", TYPES[i].text);
    fprintf(f, "\nExample:\n  fdformat -t edn 12 \"MY DISK,01\"\n");
}

int main(int argc, char **argv)
{
    static const struct option lo[] = {
        {"help", 0, 0, 'h'}, {"version", 0, 0, 'V'}, {"adapter", 1, 0, '@'}, {"quiet", 0, 0, 'q'},
        {"type", 1, 0, 't'}, {"ask", 0, 0, 'a'}, {"yes", 0, 0, 'y'}, {"force", 0, 0, 'f'}, {"library", 1, 0, 'L'}, {0, 0, 0, 0} };
    const char *dll = NULL, *id; char name[17]; u8 cmd[64]; Part p[32];
    int o, i, type = -1, quiet = 0, force = 0, k, n, f81, len, ok;

    if (argc < 2) { usage(stdout); printf("\nThis is a command line tool. Press Enter to exit ..."); fflush(stdout); getchar(); return 2; }
    while ((o = getopt_long(argc, argv, "hV@:qt:ayfL:", lo, NULL)) != -1) switch (o) {
        case 'h': usage(stdout); return 0;
        case 'V': printf("fdformat %s\n", VERSION); return 0;
        case '@': adapter = optarg; break;
        case 'q': quiet = 1; break;
        case 't':
            for (type = 0; type < NTYPES && _stricmp(optarg, TYPES[type].name); type++) ;
            if (type == NTYPES) die("Unknown type: %s (valid: 81, DD8, DDN, HD8, HDN, ED8, EDN)", optarg);
            break;
        case 'a': break;                /* up to 2.21, now the default */
        case 'y': yes = 1; break;
        case 'f': force = 1; break;
        case 'L': dll = optarg; break;
        default: fprintf(stderr, "Try `fdformat --help' for more information.\n"); return 2;
    }
    if (argc - optind != 2) { fprintf(stderr, "fdformat: wrong number of arguments\nTry `fdformat --help' for more information.\n"); return 2; }
    if (type < 0) die("Please select a disk type with --type (81, DD8, DDN, HD8, HDN, ED8, EDN)");
    dev = (u8)number(argv[optind], 4, 30, "Device number");
    id = strchr(argv[optind + 1], ',');
    len = id ? (int)(id - argv[optind + 1]) : (int)strlen(argv[optind + 1]);
    if (len < 1 || len > 16) die("The disk name must have 1 to 16 characters");
    for (i = 0; i < len; i++) {
        name[i] = (char)toupper((unsigned char)argv[optind + 1][i]);
        if (!isalnum((unsigned char)name[i]) && !strchr(" -", name[i])) die("The disk name may contain only letters, digits, spaces and hyphens");
    }
    name[len] = 0;
    if (id) {
        if (strlen(id + 1) != 2 || !isalnum((unsigned char)id[1]) || !isalnum((unsigned char)id[2])) die("The disk ID must have two letters or digits");
        disk_id[0] = (char)toupper((unsigned char)id[1]); disk_id[1] = (char)toupper((unsigned char)id[2]);
    }
    if (quiet && !freopen("NUL", "w", stdout)) return 2;
    printf("fdformat %s\n", VERSION); fflush(stdout);
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    drive_open(dll);
    k = disk(&f81, p, &n, 1);
    if (!k) printf("The disk is not formatted.\n");
    else {
        printf("Currently on the disk: %s%s\n", f81 ? "1581 format, " : "", kind_name(k)); show(p, n);
        if (k != TYPES[type].kind && !force)
            ntrace = 0, die("Wrong type of disk or wrong format: %s needs %s, but the disk is formatted as %s.\n"
                "Nothing was changed. If the disk itself is the right type, use --force to reformat it.", TYPES[type].name, kind_name(TYPES[type].kind), kind_name(k));
    }
    if (stop || (k && !confirm("ALL DATA on this disk will be lost."))) { printf("Aborted, nothing changed.\n"); finish(1); }
    printf("Formatting as %s (%s) ...\n", TYPES[type].name, TYPES[type].text); fflush(stdout);
    len = new_command(cmd, 0, (const u8 *)name, TYPES[type].name);
    format_command(cmd, len);
    k = disk(&f81, p, &n, 0);
    show(p, n);
    ok = k == TYPES[type].kind && f81 == TYPES[type].is1581 && n == TYPES[type].parts;
    for (i = 0; ok && i < n; i++) ok = p[i].type == TYPES[type].type;
    if (!ok) die("The drive reports success, but the disk does not have the requested format");
    printf("Formatted.\n");
    finish(0);
    return 0;
}
