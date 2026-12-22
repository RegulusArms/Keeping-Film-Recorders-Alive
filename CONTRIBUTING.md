# Contributing

[KFRA home](README.md) · [Program guide](lfrprint/README.md) · [Calibrating a new film](lfrprint/CALIBRATION.md) · [Film testing plan](lfrprint/FILM-TESTING-PLAN.md) · [Film tables](lfrprint/lfc/README.md) · [SCSI logger](scsilog/README.md) · **Contributing** · [Changelog](CHANGELOG.md)

Everything that keeps a film recorder printing is welcome. The issue forms on GitHub cover the
usual cases; pick the one that fits:

| Form | Use it for |
|------|------------|
| **Film table submission** | a `.LFC` table you calibrated on real film, with the roll details |
| **Recorder support / SCSI log** | a recorder model not yet supported or verified: `lfrprint identify` output and a SCSI log |
| **Bug report** | something in lfrprint, lfrgui, the calibration run or the build that does not work as described |
| **Feature request** | something the programs should do, or do differently |

## Film tables

Only submit tables you made yourself, with the calibration run (`CALIBRATION.md`) or by hand.
Tables that came with other software are copyrighted and cannot be included. Submitted tables go
into `lfrprint/lfc/` with a line in `film.ini` and a note in `lfrprint/lfc/README.md` saying which
film, which recorder, who calibrated it and on what process, so the next person knows what they
are starting from.

## SCSI logs

A log of what goes over the cable is how recorder support gets added and verified. `scsilog/`
records it from any Windows program; `lfrprint` and `lfrgui` write the same format with their
trace option. One short job is enough. Set `SCSILOG_MAX=512` to leave the raster data out, and
look through the log before attaching it: it can contain file names and paths from your machine.

## Code

* Plain C99, no dependencies beyond the Windows API, built with mingw-w64 for 32-bit Windows XP
  (`make` in `lfrprint/`). The Linux build drives the simulator and is how most changes are checked.
* Check a change offline first: simulated job, `--trace`, `scsilog/decode_scsilog.py` on the trace,
  and compare the command sequence with an unchanged build. Then on a real recorder if you have one.
* Keep the recorder protocol byte-exact unless there is a reason; if the SCSI traffic changes, say
  so in the pull request and describe the trace diff.
* Another recorder family gets its own protocol module next to `src/lfr_proto.c` and, if it has
  one, its own table format next to `src/lfc.c`. Open a recorder-support issue with the identity
  string and a log first so the work can be planned.
* Public documentation describes the recorder protocol as what the recorder expects, not where it
  came from. Do not add vendor binaries, vendor film tables or installer contents to the repository.

## Builds and releases

GitHub Actions builds every push to `dev` and `main` and every pull request to `main`
(`.github/workflows/release.yml`, which runs `.github/package.sh`; run that script locally to check a
change the same way). A push to `dev` replaces the **dev-latest** pre-release, so testers always have the
newest build; a merge into `main` publishes release `v<version>` with the zips and the two `.exe` files
attached, once per version. Changes to Markdown files or documentation pictures alone do not start a build.

## Licence

Contributions are accepted under the MIT licence of this repository (see LICENSE).

---

[KFRA home](README.md) · [Program guide](lfrprint/README.md) · [Calibrating a new film](lfrprint/CALIBRATION.md) · [Film testing plan](lfrprint/FILM-TESTING-PLAN.md) · [Film tables](lfrprint/lfc/README.md) · [SCSI logger](scsilog/README.md) · **Contributing** · [Changelog](CHANGELOG.md)
