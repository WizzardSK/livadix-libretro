![Livadix](assets/livadix-logo.png)

# Livadix libretro core

This fork of [Livadix](https://github.com/md0-code/Livadix) builds its Bandai
Pippin and its Power Macintosh 6100 as a libretro core, `livadix_libretro`, for RetroArch. The core is in
the `libretro` folder; the emulator itself is Livadix's with save states, CHD
images and a macOS translator added, and its own README follows below.

The core is new. Tested so far on Linux ARM64: Super Marathon plays (menus,
sound, moving about a level), and the Tamagotchi CD-ROM starts. A slow ARM64
Chromebook (Snapdragon-class, 2.1 GHz) runs menus at full speed and Marathon's
levels at about 40 of 60 frames a second. The Power Macintosh runs there at
full speed on the desktop of System 7.5.5, and the Rebel Assault demo starts
from its CD (Linux x86-64). The Windows, macOS and Android builds have not been
run in a frontend yet.

## Using the core

1. **ROM.** Put one of these in `system/livadix`; the file name does not
   matter, the content is checked:

   | File | ROM | CRC32 | Starts |
   |---|---|---|---|
   | `pippin.rom` | Retail, Kinka 1.0 | `29F06528` | Discs signed by Apple, as the console did |
   | `pippin-dev.rom` | Development | `4FF875E6` | Any Pippin disc |

   The retail ROM may also be the four chip dumps of MAME's `pippin` set
   (`341s0251.u1` to `341s0254.u4`), unpacked. Kinka 1.2 and 1.3 are not
   supported.
2. **Disc.** Load a `.cue`, `.chd`, `.bin`, `.iso`, `.toast` or `.cdr` image, or an
   `.m3u` list for titles on more than one disc (Disc Control changes them).
3. **Saved games** live in the console's flash memory, kept in the save folder
   as `<disc name>.nvram`. The file is written when the content is closed or
   restarted, so close it properly.

| Applejack | RetroPad | Keyboard, mouse |
|---|---|---|
| Trackball | Left stick | Mouse |
| Left Fire (click) | L | Left button |
| Right Fire | R | Right button, F8 |
| Directional pad | D-pad | Arrow keys |
| Green, red, blue, yellow | A, B, X, Y | F1, F2, F3, F4 |
| Square, circle, diamond | Select, L2, Start | F5, F6, F7 |

Core options: console ROM, memory (5 to 21 MB; some titles need 9), start-up
sound, CPU translator, trackball speed.

Save states work, and with them rewind and run-ahead. A state is about 9 MB with
6 MB of memory and belongs to one version of the core, one console ROM and one
memory size; it also restores the console's flash memory, so the saved games are
those of the moment it was made.

### Power Macintosh 6100

For Macintosh CDs. Set the core option **Machine** to Power Macintosh 6100 and
put two files in `system/livadix`:

- the 6100's ROM (4 MB, checksum `9FEB69B3`, MAME's `9feb69b3.rom`), under any name;
- `macintosh.img`, a raw hard disk image with a System from 7.1.2 to 9.1. The
  System writes to it, so what you install stays, for every disc. Keep a copy.

The disc appears on the desktop; open the game from there. Without
`macintosh.img` only CDs that hold a System start. Close the content (or
restart it) from the desktop: the core then shuts the System down first, which
can take a few seconds. The options Memory, Processor Speed and Fast 68k Code
are the Macintosh's. It has no save states.

| Macintosh | RetroPad | Keyboard, mouse |
|---|---|---|
| Mouse | Left stick | Mouse |
| Mouse button | L | Left button |
| Arrow keys | D-pad | Arrow keys |
| Return, Escape, Command, Space | A, B, X, Y | Enter, Esc, Alt, Space |
| Control, Tab, Option, Enter | R, Select, L2, Start | Ctrl, Tab, Right Alt, keypad Enter |

### Power Macintosh G3

For Macintosh CDs that need a later system or a faster processor than the
6100 has. Set **Machine** to Power Macintosh G3 and put in `system/livadix`:

- the G3's ROM (4 MB, checksum `78F57389`, MAME's `78f57389.rom`), under any name;
- `macintosh-g3.img`, a raw hard disk image with a System from Mac OS 8 to 9.2.

The rest is as with the 6100, the settings file and the options G3 Memory and
G3 Processor Speed apart. The picture is 800x600 with 16 bits a pixel. There is
no 3D card, so games that need a Rage or Voodoo do not run. The clock is
120 MHz unless you set more: the original's 266 MHz take a fast computer.

Not there: the other Macintosh models, which Livadix's own program runs.

## Building the core

CMake 3.24+, Python 3, Git (CMake fetches libchdr) and a C compiler (GCC on
Linux, Visual Studio on Windows, Xcode on macOS, the NDK for Android):

```
cmake -S libretro -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target livadix_libretro
```

GitHub Actions builds it for Linux (x86-64, ARM64), Windows x86-64, macOS
(Apple silicon, Intel) and Android (arm64-v8a, x86_64) on every push to the `libretro` branch.

---

# Livadix

Livadix emulates 68k and Old World PowerPC Macintoshes, from the Macintosh
128K to the Power Macintosh G3, and the Bandai Pippin. It models their
hardware chip by chip and runs Apple's own ROMs and system software,
unmodified. It runs on Windows and Linux, on x64 and ARM64.

## First start

Extract the release and run `livadix.exe` (Windows) or `./livadix` (Linux). With
nothing else present, Livadix starts its Built-in machine: a small Macintosh
with Livadix's own ROM, whose desktop holds this README and the changelog.
Nothing else is needed for it.

To run a real Macintosh you need two things Livadix does not include:

1. **A ROM dump** of the machine. Put it in the `roms` folder beside the
   program; the file name does not matter. [ROMs](docs/NOTES.md#roms) lists every
   ROM Livadix knows.
2. **A disk image** with its system software: a hard disk image (a bare HFS
   volume or a partitioned disk), a floppy image (raw 400K/720K/800K/1.44M
   or DiskCopy 4.2) or a CD image (`.iso`, `.toast`, `.cdr` or `.bin`/`.cue`).

Then press the **Windows key** (**Super** on Linux) to open the
configuration window: **New** creates a profile, choose its **Model**, add
the disk images under **Storage** and press **Start**. **Save** writes
everything to `livadix.yaml` beside the program; the next start runs the
default profile.

## Supported machines

- **Compact Macs:** 128K, 512K/512Ke, Plus, SE/SE FDHD, SE/30, Classic,
  Classic II, Color Classic and Color Classic II.
- **68k desktops:** Macintosh II, IIx, IIcx, IIci, IIsi, IIfx, IIvx/IIvi;
  LC to LC 630 and their Performas; Macintosh TV; Centris and Quadra 605
  to 950, including the 660AV and 840AV.
- **68k portables:** Macintosh Portable; PowerBook 100 to 190 and 520/540;
  Duo 210 to 280c.
- **Power Macintoshes:** 5200 to 9600, Workgroup Servers 6150, 8150 and
  9150, Twentieth Anniversary Macintosh, Beige G3 (desktop, minitower,
  all-in-one).
- **PowerPC portables:** Duo 2300c, PowerBook 1400c/cs, PowerBook G3 Series
  (Wallstreet and PDQ).
- **Bandai Pippin**, retail and development ROMs.

Each model runs the systems it ran: from System 1 on the 128K to Mac OS
9.2.2 on the G3, and Mac OS X 10.2 on all six G3 models. `livadix --list-models`
lists the 125 models; the [configuration guide](docs/NOTES.md#models)
gives each one's ROM, memory, display and supported systems. What Livadix does
not emulate is in [Limitations](docs/NOTES.md#limitations).

## Features

- Profiles: any number of machines, each with its disks and settings, in
  one `livadix.yaml`; PRAM and clock kept per profile and per startup disk.
- Fast: the 68k and PowerPC code is translated to host code; an optional
  68k accelerator speeds up the 68k code of Power Macintoshes.
- Display: CRT and LCD looks, sharp scaling, full screen; a Livadix display
  card adds resolutions up to 1920x1080 and accelerated drawing.
- Media: hard disks, floppies and CDs with audio tracks; images dropped on
  the window are inserted.
- Ethernet to the Internet through the host (no setup, no administrator
  rights), and host folders shared with the Macintosh as AppleShare volumes.
- Serial ports to host ports, pipes or files; sound output and input.

## Controls

| Action | Keys |
|---|---|
| Capture the mouse / release it | Click in the window / Ctrl+Alt |
| Configuration window | Windows key (Super on Linux) |
| Command / Option | Left Alt / Right Alt |
| Full screen | Alt+Enter |
| Reinsert an ejected disk | Ctrl+Alt+R |
| Programmer's switch: interrupt / reset (68000 Macs) | Ctrl+Alt+F7 / Ctrl+Alt+F8 |

Closing the window shuts the Macintosh down cleanly first; closing it again
quits at once. More keys are in the
[configuration guide](docs/NOTES.md#machine-controls).

## When something does not start

`livadix --inspect` checks a configuration without starting it: which ROM file
each profile uses, what each disk image holds and whether the model runs
its system (a missing System Enabler, too little memory). When a profile
cannot start, Livadix opens the configuration window and says why.

## Documentation

The guides are in the `docs` folder:

- [Notes](docs/NOTES.md):
  - [Configuration](docs/NOTES.md#configuration): every setting, the models,
    the configuration window, networking, file sharing and the command line.
  - [ROMs](docs/NOTES.md#roms): the ROMs and firmware Livadix recognises, with
    their checksums.
  - [Emulated hardware](docs/NOTES.md#emulated-hardware): the processors and
    chips of each machine.
  - [Limitations](docs/NOTES.md#limitations): what is not emulated.
- [Changelog](docs/CHANGELOG.md).

## Building from source

Windows: Visual Studio's C++ tools, CMake 3.24+, Ninja, Python 3 and
PowerShell. `pwsh -File tools/build.ps1` builds (`-Test` also runs the tests);
`pwsh -File tools/build_dist.ps1` makes the release (`-Arch arm64` for
ARM64). SDL is fetched and linked statically.

Linux (Debian 12, WSL included): `tools/build_linux.sh` builds and
packages the x64 program (`--test` also runs the tests), and with `arm64` cross-compiles the ARM64 one;
its header lists the packages it needs. The program needs a 64-bit glibc
system with X11 or Wayland.

## License

GPL 3.0 ([LICENSE](LICENSE)); bundled components in
[THIRD_PARTY.md](docs/THIRD_PARTY.md). No Apple ROM or software is included.
