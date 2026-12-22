<p align="center"><img src="KFRA.png" alt="KFRA" width="560"></p>

# KFRA — Keeping Film Recorders Alive

*Preserving ancient technology from the time of the pyramids.*

[![Release build](https://img.shields.io/github/actions/workflow/status/RegulusArms/Keeping-Film-Recorders-Alive/release.yml?branch=main&label=release%20build)](https://github.com/RegulusArms/Keeping-Film-Recorders-Alive/actions/workflows/release.yml?query=branch%3Amain)
[![Dev build](https://img.shields.io/github/actions/workflow/status/RegulusArms/Keeping-Film-Recorders-Alive/release.yml?branch=DEV&label=dev%20build)](https://github.com/RegulusArms/Keeping-Film-Recorders-Alive/actions/workflows/release.yml?query=branch%3ADEV)
[![Release](https://img.shields.io/github/v/release/RegulusArms/Keeping-Film-Recorders-Alive?include_prereleases&sort=semver)](https://github.com/RegulusArms/Keeping-Film-Recorders-Alive/releases)
[![Runs on](https://img.shields.io/badge/runs%20on-Windows%20XP%20(32--bit)-0078D4?logo=windowsxp&logoColor=white)](lfrprint/README.md)
[![Recorders](https://img.shields.io/badge/recorders-Lasergraphics%20LFR%20family-8A2BE2)](lfrprint/lfc/README.md)
[![Plain C](https://img.shields.io/badge/plain%20C-mingw--w64-A8B9CC?logo=c&logoColor=white)](CONTRIBUTING.md)
[![License: MIT](https://img.shields.io/github/license/RegulusArms/Keeping-Film-Recorders-Alive)](LICENSE)

**Version 0.0.0-alpha.1.** First public release; an alpha, tested on one recorder, so expect rough
edges ([changelog](CHANGELOG.md)).

Open replacement software for film recorders whose makers and drivers are gone. The first family
supported is the Lasergraphics LFR range (tested on a **Personal LFR Plus**, firmware 05.19); the
protocol lives in its own module, so support for other recorders can be added. The original LFR
drivers, WinRascol and the Graphx RasterPlus output module, are abandonware that only runs as a
time-limited trial on Windows XP. This project recovered the recorder's SCSI protocol from SCSI
captures of that software at work, and re-implements it as small, dependency-free C programs that
run on Windows XP (and would port to anything with a SCSI pass-through interface).

## What works today

<p align="center"><img src="docs/screenshots/lfrgui-main.png" alt="lfrgui print queue" width="800"></p>

*The print queue (lfrgui) part-way through a run against the built-in simulator, hence the two-second frames. A real 4K frame takes about four minutes.*

* **`lfrprint`** — command-line tool: find the recorder, identify it, inspect film tables, expose an
  image. Verified on hardware: its SCSI traffic is command-for-command and byte-identical (LUTs)
  to SCSI captures of the original software.
* **`lfrgui`** — a Windows print queue: film picker, resolution, colour balance and gamma (same
  values as the original software, checked against the captures), fit/rotate/mirror/copies, drag-and-drop, start/stop/abort,
  completed list, log, frame labels.
* **Film calibration** — a labelled test roll (exposure ladder, colour, gamma), then pick the good
  frames and the program writes a new film table + film.ini entry. Needed because no table exists
  for any film made after about 2001. A free generic starting table for every recorder type is
  included, so calibration works without the original software's tables.

<p align="center"><img src="docs/screenshots/lfrgui-calibration.png" alt="calibration window" width="604"></p>

*The calibration window after planning a run: 19 labelled frames have been added to the queue.*
* **Test images** — 30 slides (`testimages/`) for judging exposure, colour, sharpness, registration
  and framing; `testimages/00_README.txt` says what each one checks.

## Documents

| Document | What it covers |
|----------|----------------|
| [Program guide](lfrprint/README.md) | folder layout on the XP machine, the print queue, the command line, films, test images, building |
| [Calibrating a new film](lfrprint/CALIBRATION.md) | the test roll, reading the frames, making a film table from the good ones |
| [Film testing plan](lfrprint/FILM-TESTING-PLAN.md) | films in production today and the start table and offset for each |
| [Film tables](lfrprint/lfc/README.md) | the free generic tables, film.ini, using the original tables, other recorder models |
| [SCSI logger](scsilog/README.md) | `scsilog`: records every SCSI command a Windows program sends to the recorder, for debugging; decoder included |
| [Contributing](CONTRIBUTING.md) | how to submit film tables, SCSI logs, bug reports and code; the GitHub issue forms |
| [Changelog](CHANGELOG.md) | what changed in each version |

## Layout

| Path | What |
|------|------|
| `lfrprint/` | the programs: `src/`, `Makefile`, `README.md` (usage), `CALIBRATION.md`, `FILM-TESTING-PLAN.md` |
| `lfrprint/lfc/` | film tables: free generic starting tables for every recorder type and their film list are included; original tables go here too (see its README) |
| `scsilog/` | the SCSI logger (hook DLL, launcher, log decoder) for debugging recorder problems |
| `testimages/` | the 30 test slides, 4096x2731 PNG, 23 MB |
| `KFRA.png` | the logo; `lfrprint/src/kfra.ico` is the program icon made from it |
| `docs/screenshots/` | the screenshots shown above |

## Building

Ready-made builds are on the Releases page: `KFRA-WindowsXP.zip` has the programs, film tables and
documents for the XP machine, `KFRA-TestImages.zip` the test slides; `dev-latest` is the newest build of
the DEV branch.

Cross-compiled on Linux with mingw-w64 (`i686-w64-mingw32-gcc`), statically linked, no runtime
dependencies on the XP machine:

    cd lfrprint && make        # build/lfrprint.exe, build/lfrgui.exe, build/lfrprint-linux (simulator only)

The Linux build drives a simulated recorder (`--sim`) and can write a trace of every SCSI command,
so protocol changes can be checked offline.

## Hardware notes

Recorder on an AdvanSys ABP-915 SCSI adapter under Windows XP, reached through `\\.\SCSIn:` and
`IOCTL_SCSI_PASS_THROUGH`. Two things that cost a day: the pass-through header must be the
natural-alignment 44-byte layout, and a CHECK CONDITION from the recorder (its normal "busy" answer)
arrives as Win32 error 1117, not as a successful ioctl with status 2.

## Status

Printing works on the real recorder. The calibration workflow is implemented and tested against the
simulator; the first calibration roll (Fujifilm 400) has been exposed and is waiting for development.
Supported so far: the Lasergraphics LFR family. Other recorder families, calibrated film tables and
SCSI logs are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md) and the issue forms.

## Licence and credits

Code in this repository: MIT (see LICENSE). `third_party/stb_image.h` is public
domain (Sean Barrett). Lasergraphics, WinRascol, RasterPlus and the film tables are the property of
their owners and are not included.
