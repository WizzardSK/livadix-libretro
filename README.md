# Livadix libretro core

[Livadix](https://github.com/md0-code/Livadix), an emulator of 68k and Old World PowerPC Macintoshes and the Bandai Pippin, as a libretro core for RetroArch and other libretro frontends. The core, `livadix_libretro`, runs the **Bandai Pippin** (Apple and Bandai's CD-ROM console) and every Macintosh model Livadix emulates, from the Macintosh 128K to the Power Macintosh G3 and the PowerBook G3, for Macintosh CDs and floppies. The **Quadra 605**, the **Power Macintosh 6100** and the **Power Macintosh G3** have memory and clock options of their own.

This is a fork of [md0-code/Livadix](https://github.com/md0-code/Livadix). The libretro layer is in `libretro/`; the emulator in `src/` is Livadix's, with save states for the Pippin, CHD images, fixes for CDs and a macOS translator added. Livadix's own README, about the standalone program, is [README-Livadix.md](README-Livadix.md).

**Upstream:** Livadix 0.37.28.

## Downloads

The [libretro-latest](https://github.com/WizzardSK/livadix-libretro/releases/tag/libretro-latest) release has the core for Linux (x86_64, aarch64), Windows x86_64, macOS (Apple silicon, Intel) and Android (arm64-v8a, x86_64). Put the file for your system into RetroArch's `cores` folder under its plain name (`livadix_libretro.so`, `.dll` or `.dylib`, on Android `livadix_libretro_android.so`) and `livadix_libretro.info` into `info`. Content can come from anywhere RetroArch opens files, also from a folder picked through Android's storage access (`saf://` paths): the core reads discs, floppies, cue sheets with their tracks, CHDs and `.m3u` playlists through RetroArch's VFS. The ROMs and hard disk images in `system/livadix` stay on plain paths.

## System files

They go in `system/livadix`. The names of the ROMs do not matter, the core knows them by their checksum.

| Machine | File | What it is |
|---|---|---|
| Pippin | `pippin.rom` | Retail ROM, Kinka 1.0 (CRC32 `29F06528`). Starts the discs Apple signed, as the console did. The four chip dumps of MAME's `pippin` set (`341s0251.u1` to `341s0254.u4`), unpacked, work too |
| Pippin | `pippin-dev.rom` | Development ROM (CRC32 `4FF875E6`). Starts any Pippin disc |
| Quadra 605 | `ff7439ee.rom` | Its 1 MB ROM, checksum `FF7439EE` (MAME's `macqd605` set has it) |
| Power Macintosh 6100 | `9feb69b3.rom` | Its 4 MB ROM, checksum `9FEB69B3` (MAME has it under this name) |
| Quadra 605, Power Macintosh 6100 | `macintosh.img` | A raw hard disk image with a System, 7.1.2 to 9.1 (to 8.1 for the Quadra); both machines use the same one |
| Power Macintosh G3 | `78f57389.rom` | Its 4 MB ROM, checksum `78F57389` |
| Power Macintosh G3 | `macintosh-g3.img` | A raw hard disk image with a System, Mac OS 8 to 9.2 |
| Any other model | its ROM | Livadix's `livadix --list-roms` and [the configuration guide](docs/NOTES.md#models) give each model's ROM and checksum; the core names the one it misses. Models with an Egret, Cuda or Power Manager also need that controller's firmware, as for standalone Livadix |
| Any other model | `<model>.img` | A raw hard disk image with a System for that model, named after its key in the Machine option, such as `mac-plus.img` or `power-macintosh-7600.img`; without it the model takes `macintosh.img`. The 128K and 512K have no hard disk |

The Pippin needs one of its two ROMs; Kinka 1.2 and 1.3 are not supported. A hard disk may also be a CHD, `macintosh.chd` or `macintosh-g3.chd`, such as those of MAME's `mac_hdd` list: when there is no `.img`, the core unpacks it into one at the first start. The Macintosh writes to its hard disk image, so what you install stays there for every disc. Keep a copy.

## Content

A CD image: `.cue`, `.chd`, `.bin`, `.iso`, `.toast` or `.cdr`; a floppy image (400K, 800K, 720K or 1.44 MB, raw or DiskCopy 4.2): `.dsk`, `.image`, `.img`, `.dc42`, `.diskcopy` or `.ima`; or an `.m3u` list for titles on more than one disc or floppy. RetroArch's Disc Control menu changes the disc or floppy.

- **Pippin:** the disc starts by itself.
- **Macintosh:** set the core option **Machine** and restart. The Mac starts from its hard disk and the CD or floppy appears on the desktop; open the game from there. **Macintosh (Automatic)** picks the machine for each disc: the G3 for a Mac OS Extended disc (when its ROM and `macintosh-g3.img` are there), the Power Macintosh 6100 when most of the disc's applications are PowerPC-only (a `cfrg` resource and only a small 68k stub), the Quadra 605 when they are 68k or both; installers and utilities (SimpleText, Acrobat Reader) do not count, and a disc that holds only those goes to the 6100 when it carries PowerPC-only software (QuickDraw 3D, the Game Sprockets, OpenGL, shared libraries) or was made in 1997 or later, else to the Quadra 605; a machine whose ROM is missing gives way to the 6100. The log names the pick and the applications it counted. Without a hard disk image only CDs and floppies that hold a System start; a start-up floppy also starts with a hard disk present. The Pippin has no floppy drive, and a PowerBook whose media bay holds the CD-ROM drive takes the floppy drive there for floppy content.

Close or restart Macintosh content from the desktop: the core then has the System shut down first, which takes a few seconds. An open program can stop that with a question, such as the Mac OS Setup Assistant that opens the first time a new Mac OS 9 starts; quit it first.

## Controls

| Pippin | RetroPad | Keyboard, mouse |
|---|---|---|
| Trackball | Left stick | Mouse |
| Left Fire (click) | L | Left button |
| Right Fire | R | Right button, F8 |
| Directional pad | D-pad | Arrow keys |
| Green, red, blue, yellow | A, B, X, Y | F1, F2, F3, F4 |
| Square, circle, diamond | Select, L2, Start | F5, F6, F7 |

| Macintosh | RetroPad | Keyboard, mouse |
|---|---|---|
| Mouse | Left stick | Mouse |
| Mouse button | L | Left button |
| Arrow keys | D-pad | Arrow keys |
| Return, Escape, Command, Space | A, B, X, Y | Enter, Esc, Alt, Space |
| Control, Tab, Option, Enter | R, Select, L2, Start | Ctrl, Tab, Right Alt, keypad Enter |

RetroArch's Game Focus (Scroll Lock by default) keeps its hotkeys from taking the keys.

## Core options

- **System:** Machine (the Pippin, Macintosh (Automatic) and over 100 Macintosh models), Console ROM (automatic, retail, development), Memory of the Pippin (5 to 21 MB; some titles need 9), Start-up Sound, CPU Translator.
- **Macintosh:** Quadra Memory (4 to 36 MB) and Processor Speed (25 to 66 MHz), 6100 Memory (8 to 72 MB) and Processor Speed (60 to 200 MHz), G3 Memory (32 to 256 MB) and Processor Speed (80 to 266 MHz), Other Models' Memory (the model's own, up to 256 MB, or the largest it takes), Fast 68k Code.
- **Input:** Trackball Speed, also the speed of the Macintosh's mouse on the left stick.

All but Trackball Speed apply at the next start. The other models run with their own clock and, unless Other Models' Memory says otherwise, their own memory, as standalone Livadix sets them (on some, such as the LC III, too little for System 7.5); the CPU Translator and Fast 68k Code apply to their PowerPC models. The G3 runs at 120 MHz unless you set more, as the original's 266 MHz take a fast computer.

## Saves

- **Pippin:** saved games live in the console's flash memory, kept in the save folder as `<disc name>.nvram`. The file is written when the content is closed or restarted.
- **Macintosh:** games save to the hard disk image. The Mac's own settings are in `livadix-macintosh.nvram`, `livadix-macintosh-quadra.nvram` and `livadix-macintosh-g3.nvram`, for the other models in `livadix-<model>.nvram`.
- **Save states**, and with them rewind and run-ahead, work on the Pippin only. A state is about 9 MB with 6 MB of memory and belongs to one version of the core, one console ROM and one memory size. It also restores the console's flash memory, so the saved games are those of the moment it was made.

## Status

- **Pippin** (Linux aarch64): Super Marathon plays, the Tamagotchi CD-ROM starts. A Chromebook with a 2.1 GHz ARM processor runs menus at full speed and Marathon's levels at about 40 of 60 frames a second.
- **Quadra 605:** with System 7.5.5 the desktop runs at full speed on the Chromebook; Checkers Deluxe and Solitaire Mania start from their CDs (Linux x86_64).
- **Power Macintosh 6100:** the desktop of System 7.5.5 runs at full speed on the same Chromebook; the Rebel Assault demo starts from its CD (Linux x86_64).
- **Power Macintosh G3** (Linux x86_64): Mac OS 9.2.1 starts and shows the CD. The picture is 800x600 in 16 bits. There is no 3D card, so games that need one do not run.
- The Windows, macOS and Android builds have not been run in a frontend by us yet.
- **Other models** (Linux x86_64, through a test harness, not yet in RetroArch): the Macintosh Plus starts System 3 from a 400K floppy; the Power Macintosh 7100 and the LC III start System 7.5 from `macintosh.img` (the LC III asks for more memory with its own).

## Building

CMake 3.24 or newer, Python 3, Git (CMake fetches libchdr) and a C compiler (GCC on Linux, Visual Studio on Windows, Xcode on macOS, the NDK for Android):

```
cmake -S libretro -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target livadix_libretro
```

GitHub Actions (`.github/workflows/libretro.yml`) builds every platform above on each push to `libretro` and runs Livadix's tests of the PowerPC translator. `.gitlab-ci.yml` is the recipe for libretro's buildbot; `.github/workflows/buildbot-preflight.yml` replays its Linux and Windows jobs.

## License

GPL 3.0 ([LICENSE](LICENSE)), as Livadix; bundled components are in [THIRD_PARTY.md](docs/THIRD_PARTY.md). No Apple ROM or software is included.
