# The Wii ports' code (Mega Man X4 and X5)

Start with the [main readme](../README.md) and [how to build it](BUILDING.md).

| Folder | What |
|---|---|
| `games/` | for each game, where its code is and what it loads later |
| `translate.sh`, `tools/` | takes the program off the disc, finds its code and translates it to C++ |
| `runtime/` | what the translated code is written in terms of |
| `machine/` | the PlayStation: BIOS calls, GPU, SPU, CD drive, movies, memory card |
| `wii/` | the Wii front end and the GX drawing |
| `wii/astro/` | shared with Astro Arcade: its data folder, launcher return, MEM2 allocator and USB pad |
| `port/` | the version with no window, and the check against the original instructions |

Everything in this folder is GPL-3.0-only ([LICENSE](LICENSE)).
