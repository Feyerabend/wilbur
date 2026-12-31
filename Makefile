# Wilbur - an HTML 3.2 browser, and a Java 1.0 compiler. Needs only the macOS command line tools.
CC     = clang
CFLAGS = -std=gnu11 -O2 -g -Wall -Wextra
LIBS   = -lcurl -lobjc -framework AppKit -framework CoreGraphics -framework CoreText \
         -framework ImageIO -framework CoreFoundation
SRC    = $(wildcard src/*.c)
APP    = Wilbur.app/Contents

wilbur: $(SRC) src/wilbur.h src/javalib.bin
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LIBS)

app: wilbur
	mkdir -p $(APP)/MacOS $(APP)/Resources
	rm -f $(APP)/MacOS/wilbur     # a new file: macOS stops a signed program that is written over
	cp wilbur $(APP)/MacOS/
	rm -rf $(APP)/Resources/www && cp -R www $(APP)/Resources/
	cp src/Info.plist $(APP)/

debug: $(SRC) src/wilbur.h src/javalib.bin
	$(CC) $(CFLAGS) -O1 -fsanitize=address,undefined -o wilbur-debug $(SRC) $(LIBS)

# The compiler for Java 1.0
wjavac: $(wildcard java/compiler/*.c) java/compiler/jc.h src/javalib.bin
	$(CC) $(CFLAGS) -o $@ java/compiler/*.c

# The Java class library and the example applets, after changing them. The
# library goes into Wilbur and the compiler, so both are built again.
java: wjavac
	./wjavac -lib java/new.bin -cp java/lib `find java/lib -name "*.java" | sort`
	mv java/new.bin src/javalib.bin
	$(MAKE) -W src/javalib.bin wjavac wilbur
	./wjavac www/applets/*.java
	./wjavac tests/applets/*.java
	rm -f tests/applets/Gone.class            # one test needs it to be missing

wjavac-debug: $(wildcard java/compiler/*.c) java/compiler/jc.h src/javalib.bin
	$(CC) $(CFLAGS) -O1 -fsanitize=address,undefined -o $@ java/compiler/*.c

# The history as a book (needs python3 and tectonic)
book:
	python3 book/chapters.py
	cd book && tectonic -X compile history.tex

test: debug wjavac-debug
	python3 tests/html32.py
	python3 tests/run.py
	python3 tests/java.py

clean:
	rm -rf wilbur wilbur-debug wjavac wjavac-debug *.dSYM Wilbur.app

.PHONY: java app book debug test clean
