#!/bin/bash
# Builds the R36S (64-bit ARM) program "x3wrapper". Needs: pip install ziglang, and the SDL2 and GLES2 headers (libsdl2-dev, libgles2-mesa-dev).
# SDL2 is not bundled: the handheld has its own. We link against an empty stand-in with the same names.
set -e; cd "$(dirname "$0")"; T=$(mktemp -d); CC="python3 -m ziglang cc -target aarch64-linux-gnu.2.27 -mcpu=cortex_a35"
SRC="src/main.c src/music.c src/oldskool.c src/groove/engine.c src/groove/evolve.c src/groove/glitch.c src/groove/song.c src/groove/x0x/rx_acid.c src/groove/x0x/rx_math.c"
grep -ohE '\bSDL_[A-Z][A-Za-z_0-9]+\(' src/main.c src/phone.h src/board.h src/music.c | tr -d '(' | sort -u | grep -vE '^SDL_(BUTTON|HAT|INIT|CONTROLLER|CreateThread)' | sed 's/.*/void &(void){}/' > $T/s.c; echo 'void SDL_CreateThread(void){}' >> $T/s.c
mkdir -p $T/SDL2 $T/inc; ln -s "$(sdl2-config --prefix)/include/SDL2" $T/inc/SDL2; ln -s /usr/include/GLES2 /usr/include/KHR $T/inc/; grep -v INTRIN $(find /usr/include -name _real_SDL_config.h | head -1) > $T/SDL2/_real_SDL_config.h
$CC -shared -Wl,-soname,libSDL2-2.0.so.0 -o $T/libSDL2.so $T/s.c
$CC -O3 -ffast-math -fno-sanitize=all -s -D_GNU_SOURCE -I$T -I$T/inc -I$T/inc/SDL2 -DSDL_DISABLE_IMMINTRIN_H -Wno-everything -o x3wrapper $SRC -L$T -lSDL2 -ldl -lm
rm -rf $T; file x3wrapper
