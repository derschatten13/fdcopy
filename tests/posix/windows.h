/* Minimal windows.h replacement to build fdcopy natively for the tests */
#include <stdint.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <strings.h>
#include <string.h>
#include <stdio.h>
#define __cdecl
#define WINAPI
#define TRUE 1
typedef void*HANDLE;typedef void*HMODULE;typedef void*FARPROC;typedef unsigned DWORD;typedef int BOOL;typedef long LONG;
#define MAX_PATH 260
#define INVALID_FILE_ATTRIBUTES 1
#define LOAD_WITH_ALTERED_SEARCH_PATH 8
#define ERROR_BAD_EXE_FORMAT 193
#define GetFullPathNameA(a,n,b,c) (realpath(a,b)?strlen(b):0)
#define GetFileAttributesA(p) (access(p,0)?1:0)
#define SetDllDirectoryA(d)
#define LoadLibraryExA(p,a,b) dlopen(p,RTLD_NOW)
#define GetLastError() 0
#define GetProcAddress dlsym
#define SetConsoleCtrlHandler(a,b) (void)(a)
#define Sleep(m) usleep((m)*100)      /* faster than real time */
#define _stricmp strcasecmp
static DWORD GetTickCount(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000+t.tv_nsec/1000000;}

typedef void*LPVOID;typedef unsigned UINT;
#define ExitProcess(c) _exit(c)
static int CreateThread(void*a,int b,DWORD(*f)(void*),void*p,int c,void*d){pthread_t t;return pthread_create(&t,0,(void*(*)(void*))f,p);}
typedef struct{DWORD dwSize;BOOL bVisible;}CONSOLE_CURSOR_INFO;
#define STD_OUTPUT_HANDLE 0
#define GetStdHandle(x) ((void)(x),(HANDLE)0)
static int cursor_visible = 1;      /* the cursor must be visible again when the program ends */
#define GetConsoleCursorInfo(h,c) ((void)(h),(c)->bVisible=cursor_visible,1)
#define SetConsoleCursorInfo(h,c) ((void)(h),cursor_visible=(c)->bVisible)
__attribute__((destructor)) static void cursor_check(void) { if (!cursor_visible) { fprintf(stderr, "CURSOR HIDDEN AT THE END\n"); abort(); } }
#include <sys/stat.h>
#define CreateDirectoryA(d,x) mkdir(d,0777)
#define _strnicmp strncasecmp
