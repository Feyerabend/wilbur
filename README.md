# A History of the Web

The story of the World Wide Web from 1945 to today, in nine chapters with dates and sources.
Read it at <https://feyerabend.github.io/wilbur/>, or open `www/index.html` in any browser.

<img src="www/then/1996-java.png" width="600" alt="Wilbur showing an invented page of 1996 with three Java applets: a waving headline, a clock and a drawing board">

The pages are written in HTML 3.2, the language of January 1997. The pictures of old pages in the chapters
are invented examples (`www/then/`), drawn by **Wilbur**, a small HTML 3.2 browser in C that comes with the history.

Wilbur is an illustration, not a browser for everyday use. It runs old scripts and applets, and nobody has reviewed
its code for security, so keep it to pages you trust. It runs on macOS, Linux and Windows:

    make app && open Wilbur.app     # read the history in Wilbur (macOS)
    make && ./wilbur [address]      # the same program from the terminal (all three)
    make test                       # checks, needs python3
    make book                       # the history as a book, book/history.pdf (needs python3 and tectonic)
    make wjavac                     # the compiler for Java 1.0
    make java                       # after changing java/lib or an applet: compiles them with wjavac

What it needs to be built:

- macOS: Apple's command line tools.
- Linux: `sudo apt install clang make pkg-config libgtk-3-dev libcurl4-openssl-dev fonts-liberation` on Debian or Ubuntu.
- Windows 10 or later: [MSYS2](https://www.msys2.org), and in its CLANG64 window
  `pacman -S make mingw-w64-clang-x86_64-clang mingw-w64-clang-x86_64-compiler-rt mingw-w64-clang-x86_64-python`.
  The finished `wilbur.exe` runs without MSYS2; keep `www` next to it.

GitHub builds and tests all three after every change. The [latest runs](https://github.com/Feyerabend/wilbur/actions/workflows/build.yml)
hold the finished programs, unsigned, for anyone signed in to GitHub.

- `www/` the history
- `src/` Wilbur. Windows, drawing and pictures are in `plat_mac.c` (AppKit, CoreGraphics), `plat_linux.c` (GTK 3, Cairo, Pango)
  and `plat_win.c` (Win32, GDI+, WinHTTP); `port.h` evens out the smaller differences. Elsewhere `net.c` uses libcurl.
- `java/` the compiler (`java/compiler/`) and the class library for applets (`java/lib/`)
- `tests/` `html32.py` checks `www/` against HTML 3.2 and tests its local links; `run.py [n]` checks the browser and feeds it n damaged pages;
  `java.py [n]` checks the error messages of the compiler and feeds it n damaged programs.

To draw a page without a window: `./wilbur --shot page.png --full www/cern.html`

Wilbur also runs programs in pages as they were around 1996:

- JavaScript (`src/js.c`, `src/dom.c`): the language of Netscape 2, plus arrays and image swapping from Netscape 3.
- Java applets (`src/jvm.c`): a small Java machine with a library written for it, a subset of Java 1.0 (`java/lib/`,
  packed into `src/javalib.bin`). Example applets with source are in `www/applets/`. The machine has no bytecode
  verifier; it checks types while running instead. Applets from old sites may ask for classes that are not there.

Both have limits on time and memory.

`wjavac` compiles Java 1.0, the Java of 1996, to class files of that time (format 45.3); no JDK is needed:

    ./wjavac www/applets/Clock.java     # writes Clock.class next to it; -d and -cp choose other directories

What came later, such as inner classes (Java 1.1) or generics (Java 5), is refused with a message that says when it came.
It knows the classes in `java/lib/` and those next to the program. Real Java runs its class files too.

Style sheets, frames and SVG are left out.

## Licence

MIT, see [LICENSE](LICENSE). It covers the text and pictures of the history too.
