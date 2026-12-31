# Wilbur - an HTML 3.2 browser, and a Java 1.0 compiler, for macOS, Linux and Windows.
# macOS needs only its command line tools, Linux also the GTK 3 and libcurl headers;
# on Windows this runs in MSYS2 (CLANG64). See README.md.
CC     = clang
CFLAGS = -std=gnu11 -O2 -g -Wall -Wextra
ifeq ($(OS),Windows_NT)
PLAT   = src/plat_win.c win.o
LIBS   = -lgdiplus -lwinhttp -lshlwapi -lcomdlg32 -lshell32 -lole32 -lgdi32 -luser32
LDFLAGS = -Wl,--stack,16777216
GUI    = -mwindows
EXE    = .exe
else ifeq ($(shell uname),Darwin)
PLAT   = src/plat_mac.c
LIBS   = -lcurl -lobjc -framework AppKit -framework CoreGraphics -framework CoreText \
         -framework ImageIO -framework CoreFoundation
else
PLAT   = src/plat_linux.c
CFLAGS += $(shell pkg-config --cflags gtk+-3.0 libcurl)
LIBS   = $(shell pkg-config --libs gtk+-3.0 libcurl) -lm
endif
SRC    = $(filter-out src/plat_%.c,$(wildcard src/*.c)) $(PLAT)
HDR    = src/wilbur.h src/port.h src/javalib.bin
JSRC   = $(wildcard java/compiler/*.c)
JHDR   = java/compiler/jc.h src/port.h src/javalib.bin
DEBUG  = -O1 -fsanitize=address,undefined
APP    = Wilbur.app/Contents

wilbur$(EXE): $(SRC) $(HDR)
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDFLAGS) $(GUI) $(LIBS)

win.o: src/win.rc src/win.manifest
	windres -I src -o $@ $<

app: wilbur                              # macOS
	mkdir -p $(APP)/MacOS $(APP)/Resources
	rm -f $(APP)/MacOS/wilbur     # a new file: macOS stops a signed program that is written over
	cp wilbur $(APP)/MacOS/
	rm -rf $(APP)/Resources/www && cp -R www $(APP)/Resources/
	cp src/Info.plist $(APP)/

debug: $(SRC) $(HDR)
	$(CC) $(CFLAGS) $(DEBUG) -o wilbur-debug$(EXE) $(SRC) $(LDFLAGS) $(LIBS)

# The compiler for Java 1.0
wjavac$(EXE): $(JSRC) $(JHDR)
	$(CC) $(CFLAGS) -o $@ $(JSRC) $(LDFLAGS) -lm

# The Java class library and the example applets, after changing them. The
# library goes into Wilbur and the compiler, so both are built again.
java: wjavac$(EXE)
	./wjavac -lib java/new.bin -cp java/lib `find java/lib -name "*.java" | sort`
	mv java/new.bin src/javalib.bin
	$(MAKE) -W src/javalib.bin wjavac$(EXE) wilbur$(EXE)
	./wjavac www/applets/*.java
	./wjavac tests/applets/*.java
	rm -f tests/applets/Gone.class            # one test needs it to be missing

wjavac-debug$(EXE): $(JSRC) $(JHDR)
	$(CC) $(CFLAGS) $(DEBUG) -o $@ $(JSRC) $(LDFLAGS) -lm

# The history as a book (needs python3 and tectonic)
book:
	python3 book/chapters.py
	cd book && tectonic -X compile history.tex

test: debug wjavac-debug$(EXE)
	python3 tests/html32.py
	python3 tests/run.py
	python3 tests/java.py

clean:
	rm -rf wilbur wilbur-debug wjavac wjavac-debug *.exe win.o *.dSYM Wilbur.app

.PHONY: java app book debug test clean
