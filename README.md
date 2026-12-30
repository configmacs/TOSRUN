# TOS

**TempleOS as a program for 64-bit Linux.** TOS shows the TempleOS desktop in a window, runs HolyC files from the command line, and makes HolyC programs into executables that run without TOS.

> **This is alpha software.** It is under active development, and anything can change without notice: commands and their options, file formats, the Emacs libraries, and how programs behave. There is no stable version yet, and no promise that the next one works with what this one made. Expect bugs, and keep copies of what matters to you. Read [Alpha: what that means](#alpha-what-that-means) and [Known issues](#known-issues) before you rely on it.

TempleOS is the operating system that Terry A. Davis wrote, with its own language, HolyC. TOS isn't an emulator or a virtual machine: TempleOS's kernel and its HolyC compiler are rewritten in C as a Linux program. Its windows, documents, graphics, demos, games and apps are TempleOS's own HolyC code, compiled at each start.

- **The whole system:** TempleOS 5.03 with its demos, games and apps.
- **HolyC on the command line:** run a file, a line of code, or standard input.
- **Standalone programs:** `tos build` makes a static ELF file. "Hello" has about 100 KB.
- **A fast compiler:** it compiles 1.25 million lines per second, 4.2 times as many as TempleOS's own. Its code is 1.48 times as fast in the mean of [21 programs](#speed-of-the-code).
- **An exact one:** 71,957 of 72,000 random programs give the same results as with TempleOS's compiler. The other 43 are [accounted for](#random-programs).
- **TempleOS's compiler, too:** `Cmp()` builds TempleOS's compiler and kernel [as TempleOS does](#files), byte for byte but for the time in the kernel.
- **Your files:** Linux folders are drives, beside RAM disks and TempleOS's `.ISO.C` files.
- **All CPUs:** each TempleOS CPU is a thread.
- **For scripts:** run without a window, type keys, take screenshots, and control a TOS in the background.
- **A linter:** `tos lint` finds errors in HolyC files with the compiler itself, and doesn't stop at the first.
- **Its pictures:** `tos extract` makes PNGs and GIFs of the sprites in TempleOS's documents and sources.

## Contents

- [Alpha: what that means](#alpha-what-that-means)
- [Quick start](#quick-start)
- [Build](#build)
- [Usage](#usage)
- [Drives](#drives)
- [Checking HolyC files](#checking-holyc-files)
- [Sprites and pictures](#sprites-and-pictures)
- [TOS in Emacs](#tos-in-emacs)
- [The full and the light TempleOS](#the-full-and-the-light-templeos)
- [Patches](#patches)
- [Compatibility](#compatibility)
- [Known issues](#known-issues)
- [Tests](#tests)
- [Development](#development)
- [The HolyC compilers of TOS and TempleOS](#the-holyc-compilers-of-tos-and-templeos)

## Alpha: what that means

- **Nothing is final.** Options, commands, messages, the data that `tos extract` prints, the rules of `tos lint` and the functions of the Emacs libraries can change or go away. Nothing is kept only so that old uses go on working.
- **There are no upgrades.** A new version of TOS uses the C: that is there and brings its patches up to date, but doesn't convert anything else. If a new version doesn't get on with an old C:, the way out is `tos reset`, which carries nothing over: copy your files from the old one, `C.old-DATE`, yourself.
- **Keep copies.** A HolyC program can write to C: and to every folder that you mount, and [nothing holds it back](#security). Work on folders that are in git, or that you have a copy of.
- **It was tested on one computer:** all results in this README are from an Intel Core i5-12450H with Linux 6.12. There are none from other processors or distributions, and [some parts have no tests](#not-covered-by-tests).

## Quick start

In the folder of this repository:

```sh
./build.sh
./tos                          # the TempleOS desktop
./tos -e '"Hello, world!\n";'  # HolyC from the command line
```

The first start installs TempleOS in your home folder, under `~/.local/share/tos`.

## Build

You need a 64-bit x86 Linux, gcc, and the development files of SDL2, libpng and zlib. On Debian and Ubuntu:

```sh
sudo apt install build-essential libsdl2-dev libpng-dev zlib1g-dev
```

Then `./build.sh` makes `./tos`. Sound needs PulseAudio or ALSA when TOS runs.

- Keep `disk/` and `patches/` beside `tos`. For a whole system, put them in `/usr/share/tos`, with `tos` in `/usr/bin`; `/usr` can be another folder, such as `/usr/local`. TOS never writes there. The [libraries for Emacs](#tos-in-emacs) in `lisp/` can be anywhere: those in `/usr/share/emacs/site-lisp` take the `tos` in the `PATH`.
- A `tos` that was built elsewhere needs a glibc at least as new as the one it was built with. For an older system, build it there.
- The folder can be on an NTFS disk, if it is mounted so that programs may run from it (no `noexec`).

## Usage

```text
./tos                         the TempleOS desktop
./tos FILE.HC                 run a HolyC file
./tos -e '"Hello\n";'         run HolyC code
./tos build FILE.HC -o prog   make an executable
./tos help                    the commands; ./tos help COMMAND: its options
```

| Command   | What it does                                                          |
|-----------|-----------------------------------------------------------------------|
| `run`     | the desktop, HolyC files or code; this is the default                 |
| `build`   | makes a HolyC program an executable that runs without TOS             |
| `start`   | starts a TOS in the background and prints its ID                      |
| `send`    | sends code, files, keys and other steps to one that runs              |
| `list`    | shows those that run                                                  |
| `stop`    | ends them                                                             |
| `lint`    | [checks HolyC files](#checking-holyc-files) for errors and warnings   |
| `extract` | gets [sprites, pictures](#sprites-and-pictures) and other data out of files |
| `install` | installs TempleOS in a folder, or as C: if there is none              |
| `reset`   | installs C: again and keeps the old one                               |
| `patches` | lists the [patches](#patches)                                         |
| `help`    | shows the commands, or the options of one                             |

- **The first word** is a command if it is exactly the name of one. A file with such a name needs a path: `tos ./list`. Otherwise it must be a file that exists. After `tos run`, one that Linux doesn't have is looked for on the mounted drives and in TempleOS: `tos run Demo/Print.HC`.
- **Options** come before or after the files. `--` ends them, and `--name=value` is the same as `--name value`.
- **Where TempleOS goes.** The first start installs it as drive C:, in `~/.local/share/tos/C`, or in `$XDG_DATA_HOME/tos/C` if that is set to an absolute path. `--root DIR` puts it in DIR instead, and so does the variable `TOS_ROOT`. DIR must exist.
- **Exit status.** With files or `-e`, TOS ends when the programs do, with status 1 after an exception. Their text goes to standard output, too.
- **Without a display** (neither `DISPLAY` nor `WAYLAND_DISPLAY` is set) TOS runs without a window, as with `--headless`, and doesn't say so.
- **In the background.** `tos start` prints an ID. If TempleOS or the program can't start, it says why instead, and its status is 1. `tos send ID` does something in that TOS: `tos send ID FILE.HC`, `tos send ID --type '{F1}' --screen`. With nothing after the ID it runs HolyC from standard input, line by line. Each TOS that runs has an ID, also one that was started with `tos run`. `tos stop ID` ends it. The log of one in the background is cut when it is larger than 1 MB.
- **Scripted.** `--type` types keys, `--wait` waits, `--shot FILE` writes a PNG of the screen, and `--screen` prints the text on it.
- **In Emacs.** The TempleOS screen can be [in a buffer](#tos-in-emacs).
- **Programs made with `tos build`** keep their files in `~/.local/share/NAME`, their C:, so they can't have the name `tos`.
- **TempleOS's own compiler.** `Cmp()` runs it, from its source on the drive. `Cmp("::/Compiler/Compiler");` builds that compiler. `Load()` loads such `.BIN` files, and `::/Misc/DoDistro.HC` makes a CD that starts. See [Files](#files).

## Drives

| Drive    | What it is                                                             |
|----------|------------------------------------------------------------------------|
| A:       | a RAM disk; it is there once `Mount` has made it                       |
| B:       | a RAM disk; it is always there, and empty at each start                |
| C:       | the installed TempleOS, from which TOS boots: a Linux folder           |
| D: to L: | your own Linux folders: `--mount DIR`, or `--mount E:DIR`              |
| M: to S: | drives in a file, `.ISO.C`: `MountFile` reads one, `RedSeaISO` makes one |

- A: and B: are disks as in TempleOS, with its file system, RedSea, block for block: `Fmt`, `DskChk`, `BlkRead` and `BlkWrite` work, and `Let2BlkDev('B')->RAM_dsk` points to the first byte.
- B: has 64 MB. `--b-size 2G` makes it larger. Linux gives memory only for what is written there, but a disk can't be larger than the memory that is free: `Mount` then throws 'OutMem', and TOS starts without B: and says so.
- Each TOS has its own A: and B:, and both are gone when it ends, and after `Reboot`. To keep something, copy it to C:, or save the whole disk:

  ```c
  CBlkDev *bd=Let2BlkDev('A');
  FileWrite("C:/Tmp/X.BIN",bd->RAM_dsk,(bd->max_blk+1)<<BLK_SIZE_BITS);
  ```

- `Mount` also takes the address of the disk. It can be in low memory from 0x11000 to 0x97000, where `::/Demo/AcctExample/TOS` puts its debug disk, in a block from `MAlloc`, or in a variable. Anywhere else is an error.
- Linux folders have files, but no blocks. `Fmt` and `BlkWrite` are errors there, and neither they nor `Unmount` change anything in the folder.
- A program made with `tos build` has a B: of its own, and an A: with `Mount`. C: is where it keeps its files, and D: the folder that it is started in.

### RAM disks: differences from TempleOS

- They are exactly as large as you say. TempleOS rounds up to the size of a block of its heap.
- `Unmount` gives the memory back, and so does a `Mount` in the place of another disk. `Free(bd->RAM_dsk)` does nothing.
- B: is empty after `Reboot`. In TempleOS it often still has its files.
- What can't be a disk ends in an error or in the exception 'Drv', where TempleOS goes on with it: an address without memory, a boot block that says the disk is larger than it is, a broken directory.
- When there is no room for a larger directory or for a new file's entry, nothing changes. In TempleOS the disk is damaged then.

## Checking HolyC files

`tos lint` looks for errors and warnings in HolyC files. It is TOS's compiler: it reads the files as TempleOS would, but makes no code, runs nothing, and goes on after an error.

```sh
tos lint Game.HC            # a file
tos lint src                # all HolyC files in a folder: .HC, .HH and .PRJ, also as .Z
tos lint --all              # TempleOS's own 512 files, in 2 seconds
tos lint --explain TL418    # what a rule is about; --list-rules shows all of them
```

```text
Game.HC:12:7: warning: 'old_x' is never used [TL317 unused-var]
```

- **An error** is where the compiler would stop, or the program would surely fail. **A warning** is something that compiles, but is probably not meant. **A note** says what could not be checked.
- **What it knows** is all that TempleOS has compiled when it is up, from `C:/StartOS.HC` on. It takes that from the TempleOS that comes with TOS, or from the one that the file is in, or from `--tree DIR`. With `--no-tree` it knows HolyC, but not the names of TempleOS: a name that the file does not define is then a note, and no error.
- **A part of a program** is checked as such: if other files in its folder or above `#include` it, these are read first. Findings are shown for the files you name, and errors also for the files that these include: TempleOS would stop there.
- **Text that `#exe {StreamPrint(...)}` makes** is checked if it can be told without running anything. If not, there is a note, and names that may come from there are no errors.
- **Compiled ahead of time:** `.PRJ` files, and others with `--aot`, are checked as `Cmp()` would compile them: they know nothing of the running system but what they include.
- **Rules** have a number and a name: `--disable unused-var` is `--disable TL317`. A few are off until you `--enable` them. `Option(OPTf_WARN_PAREN,ON);` in a source turns on that one, as in TempleOS.
- **Exit status:** 0, or 1 if there are errors, or 2 if something can't be read or the command is wrong.

## Sprites and pictures

A document or a source of TempleOS can have sprites. They are in *bins*, which follow the text after a zero byte, and `$SP,"<1>",BI=1$` in the text shows bin 1. `tos extract` gets them out of a file. It starts no TempleOS and changes nothing in the file.

```sh
tos extract list Doc.DD.Z                     # the bins in it, as Lisp data
tos extract sprite Doc.DD.Z 3 -o 3.png        # draw bin 3
tos extract all --scale 2 Doc.DD.Z pictures   # draw all: pictures/Doc.DD.Z-3.png ...
tos extract gr Picture.GR -o picture.png      # draw a .GR file
tos extract expand Doc.DD.Z                   # the file itself, expanded
```

- **It draws what TempleOS draws,** pixel for pixel: `tests/extract.py` compares it with `Sprite3()`. Only the shades of a mesh are another pattern. They are random in TempleOS, and here with `--dither random`.
- **A mesh** spins, as in a document, so its picture is a GIF. `--format png` makes a picture of one moment, `--time`. A GIF of more than 16 million pixels gets fewer frames.
- **Exit status:** 0, or 1 if there is nothing to draw, or 2 after an error.
- **For other programs:** `--header` writes a line of Lisp data before the picture, `batch` draws many pictures in one run, and `expand --many` expands many files. How they are asked for is at the head of `source/host/extract.c`.

## TOS in Emacs

The libraries in `lisp/` are for GNU Emacs 31.1 or newer. Each is one file that needs nothing else, and has its options in a customization group of its name. To use one, put the folder on your `load-path`:

```elisp
(add-to-list 'load-path "/path/to/tos/lisp")
(require 'tos-run)
```

They run the `tos` in the folder above them if there is one, or else that in `exec-path`. `tos-run-program` names another; the other libraries have such an option, too.

### TempleOS in a buffer: `tos-run`

`M-x tos-run` starts TempleOS in a buffer, `C-u M-x tos-run` asks for more options of `tos run` first, and `M-x tos-run-attach` shows one that runs already, such as one of `tos start`. When you kill the buffer, a TempleOS that was started for it ends, and one that was there before goes on. Lisp programs start their own command with `tos-run-start`.

| Key       | What it does                                                               |
|-----------|----------------------------------------------------------------------------|
| `C-c C-e` | Emacs keys: all bindings of Emacs work. Again: back to TempleOS            |
| `C-c C-k` | all keys go to TempleOS, but `C-M-e`, which ends that                       |
| `C-c C-j` | TempleOS keys, as at the start: Emacs keeps the keys with Control and Meta that it uses |
| `C-c C-q` | sends the next key to TempleOS, whatever it is                              |
| `C-c C-c` | sends Ctrl-C                                                               |
| `C-c C-w` | the Windows key: TempleOS's menu                                           |
| `C-c C-v` | shows more or less of TempleOS's canvas, as `--view` does                  |

The mode line says who gets the keys, and a click there changes it. The mouse works, too. Evil, God mode, Boon, Meow and Xah Fly Keys go along with these states if you use them.

### Checking HolyC: `tos-lint`

This runs [`tos lint`](#checking-holyc-files). To have each HolyC file checked as you type, put this in your init file:

```elisp
(require 'tos-lint)
(add-hook 'find-file-hook #'tos-lint-flymake-maybe)
```

It is a [Flymake](https://www.gnu.org/software/emacs/manual/html_node/flymake/) backend, so Flymake's commands go to the findings and list them. The file need not be saved. Errors in files that it includes are listed, too. `M-x tos-lint-flymake-mode` turns it on and off in one buffer.

| Command                       | What it checks                                                      |
|-------------------------------|---------------------------------------------------------------------|
| `tos-lint-file`               | the file of the buffer, or one that it asks for                     |
| `tos-lint-directory`          | the HolyC files in a folder                                         |
| `tos-lint-project`            | those of the project                                                |
| `tos-lint-dired-marked-files` | those that are marked in Dired                                      |
| `tos-lint-tree`               | a whole TempleOS: that of TOS, or one that `C-u` asks for           |

These show what they find in a compilation buffer, where `RET` goes to a place. A file of TOS's own TempleOS, or a compressed one, opens as an expanded copy to read. Other keys there:

| Key       | What it does                                                               |
|-----------|----------------------------------------------------------------------------|
| `e`       | explains the rule, with an example. A click on its name does it, too       |
| `d`, `E`  | turn a rule off and on for this session; with `C-u` they can save it       |
| `r`       | lists all rules, to turn them off and on, and to save that for you or for the project |
| `s`, `g`  | show the summary; check again                                              |

`tos-lint-set-tree` chooses another TempleOS to check against, and `tos-lint-toggle-aot`, `-werror` and `-quiet` are for the options of these names. For a project, the choices are kept in its `.dir-locals.el`. If something doesn't work, `M-x tos-lint-doctor` shows what is used and tries it.

### Sprites and pictures: `tos-draw`

This shows what [`tos extract`](#sprites-and-pictures) draws. After `(require 'tos-draw)`, a `.GR` or `.GR.Z` file is shown as a picture when you visit it, and is never written over.

| Command                      | What it does                                                          |
|------------------------------|-----------------------------------------------------------------------|
| `tos-draw-file`              | shows all sprites of a file, `.Z` or not                              |
| `tos-draw-view`              | shows one of the buffer's large: that of the command at point, such as `$SP,"<1>",BI=1$`, or one that it asks for |
| `tos-draw-toggle-animations` | meshes stand still, or spin again                                     |

| Key           | What it does                                                           |
|---------------|------------------------------------------------------------------------|
| `RET`         | in the list: shows the sprite at point large, with its size, origin and what it is made of |
| `n`, `p`      | in the list: to the next and the previous one                          |
| `+`, `=`, `-` | larger, smaller                                                        |
| `w`           | writes a PNG file, or a GIF, in which a mesh spins                     |
| `g`, `q`      | reads the file again; quits                                            |

The options are `tos-draw-scale` (as large as beside TempleOS's text, if you don't set it), `tos-draw-background` and `tos-draw-animate`. In a terminal, Emacs shows no pictures, and the buffers say so.

A mode for TempleOS's documents can draw with this library, too. `tos-draw-render` draws many pictures in one run of the program and remembers them, `tos-draw-image` and `tos-draw-start-animation` show the results, and `tos-draw-buffer-bins`, `tos-draw-file-bins` and `tos-draw-bin-pointer` read the data.

## The full and the light TempleOS

`disk/lite` is TempleOS without its demos, games, apps, Bible and AutoComplete's word lists. `disk/full` has these, and other versions of 4 files. The full TempleOS is both: `disk/lite` with `disk/full` over it.

| Command                      | There is no C: yet            | There is a C:                |
|------------------------------|-------------------------------|------------------------------|
| `tos`                        | installs the full one, boots  | boots                        |
| `tos --light`                | installs the light one, boots | boots what is there          |
| `tos install`                | installs the full one         | leaves it, and says so       |
| `tos install --light`        | installs the light one        | leaves it, and says so       |
| `tos reset`                  | installs the full one         | replaces it with a full one  |
| `tos reset --light`          | installs the light one        | replaces it with a light one |
| `tos install DIR` (`--light`)| installs in DIR, makes no C:  | installs in DIR, C: stays    |

- `tos reset` keeps the old C: beside the new one, as `C.old-DATE`. Nothing is carried over from it, not even Home. It is also the only way from the light one to the full one.
- `tos install DIR` is for other drives. It writes nothing if there are other files where TempleOS's go. `tos --mount DIR --boot D` boots such a drive, or one of your own, and makes no C: unless you add `--light`; one that is there is mounted, too.

## Patches

TOS corrects some bugs in TempleOS itself. The files in `disk/` stay as TempleOS has them; the patches are put on the installed drive, or into the compiler and kernel.

| Patch              | What it corrects                                                        |
|--------------------|-------------------------------------------------------------------------|
| `broken-disk`      | `DskChk()` of a broken RedSea disk writes over the memory in front of its own |
| `budget-first-run` | `Apps/Budget` says "File not found" the first time it runs              |
| `clipped-text`     | characters cut by the left edge of a window are garbled                 |
| `covered-log`      | the text of a covered window grows until memory runs out                |
| `december`         | `LastDayOfMon` of a December                                            |
| `deleted-entry`    | drawing a window can hang when another core allocates memory            |
| `except-code`      | the message of `throw(1)` opens a "Save As" form                        |
| `float-compare`    | F64s are compared by value: -0.0 is 0, a NaN equals nothing; `~(f<g)` is `~0` or `~1` |
| `float-literals`   | `1e2` and `3.14` are the nearest F64, and `1e+5` is a number            |
| `flood-fill`       | `GrFloodFill()` faults when what it draws looks like what it fills      |
| `large-angles`     | `Sin`, `Cos` and `Tan` of 2^63 and more                                 |
| `long-names`       | a file whose path is long damages the memory when a document is made of it |
| `pick3d`           | `Demo/Graphics/Pick3D` faults in one of 900 starts                      |
| `pow`              | `Pow`: the root of a negative number, 0 to a negative power, and infinity |
| `root-dir`         | `__DIR__`, and so `Cd(__DIR__);;`, in a file in a drive's root          |
| `titanium`         | `Apps/Titanium` faults when it draws the last frame of a CIA unit       |

`tos patches` shows them, with the files they change. `--no-patch` leaves all of them out, `--patch A,B` takes only these, and `--skip-patch A,B` all but these.

## Compatibility

TOS aims to behave as TempleOS does, odd behaviour included. How the two compilers differ is described under [Where the results differ](#where-the-results-differ).

### Kept from TempleOS

These look like bugs, but TempleOS does the same:

- Printing character 7 opens the "go to line" form. With `--headless`, the program then waits for an answer that never comes.
- A single `$` in a text file starts a DolDoc command when the file is opened in the editor.
- File masks, as in `Dir("*.TXT")`, tell capital from small letters.
- Thick lines and curves with coordinates near 2^63 go on until Ctrl-Alt-C.
- A program that catches every exception and never yields ends only with Ctrl-Alt-X.
- There can be up to 128 CPUs.
- The CD that `MakeDbgDistro` makes (`::/Demo/AcctExample/TOS/TOSDistro.HC`) stops at "Loading TempleOS": its kernel, with the debug disk in it, is so large that it is loaded over the boot loader. With a disk 8 blocks smaller than `CFG_DBG_DISTRO` says, the CD starts, and A: is there.

### Different on purpose

- An exception that nobody catches ends the task with a report. TempleOS enters the debugger. After a fault, G in the debugger throws 'Fault'.
- **Nobody at the debugger.** Where nobody can type, as with `--headless` or in the background, a fault is only a report, and the program gets the exception 'Fault'. If somebody was there and has gone, the debugger waits 10 seconds, or 60 in the background, and then goes on as with G.
- **Damage is limited.** A program can overwrite the system's memory, as in TempleOS. TOS puts right what it can and ends the program; TempleOS stops sooner or later. Running out of stack is a fault. What an ended program has given to the system, such as a key device or a wall paper, goes on working. This isn't complete: a program can still bring TOS down.
- A `#define` that leads back to itself is the error "Endless #define".
- An assignment to a calculated value, such as `a*b+=c`, is an error ("Invalid lval"). See [Statements and declarations](#statements-and-declarations).
- `PassTrace()` and the options `OPTf_NO_BUILTIN_CONST` and `OPTf_USE_IMM64` have no effect. They are about passes of TempleOS's compiler that TOS's doesn't have. In `Cmp()` they work, and `Trace()` and `Echo()` work everywhere.
- The CPU's alignment check (the AC flag) is ignored: turning it on has no effect.
- [RAM disks](#ram-disks-differences-from-templeos) are safer.
- With the patches, F64s are compared by value: -0.0 equals 0, and a NaN equals nothing.
- A few functions of Adam, TempleOS's HolyC part, are replaced or changed while they are compiled (`source/hc/adam_patch.c`), most of them for the larger canvas. If you edit such a function on your C:, TOS uses its own all the same; or, where it only changes a line that it no longer finds, it says that the change is left out.

### Hardware

TOS is a Linux program in user mode. HolyC code thinks that it runs in ring 0, but it doesn't reach the computer's hardware:

| What                     | In TOS                                                                 |
|--------------------------|------------------------------------------------------------------------|
| Ports                    | the PC speaker and its timer (42h, 43h, 61h), the clock (70h, 71h), and the VGA's palette and planes (3C0h to 3DAh). All others read as FFh, and writing to them does nothing |
| The clock                | can be read, not set: it is Linux's                                    |
| PCI                      | no devices: `PCIReadU32` gives FFFFFFFFh, `PCIClassFind` finds nothing |
| Drives                   | no ATA or CD drives, no FAT32. What installs TempleOS on a disk, or reads or burns a CD (`BootHDIns`, `DVDImageRead`, `DVDImageWrite`), has nothing to work on |
| Memory of devices        | `Mem32DevAlloc` and `Mem64DevAlloc` give NULL. The pages of the local APIC and the IOAPIC are plain memory |
| Interrupts               | `IntEntrySet` works for `INT n` and `MPInt`. No device raises one: a handler for the keyboard's or the timer's is never called |
| Page tables, MSRs, rings | there are no page tables to change; `WRMSR` does nothing and `RDMSR` gives 0; ring 3 is only imitated |
| `BootRAM`                | an error: TOS can't start another kernel                               |
| `Reboot`, Ctrl-Alt-Del   | start TOS again                                                        |
| Network, USB             | none, as in TempleOS                                                   |

- **Address 0 and what follows** is not there: reading through a NULL pointer is a fault. In TempleOS that memory can be read.
- **Data lies above 4 GB,** so an address of it doesn't fit in an I32 or U32. Code, functions and global variables are below 2 GB, as in TempleOS.
- **Interrupts of tasks that don't yield.** Tasks take turns only when they yield, as in TempleOS. Ctrl-Alt-C and Ctrl-Alt-X reach one that doesn't, but if it is in a long function of the kernel, that can take 2 seconds or more.

### Files and text

- **Names.** On Linux folders, a name is looked up as it is written first, and then without regard to capital and small letters. If there are `A.TXT` and `a.TXT`, both are listed, and each is found by its exact name. On RedSea only the exact name counts.
- **Names that TempleOS can't have** are not shown: those of more than 37 characters, with a blank at either end, or with characters such as `?` and `:`. Pipes, devices, and links that lead nowhere are left out, too. So a folder can look empty and not be, and `Del` says that it can't delete it.
- **Characters.** TempleOS has 8-bit characters, much like code page 437, and TOS doesn't convert files: a UTF-8 "é" is two characters there, in texts and in names. What a program prints on standard output is converted to UTF-8.
- **Compressed files.** Files whose names end in `.Z` are compressed by TempleOS, which is how it keeps its own sources. Linux programs can't read them; `tos extract expand` can. `$` and what follows it is DolDoc, TempleOS's document format, and other editors show it as it is.
- **Links** are followed, also out of the mounted folder. `DelTree` removes a link and leaves alone what it leads to.
- **Writing** goes right into the file. If TOS is killed in the middle of it, the file is cut short. A date is kept to the second.
- **Attributes** are not stored. A file is read-only if nobody has the right to write to it in Linux.
- **No blocks.** `DskChk` of a Linux folder reads each file instead, `DrvView` has nothing to show, and `DrvUnused` gives the free space of the Linux disk.
- **C: is shared** by all TOS that run. Two that write the same file don't notice each other: the last one wins.

### Screen, keyboard and sound

- **The canvas is larger than the screen.** What a program draws outside of 640x480 is kept, up to 32,768 pixels from the origin, and `--view` shows it. Programs that count on being cut off at the edge can look different with a larger view. What is outside is lost when there is no memory for it, and TOS says so once.
- **An American keyboard.** TempleOS knows no other. The window goes by the place of a key, whatever layout your desktop has. In Emacs, and with `--type`, it goes by the character, and only those of ASCII can be typed.
- **Your desktop comes first.** It keeps the keys that it uses itself, such as Alt-Tab, and often some with Ctrl-Alt. Send these with `tos send ID --type '{CTRL+ALT+x}'`.
- **Closing the window ends TOS at once,** like switching the computer off: what you haven't saved is lost. One of `tos start` goes on without its window.
- **The clipboard** is TempleOS's own. It has no connection to that of the desktop.
- **Sound** is one square wave, that of the PC speaker. If there is neither PulseAudio nor ALSA, TOS is silent.

## Known issues

### To be fixed

- **`RegPoly()`** leaves one side out with 11, 15, 22 or 30 sides, and with some more than 30. See [Deviations of TOS's own](#deviations-of-toss-own).
- **Several TOS that start at the same time** share C:. At its start each reads all text files there, and TempleOS's `ACInit` doesn't check that a file it has listed still exists. If another TOS deletes it in that moment, the start stops with a page fault in `ACSingleFileAdd`. With G in the debugger it goes on.
- **Little memory.** When memory runs out inside a C function, or a task is killed there, a few small blocks can stay allocated until the task ends.
- **`DrvRep`** calls Linux folders RedSea drives on ATA disks, with block numbers that mean nothing.
- **`tos build`:** `::/Demo/Games/TreeCheckers.HC` can't be made into a program, as it asks for the board's size while it is compiled. The hot keys Ctrl-Alt-S, G, A and B are missing.
- **`tos lint`** has false alarms in rare cases. Without a TempleOS to check against (`--no-tree`), it finds errors in a few of TempleOS's own files that are none, such as `Adam/DolDoc/DocHighlight.HC`.

### Security

**TOS is no sandbox.** Its drives look like all there is, but a HolyC program is machine code that runs with your rights: with `asm` it can do whatever you can do on your computer. That is so in `tos FILE.HC`, in `tos build` (a source can run code while it is compiled, with `#exe`), and in the programs that this makes. Run only what you trust.

- `tos lint` and `tos extract` don't run anything that is in the files.
- Other users, but for root, can't get at a TOS in the background. But every program that runs as you can send it code.

### Not covered by tests

- The window, the keyboard, the mouse and the sound on a real desktop. The automated tests run without a screen.
- TempleOS itself. What TOS should do was compared with it in QEMU, but that needs a disk image, so the tests in `tests/qemu.py` and `tests/aot.py -i` are not part of a normal run, and were not run for this version.

### What the system must allow

- **Memory that is writable and executable.** TempleOS needs it. Where a security policy forbids that, TOS ends and says so.
- **Address space.** TOS reserves far more than it uses: tools show some 70 GB of virtual memory, but the desktop takes about 80 MB. With `ulimit -v` of 4 GB or less, what is drawn outside the screen isn't kept; with 500 MB, TOS doesn't start.
- **Memory.** Under a limit for data (`ulimit -d`) of less than about 450 MB, TOS often doesn't start, and says so. A program that wants more memory than Linux has free gets 'OutMem'.
- **Processor time.** The desktop is drawn all the time, so TOS is never quite idle: without a window it took about a tenth of one core.
- **Processors.** TOS uses one thread for each, up to 128. `--cpus` sets another number.

### In programs made with `tos build`

- There is no assembler and no unassembler. `asm` in code that is compiled while the program runs is an error, and `U()` and `Uf()` don't work, so `::/Demo/Lectures/NegDisp.HC` stops there. `asm` in the program's own source is fine.
- `Cmp()` and `Load()` work only in `#exe{}`, while the program is made.
- What the compiler must know is settled when the program is made: `#exe`, the sizes of arrays, `case` values. The rest happens when it runs.
- TempleOS's tools for its user, such as the file manager, AutoComplete and the sprite editor, are in a program only if it uses them itself. Otherwise their keys do nothing.
- A window needs an X server; under Wayland that is Xwayland. Without `DISPLAY` a program that draws says so and goes on without a window. Sound needs `pacat` or `aplay`.
- `tos build` needs its own symbol table: a `tos` that was stripped completely can't do it. See [Making a package](#making-a-package).

### In `tos lint`, `tos extract` and Emacs

- **`tos lint --all`** finds 97 errors and 23 warnings in TempleOS. These are faults of its files, or files that are not meant to be compiled alone.
- **`tos lint` runs nothing,** so it can't tell what depends on the time or on input, and an empty result doesn't mean that a program works.
- **`tos extract`** cuts a picture off 2,048 pixels around its origin and stops after 128 million pixels, unless you give `--max-size` and `--max-work`.
- **In Emacs, held keys.** Emacs doesn't tell when a key is let go. `tos-run` asks the X server; under Wayland that works only while a window of Xwayland has the focus. Where it can't, a key counts as held as long as it repeats, which games notice.

## Tests

The tests need Python 3.

| Command                             | What it tests                                                 |
|-------------------------------------|---------------------------------------------------------------|
| `python3 tests/run.py -j 6`         | the HolyC tests: 135                                          |
| `python3 tests/cli.py -j 6`         | command line, drives, instances, Emacs: 63                    |
| `python3 tests/lint.py`             | `tos lint`: 17; a case for each rule is in `tests/lint`       |
| `python3 tests/extract.py`          | `tos extract`: 12, one of them against TempleOS's `Sprite3()` |
| `python3 tests/ossuite.py -j 8`     | TempleOS's own test suite: 155 steps                          |
| `python3 tests/demos.py -j 8 -s 3`  | every demo, game and app: 163 programs                        |
| `python3 tests/nomem.py -j 8`       | each memory allocation fails once: 42 operations              |
| `python3 tests/aot.py`              | TempleOS's compiler builds TempleOS: is each byte right?      |
| `python3 tests/chaos.py 9660`       | random calls of functions with nonsense                       |
| `python3 tests/fuzz/fuzz.py 2000 60`| random programs: TOS's compiler against TempleOS's            |
| `python3 tests/fuzz/fuzz.py -k`     | kernel functions against TempleOS's                           |

All of them passed on 30 December 2026. Each says at its head how to use it.

- **Drives.** The tests put their drives in `$TMPDIR` or `/tmp`, the last three in `build/`, and leave your C: alone. They need 300 MB. If they can't install TempleOS, `/tmp` is full: set `TMPDIR` to a folder with more room.
- **Time.** `run.py` and `cli.py` side by side take 40 s, `lint.py` 8 s, `extract.py` 15 s, `ossuite.py` and `demos.py` 45 s each, `nomem.py` 90 s, `chaos.py` and `fuzz.py` 35 s each, `fuzz.py -k` 7 s and `aot.py` 3 s. Run `demos.py` alone: beside others its programs run out of time. The two runs of `fuzz.py` use the same drives, so do one after the other.
- **Memory.** With little free memory, tests fail for no fault of TOS. Use a smaller `-j`.
- **One test:** `tests/run.py -v tests/X.HC`, or `tests/cli.py -v NAME`. The head of `tests/run.py` explains the `//` lines at the start of a test.
- **TempleOS itself.** `tests/qemu.py FILE.HC` runs a program there, in QEMU. It needs a disk image with TempleOS, whose name you give with `-i` or in the variable `TEMPLEOS_IMG`. With `-i`, `tests/aot.py` compares with that TempleOS, and starts the CD that `DoDistro` made in TOS.

`fuzz.py -k` shows known differences: Math 2 (NaNs), UnAsm 6 (TOS knows SSE2: the MOVD, ANDPS and UCOMISD that TempleOS does not), and Scan 59616 (TOS's `Str2ColorU32` leaves its text as it is). `fuzz.py -g 1` to `-g 5` make programs of other kinds. About 1 of 1,700 differs, for one of the [known reasons](#faults-of-templeos-that-tos-corrects); `fuzz.py -r` makes it short.

## Development

### Where things are

| Folder                     | What is in it                                                    |
|----------------------------|------------------------------------------------------------------|
| `source/hc`                | the HolyC compiler                                               |
| `source/kernel`            | TempleOS's kernel in C                                           |
| `source/host`              | the Linux side: options, installing, window, sound, `tos build`, `tos lint`, `tos extract` |
| `source/rt`                | the runtime in programs of `tos build`, with a small libc        |
| `source/gen`               | made by `tools/hh2c.py` and `tools/font2c.py`; don't edit it     |
| `disk/lite`, `disk/full`   | TempleOS's files, byte for byte; don't edit them                 |
| `patches`                  | corrections of TempleOS's HolyC files, made with `tools/mkpatch.py` |
| `demo`                     | HolyC programs to try                                            |
| `lisp`                     | [libraries for Emacs](#tos-in-emacs)                             |
| `tests`, `tools`           | tests, and scripts for development                               |

- **Compiler:** `lex.c`; `prs_exp.c` (expressions; a long comment has TempleOS's typing rules); `prs_stmt.c`; `regs.c` (which variables get registers); `flow.c` (the order of the steps: jumps, and what nothing gets to); `gen.c`, `emit.c` and `emit.h` (machine code); `asm.c`; `exe.c` (runs code, and the thunks through which HolyC calls C); `obj.c` (notes for `tos build`); `module.c` (`Cmp()` and `Load()`: TempleOS's own compiler, which this one compiles); `check.c` (the rules of `tos lint`).
- **Kernel:** `mem.c` (heaps, and the memory of RAM disks), `sched.c` (tasks, stacks), `irq.c` (interrupts, by signals), `except.c`, `crash.c` (faults), `kdbg.c` (debugger), `mend.c` and `left.c` (damaged tasks, and what ended ones leave), `file.c` (drives and files; most drives are Linux folders), `redsea.c` (RAM disks, drives in a file, and CDs), `compress.c`, `print.c`, `uasm.c`, `vgamem.c`, `arch.S`.
- **Host:** `opts.c` (the command line: each option with the commands that take it) and `help.c` (its texts), `install.c` (makes C: and other drives, patches; `built_in[]` has the small patches made in C), `video.c` and `vga.c` (window, screen), `sound.c`, `link.c` (`tos build`), `remote.c` (`tos start`, `send`, `list` and `stop`), `lint.c` (`tos lint`: which files, and in what order), `extract.c` (`tos extract`) with `sprite.c` (what a sprite is made of), `draw.c` (TempleOS's drawing functions in C) and `image.c` (PNG, GIF, `.GR`).
- **Runtime:** most of `kernel/` and `hc/` is compiled a second time for it, with `-DTOS_RT`.

Each TempleOS CPU is a thread, and its tasks take turns when they yield. Windows, documents and graphics are TempleOS's own HolyC code, compiled at each start by TOS's compiler, so a compiler bug shows in the system itself.

### Working on it

- `tools/zfile.py FILE.Z` prints one of TempleOS's compressed sources (the character 0x1F is a blank in them).
- If `./build.sh` doesn't end with "built ./tos", `./tos` is still the old one. A new header must be added to `HDRS` in `build.sh`.
- To run a program by hand without touching your C:, use `./tos --headless --quit 10 --root DIR FILE.HC`, with DIR an empty folder. Without `--root`, `tos build` and `tos -e` start C:, too.
- If TOS hangs, `kill -QUIT PID` prints where each CPU and task is.
- Check a suspicion before you correct it: many differences from TempleOS are its own faults. `tests/qemu.py` asks TempleOS itself, and `tests/fuzz/fuzz.py -f FILE.HC [FUNCTION]` shows what its compiler does.
- Each correction gets a test in `tests/` that fails without it.
- `tos lint` is the compiler with `lint_on` set. A `LexExcept()` ends the statement there, and has the number TL499 or TL902; with `ERR()` or `SOFT()` (`check.h`) it gets a rule of its own. New rules go into the table in `check.c`, with a case in `tests/lint`.
- A patch is for a fault in TempleOS's files. If the fault is TOS's, change TOS. When a patch is removed, the next start puts the original file back.
- After a change in the compiler, run `tests/aot.py`: TempleOS's compiler, compiled by TOS's, must still make the same bytes. After a change in how code is generated, `tests/DbgStep.HC` and `tests/UAsm.HC` need new addresses.
- No file may have a name that Windows keeps for itself, such as `con.c`, `aux.h` or `nul.*`: these can't be made on an NTFS disk.

### Rules of the C code

- Exceptions jump out of C code. `MAlloc`, `StrNew`, `MStrPrint` and others throw 'OutMem', and a break can come at any `IRQ_POLL()`. C spin locks and semaphores stay locked then: while you hold one, allocate nothing and call nothing that throws.
- Never free first and allocate after: `renew(&x->p, StrNew(...))` in `tos.h`.
- `KTRY`/`KCATCH`/`KEND` (`tos.h`): locals that change inside must be volatile. They can't be used before there are tasks.
- Lock order: heap lock, then region lock; `stk_guards_lock`, then region lock.
- The lock of a drive (`LOCKED()` in `redsea.c`) is another kind, `DrvLock()` of TempleOS: an exception, a break and the end of the task give it back, so there it is fine to allocate. What changes a RAM disk is in `CHANGES()`: a break waits until it is done. Loops there call `poll()`, so that a kill waits, too.
- A program can write anything to a RAM disk and to its `CDrv` and `CBlkDev`. Check each block number where it is used, and copy a block before you go by what is in it.
- Long C loops call `IRQ_POLL()` where an exception does no harm. C functions that call themselves start with `STK_MORE` (`kernel.h`), in the compiler with `DEEP`.
- Reports and exceptions walk the RBP frames, so every function keeps one.
- HolyC functions keep RBP, RSI, RDI and R10 to R15; the caller pushes the arguments, the callee takes them off. C is called through a thunk. `SysTry()` and `SysUntry()` keep R9, too: code from TempleOS's compiler counts on that.
- `tos build` takes in a C function when something refers to it. A weak reference is not enough: use `RT_NEED(name)`.
- `x/2^n` rounds down in HolyC (a shift) and `x%2^n` is an AND; C truncates. `I64_MAX` in `source/gen/tos.h` is unsigned: cast it.
- `Free()` leaves what is in a block as it is. TempleOS's compiler reads some of what it has freed, and works because nobody has changed that yet.

### Writing HolyC tests

- `arr(U8 *)` reads what is in the array; `(&arr[0])(U8 *)` is its address.
- There is no `?:`, no `continue`, no macro with arguments, and `for` needs a condition (`TRUE`). Local arrays can't have initializers.
- `reg` and `noreg` are for one name: in `I64 noreg a,b;` b may get a register.
- A test that says "as in TempleOS" should give the same with `tests/qemu.py`. Globals aren't 0 at the start there: write `I64 all=0;`.
- `&` and `^` bind tighter than `+` and comparisons, `<<` and `>>` tighter than `*`.
- `switch [x]` has no range check. The larger of two F64s is `Max()`, not `MaxF64()`.
- `Break` takes no argument; to break task t: `t->rip=&Break;`
- `Kill(t,FALSE)` doesn't wait. A spawned task doesn't see the program's own functions by name.
- Only files with two dots whose names end in `.Z` are compressed. `FileFind()` wants the exact name, such as `StartOS.HC.Z`.
- Write files on B:. For a Linux folder say `//folder: D`. C: is for all tests that run at the same time.

### Making a package

1. Run `./build.sh`.
2. Copy the files that are in git, and add `tos`.
3. Run `strip -g --keep-file-symbols` on that copy of `tos`. Its debug information has the path of the build folder in it, but `tos build` needs the names of the source files.
4. Pack it, unpack it somewhere else, and run `tests/run.py` and `tests/cli.py` there.

## The HolyC compilers of TOS and TempleOS

TempleOS's compiler is written in HolyC, is part of the operating system and compiles itself. TOS's is written in C, is part of a Linux program and is compiled by gcc. Both turn the same language into x86-64 machine code, one function or statement at a time, while the source is being read.

TOS's compiler is partly a translation and partly new. The lexer, the assembler, the symbol tables and the messages are TempleOS's, carried over to C. The middle and the back are new: trees instead of a list of instructions for a stack machine, three short passes instead of eleven or more, SSE2 instead of the x87.

TOS also runs TempleOS's compiler itself. Its `Cmp()` is that one, compiled from the source on the drive, and makes the same files as in TempleOS, byte for byte ([Files](#files)).

Measured on one computer (details under [Measurements](#measurements)):

| What                    | Result                                                         |
|-------------------------|----------------------------------------------------------------|
| Speed of compiling      | TOS is 4.2 times as fast: 1.25 against 0.30 million lines/s    |
| Size of the code        | TOS's is 4 % smaller (270 functions)                           |
| Speed of the code, F64  | TOS's is 1.35 to 6.4 times as fast                             |
| Speed of the code, I64  | 0.96 to 1.41 times as fast; divisions by constants 4.5 times   |
| a `switch` in a loop    | 0.9 to 1.4 times the speed                                     |
| 72,000 random programs  | all accepted by TOS; 43 give other results than in TempleOS    |
| ... why these 43 differ | 39 faults of TempleOS, 4 last bits of F64s, no fault of TOS    |

What matters in use:

- **Output.** Both write modules (`.BIN`) and so can build TempleOS: TOS with TempleOS's own compiler. Only TOS's makes Linux executables.
- **Insight.** `Trace()` and `Echo()` show the machine code and the source while a function compiles, in both. Only TempleOS's shows the intermediate code after each pass.
- **Behaviour.** TOS copies TempleOS's rules for types and for the order of evaluation, odd ones included. Where TempleOS's code loses data or faults, TOS's calculates the right value: [Faults of TempleOS that TOS corrects](#faults-of-templeos-that-tos-corrects).

### Basis of the comparison

|             | TempleOS                                | TOS                                    |
|-------------|-----------------------------------------|----------------------------------------|
| Version     | 5.03, as in `disk/lite`                 | as in this repository                  |
| Source      | `Compiler/`: 31 `.HC` and 2 `.HH` files | `source/hc/`: 13 `.c` and 5 `.h` files |
| Lines       | 18,634                                  | 14,525                                 |
| Bytes       | 497,789                                 | 531,775                                |
| Written in  | HolyC, with inline assembly             | C (gnu11)                              |
| Compiled by | itself                                  | gcc, `-O2`                             |

`check.c` and `check.h`, the rules of `tos lint` with 2,051 lines, are not counted, here and below.

How the facts were found:

- The structure comes from reading both sources. Names of files and functions are given so that it can be looked up.
- What a compiler makes of a piece of HolyC was tried, not inferred. TempleOS's own compiler can run as a program in TOS. `tests/fuzz` uses that, and so did this comparison. The code it generates runs in the same process as TOS's. `python3 tests/fuzz/fuzz.py -f FILE.HC [FUNCTION]` shows, for any file, what both compilers print and the machine code of a function.
- TOS ran with `--no-patch`, unless the text says otherwise. Its default patches change some F64 comparisons and number literals.
- In this set-up TOS's compiler compiles TempleOS's, so a fault of the first could hide in the second. As a check, TempleOS's compiler was also compiled by itself. That one makes code of the same length for 269 of its 270 functions. The other function has one `PUSH R9` and `POP R9` more, around the call of a function that a different compiler had made (see [Calls](#calls)).
- TempleOS itself was asked, too. `tests/qemu.py` runs a program there, in QEMU, and shows what it prints. The differences below and the tests that hold TempleOS's results were checked like this.
- The times for TempleOS's compiler were measured in TOS. They include the memory management of TOS's kernel, not of TempleOS's.

The test machine has an Intel Core i5-12450H and Linux 6.12. Time was measured on its performance cores.

### At a glance

|                        | TempleOS                                | TOS                                            |
|------------------------|-----------------------------------------|------------------------------------------------|
| Runs                   | in ring 0, in the system                | in user mode, in a Linux process               |
| Compiles               | just in time, and modules ahead of time | just in time; modules with TempleOS's compiler |
| Output file            | `.BIN`, for TempleOS's `Load()`         | static ELF (`tos build`); `.BIN`               |
| Expression parser      | state machine with two stacks           | recursive, climbs precedences                  |
| Intermediate form      | list of `CIntermediateCode`, postfix    | trees of `Node`, in a list of `Step`           |
| ... kinds of it        | 185                                     | 31 and 12                                      |
| ... size of one        | 232 bytes                               | 192 and 72 bytes                               |
| ... memory for it      | `MAlloc()` and `Free()` for each        | blocks, freed in one go                        |
| Passes after parsing   | 6, then 5 or more that make the code    | 3, then jumps are shortened                    |
| Variables in registers | up to 8, by number of mentions          | the same, if they are used enough              |
| ... F64 variables      | only with `reg`                         | up to 8 more, in XMM8 to XMM15                 |
| Values in registers    | RAX, R8, R9                             | RAX, RBX, R8, R9, XMM0 to XMM7                 |
| F64                    | x87, 80 bits in between                 | SSE2, 64 bits; x87 for `Sin()` etc.            |
| Assembler's tables     | `OpCodes.DD`                            | the same file                                  |
| Jumps to jumps         | shortened                               | shortened                                      |
| Inlining and the like  | none                                    | none                                           |
| Shows its work         | `PassTrace()`, `Trace()`, `Echo()`      | `Trace()`, `Echo()`                            |

### From source to machine code

```text
 TempleOS                                       TOS

 source                                         source
   | Lex()                                        | lex.c
 tokens                                         tokens
   | PrsStmt, PrsVar, PrsExp                      | prs_stmt.c
   |                                              | prs_exp.c: types, constants, shifts
 list of intermediate codes                     list of steps, with expression trees
   | OptPass012, twice: types, constants          | regs.c: registers for variables
   | OptPass3: registers for variables            | flow.c: jumps, dead code
   | OptPass4: dead code, addresses               | gen.c:  machine code
   | OptPass5: operands merged                  bytes, labels, fields to fill in
   | OptPass6: registers for values               | emit.c: short jumps, addresses
 the same list, much shorter                    code heap
   | OptPass789A, 5 times or more                 | obj.c, link.c: only for tos build
 code heap, or a .BIN file                      ELF file
```

`COCCompile()` in `PrsLib.HC` drives TempleOS's passes. It calls `OptPass789A()` three times to find out how long the code is, repeats that until it gets no shorter, and calls it once more to write the code.

The same work, side by side:

| Task             | TempleOS                                  |      Lines | TOS                                                          |      Lines |
|------------------|-------------------------------------------|-----------:|--------------------------------------------------------------|-----------:|
| Lexer            | `Lex`, `LexLib`                           |      1,470 | `lex.c`                                                      |      1,809 |
| Parser           | `PrsStmt`, `PrsVar`, `PrsExp`, `PrsLib`   |      3,444 | `prs_stmt.c`, `prs_exp.c`, `types.c`                         |      4,156 |
| Optimiser        | `OptPass012` to `OptPass6`, `OptLib`      |      3,439 | `regs.c`, `flow.c`; the rest is in the parser and in `gen.c` |        515 |
| Machine code     | `OptPass789A`, `Back*`, `Templates`       |      5,758 | `gen.c`, `emit.c`                                            |      3,415 |
| Assembler        | `Asm*`                                    |      1,715 | `asm.c`                                                      |      1,731 |
| Unassembler      | `UAsm`                                    |        682 | `kernel/uasm.c` (598 lines, not counted here)                |            |
| Driver, messages | `CMain`, `CMisc`, `CInit`, `CExcept`, ... |      2,126 | `exe.c`                                                      |      1,267 |
| For `Cmp()`      |                                           |            | `module.c`                                                   |        607 |
| For `tos build`  |                                           |            | `obj.c`                                                      |        552 |
| Changes to Adam  |                                           |            | `adam_patch.c`                                               |        473 |
| **Total**        |                                           | **18,634** |                                                              | **14,525** |

Headers are counted with the files they belong to. The front ends are alike, since one is modelled on the other; TOS's is larger, partly for what `tos lint` needs. The difference is in the middle and the back: 9,197 lines against 3,930. The linker for `tos build` is another 1,899 lines in `source/host`.

### Front end

#### Lexer

`lex.c` is a translation of `Lex.HC` and `LexLib.HC`. Neither compiler has a separate preprocessor. A `#define` is a text without arguments, which the lexer reads as if it were an included file. `#exe{}` runs code in the middle of reading. Both read TempleOS's documents (DolDoc) as well as plain text.

They differ in two points:

- **Number literals.** TempleOS reads the digits as an integer and multiplies it by a power of ten, so the last bits can be wrong. TOS's patch `float-literals`, on by default, takes the nearest F64. With `--no-patch` it gets TempleOS's bits.

  | Literal | TempleOS         | TOS with its patches    |
  |---------|------------------|-------------------------|
  | 0.25    | 3FD0000000000001 | 3FD0000000000000        |
  | 3.14    | 40091EB851EB8520 | 40091EB851EB851F        |
  | 1e2     | 4058FFFFFFFFFFFE | 4059000000000000        |
  | 1e15    | 430C6BF52633FFF4 | 430C6BF526340000        |
  | 1e+5    | 1e, plus 5: 6    | 100000                  |

- **A `#define` that leads back to itself** is an error in TOS ("Endless #define"). TempleOS has no check for it.

#### Statements and declarations

`prs_stmt.c` follows `PrsStmt.HC` and `PrsVar.HC`: the same statements, `start:` and `end:` in a `switch`, ranges in a `case`, `lock{}`, `try`, one base class, default arguments in any place, and no `continue`.

In both, a constant expression is compiled and then called. That goes for array sizes, `case` values, initial values, default arguments and the operands of assembler instructions, so any function can take part in them.

TOS accepts a little more: `I64 (*f)(I64 x)=&Now;` as a local variable with a value is a parse error in TempleOS, and `(x)(U8)=5` an "Invalid lval". It also refuses a little: an assignment to a calculated value, such as `a*b+=c`. TempleOS takes it, calculates with the address of `b` instead of its value, and writes to what comes out. Only in `1*b+=c` is that `b`.

#### Expressions

TempleOS's `PrsExpression()` is a state machine with a stack for operands and one for operators, 255 entries each, whose ends nobody checks. An expression with 130 nested parentheses compiled here, one with 200 faulted.

TOS climbs precedences with recursive calls. When the stack gets short it goes on on a new one (`DEEP` in `hc.h`). 1,000 nested parentheses compiled.

Neither checks types. Both use TempleOS's `CHashClass`, where a pointer type is the entry of its class plus the number of stars.

An operator takes the class of the operand with the higher raw type, and of the right one if both have the same. TempleOS works this out anew in several passes, not always with the same result, and programs can see the difference. TOS does it once, while parsing, so its nodes have to note what TempleOS would have had at each stage (`c0`, `c1`, `r2`, `late` and `recast` in `struct Node`). This is the price of being compatible. Long comments in `prs_exp.c` explain the rules.

### Intermediate form

This is what the two make of `s+=a[i];` in a loop, with `s`, `a` and `i` in registers. The two columns on the left are the output of `PassTrace()`, shortened.

```text
 TempleOS, after parsing    TempleOS, after pass 4         TOS

 RBP                        ADD_EQU RDI,[R10+RSI*8]        OPASSIGN +
 IMM_I64 -10h                                                LOCAL s
 ADD                                                         DEREF
 RBP                        its machine code:                  BIN +
 IMM_I64 10h                                                     LOCAL a
 ADD                        MOV RCX,[R10+RSI*8]                  BIN <<
 DEREF                      ADD RDI,RCX                            LOCAL i
 IMM_I64 8                                                         NUM 3
 RBP
 IMM_I64 -8                                                its machine code:
 ADD
 DEREF                                                     ADD RDI,[R10+RSI*8]
 MUL
 ADD
 DEREF
 ADD_EQU
 END_EXP
```

**TempleOS** writes code for a stack machine and then improves it. A variable starts out as "RBP plus offset, fetch". Each pass from `OptPass012` to `OptPass6` runs over the list with a stack (`CPrsStk`) to find out which entry makes which operand. In the end an entry holds up to three operands and the bytes of its machine code.

**TOS** builds a tree. Most of what `OptPass012` does happens while a node is made (`opt_const()` and `fold_int()` in `prs_exp.c`). The code generator sees a whole expression at once, so it can choose addresses, comparisons and operands in memory while it walks down.

What follows from that:

- A tree gives the operands for free. This saves most of the code of the middle passes.
- A list has no borders between statements, so work on jumps is simple there. TOS's trees end with the statement, but the steps they hang on are a list, too. One pass over it (`flow.c`) does what TempleOS does with jumps.
- TempleOS needs a heap block of 232 bytes for each of these 17 entries. TOS takes its nodes from blocks of 16 KB and more, and frees them together.

### Optimisations

|                                  | TempleOS                   | TOS                                |
|----------------------------------|----------------------------|------------------------------------|
| Constant expressions             | yes                        | yes; F64 by x87, for the same bits |
| `x+0`, `x*1`, `x/1`              | dropped, also for F64      | the same                           |
| `x+5+7` to `x+12`                | yes, also for F64          | the same                           |
| `x*8*4` to one shift             | yes                        | yes                                |
| `x*8`, `x/8` to a shift          | yes, also for negative `x` | the same                           |
| `x%8` to an `AND`                | unsigned; `x%=8` always    | the same                           |
| `x*3`, `x*5`, `x*9` by `LEA`     | no                         | yes                                |
| Division by other constants      | `IDIV`                     | multiplication, shifts             |
| `IMUL` with an operand in memory | no                         | yes                                |
| Comparison and jump in one       | yes                        | yes                                |
| `x=a&&b` stops after a false `a` | no, it calculates both     | yes                                |
| `[base+index*scale+offset]`      | yes                        | yes                                |
| Jumps to jumps                   | shortened                  | shortened                          |
| Code after `return` or `goto`    | dropped                    | dropped                            |
| The body of `if (FALSE)`         | dropped                    | dropped                            |
| Short jumps                      | yes                        | yes                                |
| Common subexpressions            | no                         | no                                 |
| Constants through variables      | no                         | no                                 |
| Loop-invariant code              | no                         | no                                 |
| Inlining, tail calls             | no                         | no                                 |

Neither is an optimising compiler in today's sense. Both translate statement by statement and rely on register variables and good addressing.

- Three of TempleOS's shortcuts change results. Dropping `0.0+` also drops the conversion of an integer to F64. Constants of F64s are regrouped, so that `(x+1.0e30)-1.0e30` is x. And `a&&b` as a value calls `b` even if `a` is false. TOS copies only the second one.
- Dividing by a constant without `IDIV` goes beyond what TempleOS does. The result is the same for all numbers (`tests/DivConst.HC`); see [Speed of the code](#speed-of-the-code).
- TOS tests the condition of a loop at its start, as TempleOS does. A test at the end saves a jump in each round, but makes no difference that can be measured.

### Registers

A register variable has 64 bits in HolyC, whatever its class: a `U8` in a register can hold 300. So the choice of variables is not only a matter of speed. A program gives the same results only if the same variables are in registers.

`OptPass3` and `regs.c` therefore agree on it:

- They count how often each variable is mentioned, without regard to loops.
- A variable whose address is needed stays in memory. In a function with `try` so do all, but those that ask for a register by name, as in `I64 reg R12 i;` (and, by an accident, those with `reg` that an array follows). An F64 gets a register only with `reg`.
- RSI, RDI, R10, R11, R14 and R15 are for all variables, R12 and R13 for those that aren't pointers.
- `regs.c` even sorts with a copy of TempleOS's quicksort, since the order of variables with the same count depends on it.

TOS adds two rules, for variables of 64 bits. No program can tell where these are.

- One stays in memory if its uses don't make up for saving the register. For this, a use counts 8 times as much for each loop around it (`weights()` and `REG_USE_MIN`).
- The F64 variables with the most uses are in XMM8 to XMM15 (`f64s_give()`). No function keeps these for its caller, so they are saved around each call, and calls count against them.

Values in between:

| TempleOS (`OptPass6`)                           | TOS (`gen.c`)                              |
|-------------------------------------------------|--------------------------------------------|
| RAX or R8 from one entry to the next            | any free one of RAX, RBX, R8, R9           |
| R9 for one value that must wait                 | each node says how many registers it needs |
| `PUSH` and `POP` for all others                 | `PUSH` only when fewer than that are free  |
| F64: memory; the x87's stack between neighbours | F64: XMM0 to XMM7                          |

### Machine code

The listings are what `Un()` prints, without the operand sizes where they are 64 bits. Numbers in them are hexadecimal.

#### A loop

```c
I64 Sum(I64 *a,I64 n)
{
  I64 i,s=0;
  for (i=0;i<n;i++)
    s+=a[i];
  return s;
}
```

The loops differ in one instruction. The start of the function, the choice of registers and the test at the top of the loop are the same.

```text
 TOS, 57 bytes                          TempleOS, 56 bytes

 1A  CMP  RSI,R11                       CA  CMP  RSI,R11
 1D  JGE  28                            CD  JGE  DB
 1F  ADD  RDI,[R10+RSI*8]               CF  MOV  RCX,[R10+RSI*8]
                                        D3  ADD  RDI,RCX
 23  INC  RSI                           D6  INC  RSI
 26  JMP  1A                            D9  JMP  CA
 28  MOV  RAX,RDI                       DB  MOV  RAX,RDI
     ...                                    ...
 31  ADD  RSP,10                        E4  LEAVE
 35  POP  RBP
 36  RET1 10                            E5  RET1 10
```

#### F64

The body of the loop for `s+=a[i]*b[i];` with F64s:

```text
 TOS, 17 bytes                          TempleOS, 14 bytes

 MOVSD XMM0,[R10+RSI*8]                 FLD  [R10+RSI*8]
 MULSD XMM0,[R11+RSI*8]                 FMUL [R11+RSI*8]
 ADDSD XMM8,XMM0                        FADD [RBP-10]
                                        FSTP [RBP-10]
```

- The x87's code is shorter, that for SSE2 is faster. TempleOS keeps the sum in memory, so each round waits for the store of the one before. TOS has it in XMM8.
- TempleOS calculates with 80 bits as long as values stay on the x87's stack, so the last bit of a result can differ.
- TOS uses the x87 where only that gives TempleOS's bits: `%`, `Sqr()`, `Sqrt()`, `Sin()`, `Cos()`, `Tan()`, `ATan()`, and constants folded while compiling. In TempleOS's own compiler, which `Cmp()` runs, it uses the x87 for everything.
- In both, an F64 is passed on the stack and returned in RAX, with 64 bits.

#### Conditions

`r=a>3 && b<9;` shows the largest difference in style. TempleOS makes 0 or 1 of each side and then combines them. TOS jumps.

```text
 TOS                                    TempleOS

 08  CMP  [RBP+10],3                    34  XOR  RAX,RAX
 0D  JLE  1D                            36  CMP  R10,3
 0F  CMP  [RBP+18],9                    3A  JLE  3F
 14  JGE  1D                            3C  INC  RAX
 16  MOV  EAX,1                         3F  MOV  R9,RAX
 1B  JMP  1F                            42  XOR  RAX,RAX
 1D  XOR  RAX,RAX                       44  CMP  RDI,9
 1F  MOV  [RBP-8],RAX                   48  JGE  4D
                                        4A  INC  RAX
                                        4D  MOV  RCX,RAX
                                        50  XOR  RAX,RAX
                                        52  TEST R9,R9
                                        55  JE   5F
                                        57  TEST RCX,RCX
                                        5A  JE   5F
                                        5C  INC  RAX
                                        5F  MOV  RSI,RAX
```

In the head of an `if` or a loop, TempleOS jumps, too.

#### switch

Both always make a table; a `switch` can span 65,535 values.

```text
 TOS                                    TempleOS

 CMP  RAX,7                             CMP   RSI,7
 JAE  default                           JAE   default
 LEA  RCX,[table]                       MOVSX RBX,U8 [table+RSI]
 MOV  EAX,U32 [RCX+RAX*4]               ADD   EBX,start
 JMP  RAX                               JMP   RBX
```

TempleOS's table has distances of 8 or 16 bits if these are enough, and addresses of 32 bits if not: 7 bytes for this one. TOS's always has addresses of 32 bits: 28 bytes.

#### Calls

The convention is the same: arguments go on the stack from right to left, the function takes them off, a result is in RAX, and RBP, RSI, RDI and R10 to R15 survive. Code of either compiler can call that of the other.

| Call of                  | TempleOS                                | TOS                          |
|--------------------------|-----------------------------------------|------------------------------|
| a function that is there | `CALL rel32`, 5 bytes                   | the same                     |
| the function itself      | `MOV RBX,imm64`, `CALL [RBX]`, 12 bytes | `CALL rel32`, 5 bytes        |
| one only declared so far | the same, 12 bytes                      | `CALL [disp32]`, 7 bytes     |
| a function of the kernel | `CALL rel32`                            | `CALL rel32` to a thunk to C |

- TempleOS notes for each function which registers it changes, and saves R9 around a call only if the function has R9 in this list. TOS saves every register that holds a value just then.
- A `try` calls `SysTry()` and `SysUntry()`, and TempleOS notes nothing for these: they leave R9 as it is. Since modules of `Cmp()` call TOS's, those do so, too.
- TOS's kernel is C. A call of `MAlloc()` goes through a thunk, which moves the arguments from the stack to the registers of the C convention (`exe.c`).
- `Fs` and `Gs` are thread-local variables in TOS, not segment registers. In code that `Load()` loads, and in `asm`, `FS:[x]` and `GS:[x]` are changed to use these.

#### Assembler and unassembler

`asm.c` and `kernel/uasm.c` are translations, and both compilers read the same table of instructions, `::/Compiler/OpCodes.DD`. Differences:

- TOS runs in user mode, so `HLT` becomes `PAUSE`, and `CLI` and `STI` cause a trap, after which TOS does what they stand for.
- TempleOS's table has no SSE instructions. TOS's unassembler also knows those that TOS's compiler makes, such as `MULSD` and `UCOMISD`.

### Running, loading, output files

#### Just in time

Both work the same way: read a statement, compile it, call it, free it. Functions and global variables stay on the code heap, in the lowest 2 GB, so that calls and addresses fit into 32 bits. TOS itself is linked at 7C000000h for the same reason.

- Global variables start with zeros in TOS. In TempleOS they hold what was in the memory before.
- Strings lie behind the code of their function in TempleOS and are addressed relative to RIP. In TOS each has its own block and an absolute address.

#### Files

|                  | TempleOS: `Cmp()`                            | TOS: `tos build`                                                   |
|------------------|----------------------------------------------|--------------------------------------------------------------------|
| Result           | a module, `.BIN`                             | a static ELF file                                                  |
| Needs            | a running TempleOS                           | a Linux kernel                                                     |
| Holds            | one source file and its includes             | the program, and what it uses of TempleOS                          |
| Is compiled      | in a mode of its own                         | as always, while `obj.c` notes every piece and the addresses in it |
| Unused functions | stay in                                      | are left out by `choose()` in `link.c`, as by a garbage collector  |
| Is linked        | when it is loaded, by names                  | when it is made                                                    |
| Top-level code   | runs when the module is loaded               | runs when the program starts                                       |
| Limits           | 128 KB for the table of patches, not checked | no assembler or unassembler at run time                            |

A program that prints "Hello" has 108,716 bytes with `tos build`.

`Cmp()` is there in TOS, too: it is TempleOS's compiler itself. TOS's compiler reads its source, as it is on the drive, the first time a task calls `Cmp()`. It then builds itself in 0.1 seconds, as a module that `Load()` loads. `tests/aot.py` compares what comes out with what TempleOS makes of the same source:

| File                             |   Bytes | Compared with TempleOS's                                                                   |
|----------------------------------|--------:|--------------------------------------------------------------------------------------------|
| `Compiler.BIN`                   | 193,792 | the same                                                                                   |
| `Kernel.BIN`                     | 189,760 | the same, but for the time in it (4 bytes)                                                 |
| `Compiler.MAP`, `Kernel.MAP`     |         | the same                                                                                   |
| the kernel on a CD of `DoDistro` | 189,760 | the same, but for the time, and the port of the CD drive (2 bytes), which is 0 without one |

The results stay the same when the `Compiler.BIN.Z` that came with TempleOS does the work, or the one that was just built, or eight tasks at the same time. The CD starts in QEMU, and the compiler on it builds itself there.

### Where the results differ

#### Faults of TempleOS that TOS corrects

Each line was run with both compilers, and in TempleOS itself. Numbers with an `h` are hexadecimal.

```text
                                                                         TOS                TempleOS
  Single bits: TempleOS uses BT, BTS, BTR and BTC on 32 bits
  1  v|=0x100;                  I64 v=1234567800000000h, in a register   1234567800000100h  100h
  2  v&=~0x100;                 I64 v=1234567800000100h, in a register   1234567800000000h  0
  3  v^=4;                      I64 v=1234567800000000h, in a register   1234567800000004h  4
  4  s.a|=0x100;                U8 s.a, and s.b=0 behind it: s.b is now  0                  1
  5  if (w&1<<32)               U16 w=FFFFh, in memory                   false              true

  Conditions
  6  if (a<5<b)                 a=4, b=9                                 true               false
  7  if (16&(4294967296/15+1))                                           true               false
  8  if (n>1.0)                 F64 n is not a number                    false              true
  9  r=x<i<z;                   F64 x=-1.0, z=1.0, I64 i=1               0                  1
 10  k*3+(a<b<c<d)              k=1000; a, b, c, d are 1, 2, 2, 4        3000               3001
 11  switch (f)                 F64 f=1.0, with a case 1                 case 1             default

  Values
 12  r=0.0+i;                   I64 i=3, I64 r                           3                  0
 13  r=f=i;                     I64 i=7, I64 r, F64 f: the bits of f     401C000000000000h  7
 14  y=f+=i;                    F64 f=2.5, I64 i=3, F64 y: the bits of y 4016000000000000h  800C000000000000h
 15  *(i+p)                     U64 i=3, U8 *p to 1, 2, 3 ...            4                  B0A090807060504h
 16  (gf++)*10                  global F64 gf=2.5                        25                 35
 17  a=b=x;                     x=45h, U8 b in memory; I64 a is          45h                72D1D3F045h
 18  r*3+ToI64(f(x))            r=1000000; I64 f() is 23, uses R9        3000023            35
 19  1(U8)+x                    I64 x=-12                                FFFFFFFFFFFFFFF5h  F5h
 20  x*1.0e200*1.0e200          and again times 1.0e-200, twice; x=1.0   1.0, nearly        infinite
 21  I64_MIN/-1                 both in variables                        I64_MIN            divide error

  Side effects
 22  x=Hit(0)&&Hit(1);          calls of Hit()                           1                  2
 23  r=1||x/0;                  the 0 in a variable                      1                  divide error
 24  (c++)->y                   class of 16 bytes: c moves by            16                 1
 25  *p++                       U8 union of 8 bytes: p moves by          8                  1
 26  r=a[1]+=1;                 U8 a[8], all 3: a[2] is now              3                  0
 27  (x)(U8)++;                 I64 x=5, in memory: x is now             6                  5
 28  lock v+=w;                 U32 v, in memory                         works              invalid opcode
 29  lock *p+=*q;               I64 *p, *q                               works              invalid opcode
 30  a-=5; Carry                for a=3 and a=9                          1, 0               0, 1
 31  c=a+b; Carry               for -1+2 and 1+2, in registers           1, 0               0, 0
```

Why line 18 fails: TempleOS drops the `ToI64()`, as `f()` is an I64 already, but removes the start mark of the call of `f()` instead of the one of `ToI64()` (`OptPass012`, at `IC_TO_I64`). After that nothing says that R9 must be saved.

More of the same kind, where TOS calculates the right value, too:

- Constants: other F64 constants of 0 before an integer lose its conversion, as in line 12; `if (const&const)` can also fault where a division makes the constant; `7(U32)+x` is cut to 32 bits; `x+K(U8)` can fault if K has 32 bits or more.
- Integers and F64s: `r=f+=i` gives the bits of an integer, as line 13 does; `i<j<x` with integers i and j is wrong, too; `k*3+(3+2.0<1.5)` loses `k*3`; the value of `f--` is as wrong as that of `f++`.
- Small variables: the value of an assignment to one; `ToI64()` of one in memory reads what is behind it, too.
- Pointers and typecasts: `(++c)->b` and `(*p++)(U8)` move one byte; `(i)(I64)++` changes nothing.
- `|=` and `&=` with a power of 2 can change a bit outside a small variable, as in line 4.
- `~` of a comparison of F64s, with `--no-patch`.

The last bits of F64s differ (x87 there, SSE2 here), and so do comparisons with a NaN.

#### Odd rules that TOS keeps

Here both compilers give the same result:

- `-1/8` in variables is -1, since it is a shift, and `-9%8` is -1. But `x%=8` makes 7 of -9, since that is an `AND`.
- `(-9+2)/2` is -4, but `-7/2` is -3. The first becomes a shift before the sum is calculated.
- `i+(i=7)` is 14: the variable is read after the right side has run.
- `u+=100` with a `U8 u=200` gives 300 in a register, 44 in memory. A typecast, too, does nothing to a variable in a register: `x(U8)` of 300 is 300 there.
- `gb==-1` with a `U8 gb=255` in memory is true in the head of an `if`, but false as a value.
- `if (s&b)` with an `I16 s=-109` and an `I64 b=80000000h` is false, though `s&b` is 80000000h: a condition tests only as many bits as the smaller of the two has.
- `if (200<=*(a+1))` is true for a 5 in an `I8 a[2]`, but as a value it is 0. The `if` compares 8 bits, and there 200 is -56.
- `(x)(U8)(I16)` reads a `U8`, and `x(U8)(I16)` an `I16`.
- `++*p` moves the pointer.
- `<<` binds tighter than `*`, and `&` tighter than `+`: `1+2<<3*2` is 33, `6&3+1` is 3.

Eleven of the project's tests hold about 1,600 such values, taken from TempleOS's compiler, among them `tests/EvalOrder.HC`, `tests/RegVars.HC` and `tests/ExpTypes.HC`.

#### Deviations of TOS's own

One is known that can be seen. TempleOS calculates with 80 bits as long as values stay on the x87's stack, and TOS with 64, so the last bit of an F64 can differ. Where the F64 is cut to an integer, that can make it 1 less. TempleOS's `RegPoly()` gets the number of sides like that, from `2*π*sides/(2*π)`. With 11, 15, 22 or 30 sides, and with 76 more of the numbers up to 1,000, TOS draws one too few, and the polygon stays open. `tos extract` draws all of them.

None of the 72,000 [random programs](#random-programs) differs by a fault of TOS's compiler. What differs by intent, and what is missing, is under [Compatibility](#compatibility) and [Known issues](#known-issues).

### Messages and debugging

|                            | TempleOS                         | TOS                        |
|----------------------------|----------------------------------|----------------------------|
| Errors                     | 82 different texts               | 75 of them, word for word  |
| Warnings                   | 23                               | all 23                     |
| After an error             | source line, `throw('Compiler')` | the same                   |
| Lines for the debugger     | `CDbgInfo`                       | the same structure         |
| Intermediate code          | `PassTrace()`, for each pass     | no; the call has no effect |
| Machine code, at compiling | `Trace()`                        | `Trace()`                  |
| Machine code, afterwards   | `Un()`, `Uf()`                   | `Un()`, `Uf()`             |
| Source text, at compiling  | `Echo()`                         | `Echo()`                   |

The seven errors that TOS lacks concern modules, the inside of TempleOS's compiler, or things that only it needs. An example is "Compiler Optimization Error". They do appear when TempleOS's compiler runs in `Cmp()`.

Of the options, TOS ignores only `OPTf_NO_BUILTIN_CONST` and `OPTf_USE_IMM64`.

### Limits of the two compilers

- **Nested parentheses:** 130 worked in TempleOS's compiler and 200 faulted. 1,000 worked in TOS's.
- **A `#define` in a circle:** TempleOS doesn't notice, TOS reports an error.
- **Many or large local variables:** TOS's functions touch each page of a frame of more than 4,000 bytes, so that a stack overflow is caught. TempleOS's don't.
- **A module's table of patches:** 128 KB in TempleOS, not checked. TOS's compiler has no such table, but `Cmp()` has TempleOS's.

TempleOS's compiler trusts its input and its tables, in keeping with a system without memory protection. TOS's is written for a process that must go on after any mistake in a program.

### Measurements

#### Size of the code

Both compiled the source of TempleOS's compiler, 270 functions. Only instructions are counted, not strings, tables and constants.

|                              |  TOS    | TempleOS | Ratio |
|------------------------------|--------:|---------:|------:|
| All 270 functions            | 149,525 |  156,363 |  0.96 |
| `OptPass789A`                |  10,262 |   10,797 |  0.95 |
| `OptPass012`                 |   9,111 |    9,663 |  0.94 |
| `Lex`                        |   5,473 |    5,584 |  0.98 |
| `RunFile`, a very good case  |      30 |       45 |  0.67 |
| `LexSkipEol`, a very bad one |      56 |       39 |  1.44 |

In TOS 183 functions are smaller, 13 equal and 74 larger. TOS saves with operands in memory, with shorter calls, and by leaving rarely used variables in memory. TempleOS saves with `LEAVE`, with constants of one byte, and with `BT` for single bits.

#### Speed of the code

Both compiled each program, and both versions ran in the same process. How fast code this small runs depends on where in memory it happens to lie. So each was measured at 9 places. The table has the median and, in parentheses, the lowest and the highest time. The factor is TempleOS's time divided by TOS's: above 1, TOS's code is faster. Both versions gave the same results, but for the Mandelbrot set: there 80 and 64 bits part ways, and TempleOS's did 0.3 % fewer rounds.

| Program                         | TOS, ms            | TempleOS, ms       |   Factor |
|---------------------------------|--------------------|--------------------|---------:|
| Polynomial, F64                 | 0.15 (0.15 - 0.15) | 0.96 (0.96 - 0.96) |     6.40 |
| Matrix product, F64             | 0.84 (0.82 - 0.94) | 3.09 (3.08 - 3.09) |     3.67 |
| Mandelbrot set, F64             | 2.27 (2.26 - 2.27) | 6.84 (6.82 - 6.88) |     3.02 |
| N-body, F64                     | 1.00 (1.00 - 1.00) | 2.25 (2.25 - 2.25) |     2.25 |
| Spectral norm, F64              | 0.48 (0.48 - 0.49) | 0.65 (0.65 - 0.65) |     1.35 |
| Matrix product, I64             | 1.23 (1.21 - 1.23) | 1.73 (1.72 - 1.76) |     1.41 |
| Divisions by constants          | 0.40 (0.40 - 0.40) | 1.82 (1.82 - 1.83) |     4.53 |
| Divisions by variables          | 0.91 (0.91 - 0.91) | 0.91 (0.91 - 0.91) |     1.00 |
| CRC-32                          | 1.46 (1.46 - 1.46) | 1.64 (1.64 - 1.64) |     1.12 |
| Fibonacci, recursive            | 0.31 (0.28 - 0.31) | 0.34 (0.34 - 0.34) |     1.09 |
| Sieve                           | 0.52 (0.51 - 0.52) | 0.52 (0.52 - 0.52) |     1.01 |
| Quicksort                       | 0.97 (0.96 - 1.01) | 0.98 (0.97 - 1.01) |     1.00 |
| Bits: xorshift, `Bt()`, `Bsr()` | 3.19 (3.11 - 3.20) | 3.11 (3.11 - 3.21) |     0.98 |
| Collatz sequences               | 1.60 (1.48 - 1.61) | 1.53 (1.53 - 1.55) |     0.96 |
| Copying and scanning strings    | 0.32 (0.23 - 0.33) | 0.38 (0.38 - 0.44) |     1.22 |
| Nested `if`                     | 0.14 (0.13 - 0.18) | 0.17 (0.13 - 0.21) |     1.23 |
| `switch`, 8 cases in turn       | 0.60 (0.47 - 0.62) | 0.61 (0.50 - 0.61) |     1.02 |
| `switch`, 8 cases mixed         | 0.25 (0.24 - 0.30) | 0.23 (0.23 - 0.30) |     0.93 |
| Interpreter, three variables    | 0.20 (0.06 - 0.20) | 0.21 (0.20 - 0.21) |     1.04 |
| Interpreter, all in memory      | 0.11 (0.11 - 0.11) | 0.15 (0.15 - 0.15) |     1.37 |
| Lexer by hand, `switch`         | 0.14 (0.13 - 0.16) | 0.16 (0.15 - 0.17) |     1.15 |
| **Geometric mean**              |                    |                    | **1.48** |

A second series gave the same mean, and factors within 0.15 of these, but for the matrix product of F64s (3.34).

- **F64.** Variables are in XMM8 to XMM15, so a sum in a loop doesn't wait for its way through memory.
- **Divisions by constants** are multiplications.
- **`switch` in a loop.** A `break` jumps to the jump back to the start. Both shorten this.
- Where the ranges overlap, it is undecided which code is the faster one.

#### Speed of compiling

The source of TempleOS's compiler, 18,613 lines, was compiled but not run. The table has the shortest of 15 runs.

| Compiler                         |    Time | Lines per second |
|----------------------------------|--------:|-----------------:|
| TOS's                            | 14.9 ms |        1,250,000 |
| TOS's, `source/hc` with `-O0`    | 27.1 ms |          686,000 |
| TempleOS's, compiled by TOS's    | 62.1 ms |          300,000 |
| TempleOS's, compiled by itself   | 63.9 ms |          291,000 |

TOS's is 4.2 times as fast. Part of this is gcc's work: with `source/hc` compiled without optimisation (`-O0`) it is still 2.3 times as fast. The rest comes from the design, such as fewer passes and no heap block for each node. How much each of these brings was not measured.

TOS compiles Adam at each start. A start took 119 ms.

#### Random programs

`tests/fuzz/fuzz.py` makes random programs, runs them with both compilers and compares all values. Its five generators made 72,000 programs with new seeds, without patches. For each of those that differ, a short program was made that still does, and its cause found.

| Result                                                             | Programs |
|--------------------------------------------------------------------|---------:|
| The same with both compilers                                       |   71,957 |
| Differs by a fault of TempleOS:                                    |          |
| ... `^=` with a single bit (line 3 above)                          |       17 |
| ... `0.0+x` doesn't convert `x` (line 12)                          |        9 |
| ... constant with constant: value cut, or a fault (lines 7 and 19) |        8 |
| ... chained assignment into a small variable (line 17)             |        2 |
| ... a bit outside of a small variable (line 5)                     |        1 |
| ... the right side of 1 OR x/0 is calculated, too (line 23)        |        1 |
| ... a product is lost behind which an F64 comparison follows       |        1 |
| Differs in the last bits of an F64                                 |        4 |
| Differs by a fault of TOS                                          |        0 |
| Refused by TOS                                                     |        0 |

In three of the four programs with other last bits, the cause is the literal 0.25. It isn't exact in TempleOS (see [Lexer](#lexer)), so sums and products with it need more than the 53 bits of an F64, and there 80 bits give another result. The fourth has an integer of 57 bits in a sum of F64s.

### Conclusions

**TempleOS's compiler** is complete in itself. It needs nothing but TempleOS, builds the whole system and itself, and shows each step of its work. Its list of codes makes work across statements easy. The price is time, and many special cases, some of them wrong.

**TOS's compiler** does one job: to run HolyC on Linux as TempleOS would. It does this faster and with fewer faults, in a fifth fewer lines, but a few more bytes. The price is that much of its difficulty lies in copying what another compiler does by accident.

Where only TempleOS's compiler will do, TOS runs that one: `Cmp()` builds TempleOS's compiler and kernel in TOS as TempleOS does, byte for byte.
