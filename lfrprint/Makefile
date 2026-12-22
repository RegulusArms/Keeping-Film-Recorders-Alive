# KFRA lfrprint/lfrgui - build for Windows XP (32-bit) with mingw-w64, or natively on Linux (simulator only)
# The one version to bump (see CHANGELOG.md); compiled into both programs.
KFRA_VERSION = 0.0.0-alpha.1
CC_WIN = i686-w64-mingw32-gcc
CFLAGS = -DKFRA_VERSION='"$(KFRA_VERSION)"' -O2 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -Wno-misleading-indentation -march=i686 -std=gnu99
CORE = src/lfr_dev.c src/lfr_proto.c src/lfc.c src/packbits.c src/image.c src/lut.c src/filmini.c src/label.c src/cal.c
SRC = src/lfrprint.c $(CORE)
GUISRC = src/lfrgui.c $(CORE)

all: build/lfrprint.exe build/lfrgui.exe build/lfrprint-linux

build/lfrprint.res: src/lfrprint.rc src/kfra.ico
	@mkdir -p build
	i686-w64-mingw32-windres -O coff -o $@ src/lfrprint.rc

build/lfrprint.exe: $(SRC) src/*.h third_party/stb_image.h build/lfrprint.res
	$(CC_WIN) $(CFLAGS) -s -static -o $@ $(SRC) build/lfrprint.res -lm

build/lfrgui.res: src/lfrgui.rc src/lfrgui.manifest src/kfra.ico
	@mkdir -p build
	i686-w64-mingw32-windres -O coff -o $@ src/lfrgui.rc

build/lfrgui.exe: $(GUISRC) src/*.h third_party/stb_image.h build/lfrgui.res
	$(CC_WIN) $(CFLAGS) -s -static -mwindows -o $@ $(GUISRC) build/lfrgui.res -lcomctl32 -lcomdlg32 -lgdi32 -luser32 -lshell32 -lm

build/lfrprint-linux: $(SRC) src/*.h third_party/stb_image.h
	@mkdir -p build
	$(CC) -DKFRA_VERSION='"$(KFRA_VERSION)"' -O2 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -Wno-misleading-indentation -std=gnu99 -o $@ $(SRC) -lm

clean:
	rm -rf build
.PHONY: all clean
