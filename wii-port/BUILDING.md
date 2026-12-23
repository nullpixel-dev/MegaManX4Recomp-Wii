# Building Mega Man X4 and X5 for the Wii

You translate a game from your own disc, build it, and copy it to an SD card or USB stick. The steps are the same for both games: the
examples use `mmx4`, and for X5 it is `mmx5` everywhere. You do **not** need the repository's
submodules (`psxrecomp`, `recomp-ui`); those are for the PC version.

## What you need

- **A Wii with the Homebrew Channel**, and an SD card or USB stick (FAT32) with 600 MB free for each game.
- **Your own disc, US version**, as a `.bin` image:

  | | Size | MD5 |
  |---|---|---|
  | Mega Man X4 (SLUS-00561) | 592,217,136 bytes | `1c425b49bb25c45b3964b2d565dd0ec0` |
  | Mega Man X5 (SLUS-01334) | 582,954,960 bytes | `98c0d278dc4a795a0a7562d950d37cc9` |

  An `.iso` or `.chd` will not work, and neither will a Japanese or European version. The `.cue` is not needed.
- **devkitPPC with the Wii libraries** (step 1), **Python 3** and **git**.

## 1. Install devkitPro

Follow [devkitPro's guide](https://devkitpro.org/wiki/Getting_Started) for your system, then open a new terminal and run:

```
sudo dkp-pacman -S wii-dev
```

- **Mac:** restart the Mac after installing devkitPro and before running this.
- **Windows:** use the devkitPro MSYS terminal (in the Start menu) for everything here, and run `pacman -S wii-dev python git` instead.
- **Linux:** if your system already uses pacman, the command is `sudo pacman -S wii-dev`.

Check it. This should print a folder:

```
echo $DEVKITPPC
```

If it prints nothing, log out and in again, or run `source /etc/profile.d/devkit-env.sh`.

## 2. Get the source

```
git clone https://github.com/nullpixel-dev/MegaManX4Recomp-Wii.git
```

```
cd MegaManX4Recomp-Wii/wii-port
```

Stay in this folder for the rest.

## 3. Translate the game

```
sh translate.sh mmx4 "/path/to/Mega Man X4 (USA).bin"
```

This finds the game's code on the disc and writes it to `gen/` as C++. The last line says how much it found:

| Game | Instructions in all |
|---|---|
| `mmx4` | 225439 |
| `mmx5` | 369330 |

`gen/` and `work/` are made from Capcom's game. Do not share or commit them (git is told to ignore them).

## 4. Build

```
make -j4 -C wii GAME=mmx4
```

The result is `build-mmx4/boot.dol`, about 6.6 MB (X5's is larger).

## 5. Put it on the card or stick

With the card or stick in the computer, give its folder and the full path of your disc image. On a Mac, for a stick called WII:

```
make -C wii GAME=mmx4 install STICK=/Volumes/WII DISC="/path/to/Mega Man X4 (USA).bin"
```

On Windows a drive `E:` is `/e`. After the first time, leave `DISC` out to copy only the program. Or copy by hand:

| File | Where |
|---|---|
| `build-mmx4/boot.dol` | `cps2/games/mmx4.dol` |
| your `.bin` | `cps2/mmx4/mmx4.bin` |

The folder is called `cps2` because Astro Arcade started with Capcom's CPS-2 games.

## 6. Play

- **From Astro Arcade:** choose it from the list. The launcher on GitHub does not list these games yet; that update is still to come.
- **On its own (not tested):** also copy `build-mmx4/boot.dol` to `apps/mmx4/boot.dol` and start it from the Homebrew Channel. HOME
  tries to go back to Astro Arcade; when that is not there it shows a message, and HOME again leaves.

The games write these next to the other games' files in `cps2/`:

| File | What |
|---|---|
| `mmx4.mcr` | the memory card, 128 KB. Back this up to keep your saves |
| `mmx4.log` | what happened, and how long the frames took |

The picture is 240p unless `cps2/cps2.cfg` has a line `video=480i` or `video=480p`.

## When something goes wrong

| You see | Do this |
|---|---|
| `DEVKITPPC is not set` | See step 1 |
| `No translated code` | Do step 3 first |
| `the program SLUS_005.61 is not on this disc` (X5: `SLUS_013.34`), or an error from `disc_exe.py` | The image is another version or format. Check its size and MD5 |
| `gccore.h: No such file` | The Wii libraries are missing: install `wii-dev` |
| "No disc" on the Wii | The `.bin` is not in `cps2/mmx4/` |
| Anything else on the Wii | Open an issue and attach `cps2/mmx4.log` |

## Trying it on a computer

There is a version with no window, to check changes with. It needs only `g++`:

```
sh tools/build_host.sh mmx4 x4
```

```
./x4 "/path/to/Mega Man X4 (USA).bin" --frames 3000 --shots 100 .
```

It writes a picture every 100 frames. `--press 700:S:4` holds START for 4 frames from frame 700 (`U D L R` the directions, `X O Q T` cross,
circle, square and triangle, `S` START). To check the translation, write a checksum of every frame both ways and compare:

```
./x4 DISC.bin --frames 3000 --hashes a.txt
```

```
INTERPRET=gen/mmx4/marks.txt ./x4 DISC.bin --frames 3000 --hashes b.txt
```

```
cmp a.txt b.txt
```

The second runs the PlayStation's instructions one at a time. No output from `cmp` means the two are the same.
