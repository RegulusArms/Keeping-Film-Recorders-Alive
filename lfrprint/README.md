# lfrprint — print software for film recorders

[KFRA home](../README.md) · **Program guide** · [Calibrating a new film](CALIBRATION.md) · [Film testing plan](FILM-TESTING-PLAN.md) · [Film tables](lfc/README.md) · [SCSI logger](../scsilog/README.md) · [Contributing](../CONTRIBUTING.md) · [Changelog](../CHANGELOG.md)

Part of **KFRA — Keeping Film Recorders Alive**.

Replacement for abandoned film recorder drivers. Plain C, two programs, no installer,
no services, runs on Windows XP (32-bit) and talks to the recorder through the standard Windows
SCSI pass-through interface on any adapter Windows can see. The recorder protocol is kept in its own
module so that other recorder families can be added; the first one supported is the Lasergraphics
LFR family (tested: Personal LFR Plus, firmware 05.19, AdvanSys ABP-915).

* `lfrgui.exe`   — the print queue (window). The normal way to print.
* `lfrprint.exe` — command-line tool: scan, identify, inspect film tables, print one image.

## Status

Verified on the recorder 2026-12-22: a 4K frame exposed and advanced correctly; the SCSI trace is
command-for-command and LUT-byte identical to SCSI captures of the original software. The colour
balance and gamma controls reproduce the original software's values exactly, as checked against
those captures; their non-default values have not yet been exposed on film.

## Folder layout on the XP machine

    lfrgui.exe  lfrprint.exe  README.txt
    lfc\film.ini  lfc\*.lfc         film list and tables (free generic tables for every recorder type are included; original tables go here too)
    lfrgui.ini  lfrgui-queue.txt   written by the GUI (settings, pending queue)

Put the folder anywhere (e.g. `C:\lfr`). Close RasterPlus and WinRascol first: only one program may
talk to the recorder.

## The print queue (lfrgui.exe)

![lfrgui main window](../docs/screenshots/lfrgui-main.png)

Top: settings. Middle: the images waiting to be exposed. Below: the finished frames. Bottom: log.

1. **Detect recorder** finds the LFR on any SCSI port (or type the port/target by hand).
2. **film.ini...** is only needed if the `lfc` folder is not next to the exe: pick any film.ini;
   the .LFC tables must be in the same folder. The recorder type is chosen to match the detected model.
3. Pick **Film**, **Resolution** (only resolutions present in that film's table are offered).
4. **Balance R/G/B** (25..400, 100 = film default) and **Gamma** (145..7000, 500 = film default) are
   the same controls, in the same units, as the original software, and give the same results.
   **Film defaults** puts back the values film.ini specifies for the film.
5. **Image**: Fit (letterbox, default), Fill (crop) or Stretch. **Rotate**: Auto turns portrait
   images to fill the frame. **Mirror** is the recorder's mirror setting (on, as RasterPlus sends it).
   **Copies** exposes the frame several times.
6. **Add images...** (multi-select), or drag files onto the window, or start the program with image
   files on the command line. Every image remembers the settings that were current when it was added;
   change them later with **Apply settings to selected**. Up/Down reorder, Remove/Delete removes.
7. **Start queue** exposes the images in order; **Stop queue** stops after the current frame;
   **Abort frame** ends the current frame early (it is lost; the recorder advances) and stops.
   An error stops the queue and the reason is in the Result column and the log.
8. Finished frames can be put back with **Re-queue selected**.

The pending queue and all settings survive a restart. `lfrgui.exe --start a.png b.png` adds the
files and starts at once (useful for a shortcut). **Write SCSI trace files** writes every command of a
job to `trace-YYYYMMDD-HHMMSS.txt` next to the exe (about 120 MB per 4K frame) — only for debugging.

Status messages come from the recorder: "camera is out of film", "missing or wrong camera back",
"unable to communicate with the film recorder", "device not ready" are the same conditions the
original drivers report.

## Command line (lfrprint.exe)

`lfrprint version` prints the program version (also the first line of its usage text and of lfrgui's log).

    lfrprint scan                         list SCSI devices on all ports, marks the recorder
    lfrprint identify --port 2 --target 4 firmware, model code, capabilities, buffer size
    lfrprint lfcinfo lfc\J35ELIT2.LFC     show a film calibration table
    lfrprint print photo.jpg --lfc lfc\J35ELIT2.LFC --res 4k --port 2 --target 4

`print` options: `--res 2k|4k|8k|16k`, `--fit` / `--fill` / `--stretch`, `--rotate auto|0|90|180|270`,
`--mirror 0|1`, `--balance R,G,B` (25..400), `--gamma 145..7000` (500 = film default),
`--image-gamma G` (plain gamma on the pixels, normally not needed), `--copies N`, `--trace FILE`,
`--save-ppm FILE` (save the resampled frame), `--sim PREFIX` (no hardware; raster to PREFIX-passN.bin).

`--label TEXT` burns text into the bottom of the frame (the GUI's **Label frames** does this with the file name and settings).

Image formats: PNG, JPEG, BMP, TGA, GIF, PNM. The image is resampled to the frame size of the chosen
resolution (4096x2731 for 4K) with a triangle filter.

## Films

Every film stock needs its `.LFC` table for the recorder model (prefix J = model 1008 = Personal LFR
Plus); film.ini says which tables belong to which recorder and gives their default balance/gamma.
The repository ships a free generic table for every recorder type (`lfc\KFRA_generic*.lfc`), each
listed in its recorder's section of the default `lfc\film.ini`. They are neutral starting points for
a calibration roll, not finished films. The **film.ini...**
button opens any `.ini` film list, so the original list can sit in the same folder under another
name; see `lfc\README.md`. The
table's curve for the chosen resolution is the LUT the recorder gets; the DPM intensity words are
scaled by the balance; gamma re-maps the curve input, both matching SCSI captures of the original
software.

## Calibrating a new film

![calibration window](../docs/screenshots/lfrgui-calibration.png)

See CALIBRATION.md: a test roll of labelled frames, then pick the good ones and the program writes a
new film table + film.ini entry (GUI: **Calibration...**; CLI: `lfrprint cal plan|print|fit`).

## Test images

`testimages\` holds 30 PNGs (gray wedges, ColorChecker, skin tones, registration grid, resolution
lines, solids for densitometry, an evaluation chart...). `testimages\00_README.txt` says what each
one checks.

## Building

    make            # build/lfrprint.exe, build/lfrgui.exe (mingw-w64, static), build/lfrprint-linux (simulator only)

Sources: `src/lfr_dev.c` transport (pass-through, simulator, tracing), `src/lfr_proto.c` the LFR
protocol and job sequence (another recorder family would get its own module beside it, plus a table
format if it has one), `src/lfc.c` table reader, `src/filmini.c` film.ini, `src/lut.c` LUT and
balance math, `src/packbits.c` raster encoder, `src/image.c` loader/resampler, `src/lfrprint.c`
command line, `src/lfrgui.c` the window, `src/cal.c` calibration plans/fit/table writer, `src/label.c` + `src/font_bitmap.h` frame labels. `src/selftest.c` (PackBits round trip) and `src/luttest.c`
(LUT dump) are stand-alone checks. `third_party/stb_image.h` is public domain (nothings/stb v2.34).
Simulated runs: `LFRGUI_SIM=prefix lfrgui.exe` or `lfrprint ... --sim prefix`; `--trace` writes
every SCSI command with its data.

---

[KFRA home](../README.md) · **Program guide** · [Calibrating a new film](CALIBRATION.md) · [Film testing plan](FILM-TESTING-PLAN.md) · [Film tables](lfc/README.md) · [SCSI logger](../scsilog/README.md) · [Contributing](../CONTRIBUTING.md) · [Changelog](../CHANGELOG.md)
