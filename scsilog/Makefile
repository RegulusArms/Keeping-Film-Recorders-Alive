# scsilog - SCSI pass-through logger for Windows XP (32-bit), built with mingw-w64
CC_WIN = i686-w64-mingw32-gcc
CFLAGS = -O2 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -march=i686 -std=gnu99

all: build/scsilog.dll build/scsilog-run.exe build/scsilog-appinit.dll build/iotest.exe

build/scsilog.dll: scsilog.c
	@mkdir -p build
	$(CC_WIN) $(CFLAGS) -shared -s -o $@ $<

build/scsilog-appinit.dll: scsilog.c
	@mkdir -p build
	$(CC_WIN) $(CFLAGS) -DAPPINIT -shared -s -o $@ $<

build/scsilog-run.exe: scsilog-run.c
	@mkdir -p build
	$(CC_WIN) $(CFLAGS) -s -static -o $@ $<

build/iotest.exe: iotest.c
	@mkdir -p build
	$(CC_WIN) $(CFLAGS) -s -static -o $@ $<

clean:
	rm -rf build
.PHONY: all clean
