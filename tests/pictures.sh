#!/bin/sh
# Draws some pages into the folder named, to look at how each system does it.
# With "window" it also opens the real window and takes a picture of the screen.
set -e
mkdir -p "$1"
W=./wilbur
for p in index wilbur demo html; do $W --shot "$1/$p.png" -w 900 -h 700 www/$p.html; done
$W --shot "$1/demo-full.png" --full --scale 2 -w 700 www/demo.html
for p in tests/pages/*.html; do $W --shot "$1/test-$(basename "$p" .html).png" -w 760 -h 560 "$p" > /dev/null; done
$W --shot "$1/applets.png" --full -w 700 www/then/1996-java.html
$W --shot "$1/https.png" -w 900 -h 700 https://feyerabend.github.io/wilbur/mosaic.html     # over the real network
[ "$2" = window ] || exit 0
case $(uname) in
Linux)
    xvfb-run -a -s "-screen 0 1100x850x24" sh -c "
        $W www/index.html & P=\$!; sleep 6; import -window root '$1/window1.png'
        xdotool key ctrl+l; sleep 1; xdotool key ctrl+a; xdotool type \"\$PWD/www/demo.html\"; xdotool key Return
        sleep 4; xdotool mousemove 400 500 click 5 click 5 click 5; sleep 2; import -window root '$1/window2.png'
        xdotool key alt+Left; sleep 3; xdotool key ctrl+plus; sleep 2; import -window root '$1/window3.png'
        kill \$P" ;;
MINGW*|MSYS*|CLANG*)
    powershell -ExecutionPolicy Bypass -File tests/window.ps1 "$(cygpath -w "$1")" ;;
esac
