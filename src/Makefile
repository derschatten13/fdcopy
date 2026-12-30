CC = x86_64-w64-mingw32-gcc
CFLAGS = -O2 -Wall -Wno-misleading-indentation

fdcopy.exe: fdcopy.c turbo_inc.h
	$(CC) $(CFLAGS) -static -s -o $@ fdcopy.c

# only needed after changing turbo.s; requires cc65 and Python 3
turbo:
	python3 mkturbo.py

clean:
	rm -f fdcopy.exe

.PHONY: turbo clean
