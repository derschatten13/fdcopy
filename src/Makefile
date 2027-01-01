CC = x86_64-w64-mingw32-gcc
CFLAGS = -O2 -Wall -Wno-misleading-indentation

all: fdcopy.exe fdformat.exe hdcopy.exe cmdread.exe cmdwrite.exe

fdcopy.exe: fdcopy.c turbo_inc.h
	$(CC) $(CFLAGS) -static -s -o $@ fdcopy.c

fdformat.exe: fdformat.c fdcopy.c turbo_inc.h
	$(CC) $(CFLAGS) -Wno-unused-function -static -s -o $@ fdformat.c

hdcopy.exe: hdcopy.c fdcopy.c turbo_inc.h turbohd_inc.h
	$(CC) $(CFLAGS) -Wno-unused-function -Wno-unused-variable -static -s -o $@ hdcopy.c

cmdread.exe: cmdread.c fdcopy.c turbo_inc.h turbohd_inc.h
	$(CC) $(CFLAGS) -Wno-unused-function -Wno-unused-variable -static -s -o $@ cmdread.c

cmdwrite.exe: cmdwrite.c cmdread.c fdcopy.c turbo_inc.h turbohd_inc.h turbochk_inc.h
	$(CC) $(CFLAGS) -Wno-unused-function -Wno-unused-variable -static -s -o $@ cmdwrite.c

# only needed after changing turbo.s or check.s; requires cc65 and Python 3
turbo:
	python3 mkturbo.py

clean:
	rm -f fdcopy.exe fdformat.exe hdcopy.exe cmdread.exe cmdwrite.exe

.PHONY: all turbo clean
