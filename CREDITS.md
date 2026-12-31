# Credits and licences

- **X3 Wrapper**: GPL-3.0-or-later (LICENSE).
- **PCSX-ReARMed** (`core.so` in the download): the PCSX team, notaz, Exophase and others, GNU GPL version 2 or later, unmodified, commit e18c574. Source: https://github.com/libretro/pcsx_rearmed. Built with `make -f Makefile.libretro platform=unix ARCH=arm64 DYNAREC=ari64 BUILTIN_GPU=neon`.
- **GROOVE-36** sound engine (`src/groove`): GPL-3.0-or-later. https://github.com/Znidz/GROOVE-36
  - 303 voice (`src/groove/x0x`) and the models behind the 909 kit: ReplicantX0X by Daniel Rojas Grasset (DanimanX), MIT.
  - CR-78 kit: from oramics/sampled, listed there as public domain.
  - Jungle breaks (`music/kits/JUNGLE BREAKS`): original patterns made for GROOVE-36, played on the AVL Drumkits 1.1 by Glen MacArthur. CC BY-SA 3.0, https://creativecommons.org/licenses/by-sa/3.0/
- Piano, arpeggio, organ, stab, orchestra hit, hoover, choir, siren, 8-bit pulse, Moog and harp (`src/oldskool.c`), and the 8-bit, 808-style, gated, psytrance and tape-studio drums (`src/music.c`): made for X3 Wrapper from simple waves and noise, no samples used.
- `src/libretro.h`: the RetroArch team, MIT.
- Menu lettering: DejaVu Sans Mono Bold, free licence, https://dejavu-fonts.github.io

In the Android version as well:

- **PCSX-ReARMed** with one small change, `patches/pcsx-prims-hook.patch`, that shows each shape to the wrapper before it is drawn.
- **SDL 2.30.10**: Sam Lantinga and others, zlib licence. https://github.com/libsdl-org/SDL
- **7-Zip decoder** (LZMA SDK 24.09): Igor Pavlov, public domain. https://github.com/ip7z/7zip
