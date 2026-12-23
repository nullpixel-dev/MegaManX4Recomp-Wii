# Mega Man X4 for the Nintendo Wii

Capcom's Mega Man X4 (PlayStation, 1997) running on the Wii as native PowerPC code. The game's program is translated from your own
disc to C++, and the Wii's GPU draws the picture. It is made for
[Astro Arcade](https://github.com/nullpixel-dev/AstroArcade-MultiSystem-CompFrontEnd-Wii), my multi-system front end.

This is a fork of [mstan's MegaManX4Recomp](https://github.com/mstan/MegaManX4Recomp), the Windows and Linux version with co-op and
netplay. If you want to play on a PC, go there. The Wii port is separate code in [`wii-port/`](wii-port), and mstan's code is
unchanged; his readme is kept as [README.upstream.md](README.upstream.md).

**No game data is included, and no translated game code. You supply your own disc.**

> **Status, 23 December 2026:** it runs on a real Wii in 240p from a USB stick. The first boss is beaten and the game saves. Over 26,699
> frames of that session no frame was late: about 4 to 4.5 ms of the 16.7 available in play, 14.3 at worst, in a movie. The later stages
> have only been entered in tests on a computer, not played through on a Wii.

**[How to build it](wii-port/BUILDING.md)**

## What it does

- All the game's code translated ahead of time, with the code found from the disc itself
- The picture drawn by the Wii's GPU (GX), in 240p for a CRT, 480i or 480p, with no frame skipping
- The movies, voices and music, straight from your disc image
- Saves to a memory card file (`mmx4.mcr`, 128 KB)

Co-op, netplay, widescreen and the other mods of the PC version are **not** in the Wii port.

## Controls

| | Fire | Jump | Dash | Special | Change weapon | Menu |
|---|---|---|---|---|---|---|
| Classic Controller | Y | B | A | X | L / R | PLUS |
| GameCube pad | B | A | X | Y | L / R | START |
| Wii Remote sideways | 1 | 2 | B | – | A | PLUS |
| Remote + Nunchuk | B | A | Z | C | 1 / 2 | PLUS |

These are the game's default buttons; they can be changed in its own options. An Astro City Mini pad on USB works too. HOME goes back
to the front end (L + R + START on a GameCube pad).

## Credits

- **Capcom**: Mega Man X4.
- **[mstan](https://github.com/mstan)** and contributors: [MegaManX4Recomp](https://github.com/mstan/MegaManX4Recomp), the project this is
  forked from, and its notes on the disc.
- **[sozud](https://github.com/sozud) and the mmx4 contributors**: the [Mega Man X4 decompilation](https://github.com/sozud/mmx4). Its
  names and sources explained how the game works and made testing every stage possible.
- **Martin Korth**: the [PSX specifications](https://problemkaputt.de/psx-spx.htm) (nocash PSX), which the PlayStation side is written from.
- **[tmcleroy](https://github.com/tmcleroy)**: [cps2recomp](https://github.com/tmcleroy/cps2recomp), which Astro Arcade is built on.
- **[devkitPro](https://devkitpro.org)**: devkitPPC, libogc, libfat and wiiuse.
- For background: **Michael Sabin** ([the PlayStation STR format](https://github.com/m35/jpsxdec)), **Rodrigo Copetti**
  ([PlayStation architecture](https://www.copetti.org/writings/consoles/playstation/)), the **[PCSX-Redux](https://github.com/grumpycoders/pcsx-redux)**
  team (OpenBIOS) and the **[PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp)** project.

No code from PSXRecomp, the decompilation or OpenBIOS is used in `wii-port/`. As with the rest of Astro Arcade, the code is 100%
vibecoded, with Claude.

## Licence

`wii-port/` is [GPL-3.0-only](wii-port/LICENSE). mstan's own code and documents are [MIT](LICENSE), and the submodules and other
third-party parts keep [their own licences](THIRD_PARTY_NOTICES.md). Mega Man X4 and its characters belong to Capcom. This is an
unofficial project, not affiliated with Capcom, Sony or Nintendo.
