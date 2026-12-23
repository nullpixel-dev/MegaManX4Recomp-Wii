# Mega Man X4 and X5 for the Nintendo Wii

Capcom's Mega Man X4 (1997) and Mega Man X5 (2000), the PlayStation games, running on the Wii as native PowerPC code. Each game's
program is translated from your own disc to C++, and the Wii's GPU draws the picture. They are made for
[Astro Arcade](https://github.com/nullpixel-dev/AstroArcade-MultiSystem-CompFrontEnd-Wii), my multi-system front end.

This is a fork of [mstan's MegaManX4Recomp](https://github.com/mstan/MegaManX4Recomp), the Windows and Linux version with co-op and
netplay. To play on a PC, go there, or to [MegaManX5Recomp](https://github.com/mstan/MegaManX5Recomp) for X5. The Wii ports are separate
code in [`wii-port/`](wii-port), and mstan's code is unchanged; his readme is kept as [README.upstream.md](README.upstream.md).

**No game data is included, and no translated game code. You supply your own discs.**

## Status, 23 December 2026

| Game | On a real Wii | On a computer |
|---|---|---|
| Mega Man X4 | Runs in 240p from a USB stick. The first boss is beaten and the game saves. No frame was late in 26,699: about 4 to 4.5 ms of the 16.7 available in play, 14.3 at worst, in a movie | Every stage entered |
| Mega Man X5 | **Not tried yet** | Boots, plays its movies, saves and loads. Every stage entered |

**[How to build it](wii-port/BUILDING.md)**

## What it does

- The games' code translated ahead of time, found from the discs themselves. X5 loads 59 pieces of its program as it goes, and those with
  code are translated too
- The picture drawn by the Wii's GPU (GX), in 240p for a CRT, 480i or 480p, with no frame skipping
- The movies, voices and music, straight from your disc image
- Saves to a memory card file for each game (`mmx4.mcr`, `mmx5.mcr`, 128 KB)

Co-op, netplay, widescreen and the other mods of the PC versions are **not** in the Wii ports.

## Controls

| | Fire | Jump | Dash | Special | Change weapon | Menu |
|---|---|---|---|---|---|---|
| Classic Controller | Y | B | A | X | L / R | PLUS |
| GameCube pad | B | A | X | Y | L / R | START |
| Wii Remote sideways | 1 | 2 | B | – | A | PLUS |
| Remote + Nunchuk | B | A | Z | C | 1 / 2 | PLUS |

These are for the games' default buttons, which can be changed in their own options. An Astro City Mini pad on USB works too. HOME goes back
to the front end (L + R + START on a GameCube pad).

## Credits

- **Capcom**: Mega Man X4 and X5.
- **[mstan](https://github.com/mstan)** and contributors: [MegaManX4Recomp](https://github.com/mstan/MegaManX4Recomp), the project this is
  forked from, and [MegaManX5Recomp](https://github.com/mstan/MegaManX5Recomp), whose notes on X5's disc and on where it loads its code
  made the X5 port much quicker.
- **[sozud](https://github.com/sozud) and the mmx4 contributors**: the [Mega Man X4 decompilation](https://github.com/sozud/mmx4). Its
  names and sources explained how X4 works and made testing every stage possible.
- **Martin Korth**: the [PSX specifications](https://problemkaputt.de/psx-spx.htm) (nocash PSX), which the PlayStation side is written from.
- **[tmcleroy](https://github.com/tmcleroy)**: [cps2recomp](https://github.com/tmcleroy/cps2recomp), which Astro Arcade is built on.
- **[devkitPro](https://devkitpro.org)**: devkitPPC, libogc, libfat and wiiuse.
- For background: **Michael Sabin** ([the PlayStation STR format](https://github.com/m35/jpsxdec)), **Rodrigo Copetti**
  ([PlayStation architecture](https://www.copetti.org/writings/consoles/playstation/)), the **[PCSX-Redux](https://github.com/grumpycoders/pcsx-redux)**
  team (OpenBIOS) and the **[PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp)** project.

No code from MegaManX4Recomp, MegaManX5Recomp, PSXRecomp, the decompilation or OpenBIOS is used in `wii-port/`. As with the rest of Astro Arcade, the code is 100%
vibecoded, with Claude.

## Licence

`wii-port/` is [GPL-3.0-only](wii-port/LICENSE). mstan's own code and documents are [MIT](LICENSE), and the submodules and other
third-party parts keep [their own licences](THIRD_PARTY_NOTICES.md). Mega Man X4, X5 and their characters belong to Capcom. This is an
unofficial project, not affiliated with Capcom, Sony or Nintendo.
