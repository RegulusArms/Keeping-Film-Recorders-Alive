# Changelog

[KFRA home](README.md) · [Program guide](lfrprint/README.md) · [Calibrating a new film](lfrprint/CALIBRATION.md) · [Film testing plan](lfrprint/FILM-TESTING-PLAN.md) · [Film tables](lfrprint/lfc/README.md) · [SCSI logger](scsilog/README.md) · [Contributing](CONTRIBUTING.md) · **Changelog**

What changed in each version of KFRA, newest first. The version is `KFRA_VERSION` in
`lfrprint/Makefile`; `lfrprint version` prints it and lfrgui shows it in its first log line.

## 0.0.0-alpha.1 (2026-12-22): first public release

- **Two programs for Windows XP (32-bit) that drive a Lasergraphics LFR film recorder** through the
  standard SCSI pass-through interface, with no installer, no services and no dependencies:
  - `lfrprint`: find the recorder on the SCSI bus, identify it, inspect film tables, expose an image,
    write a SCSI trace, run against a built-in simulator without hardware.
  - `lfrgui`: a print queue with film picker, resolution, colour balance and gamma, fit, rotate, mirror
    and copies, drag-and-drop, start, stop and abort, a completed list, a log and frame labels.
- **Verified on a Personal LFR Plus (firmware 05.19):** frames expose and advance correctly, the SCSI
  traffic is command-for-command identical to SCSI captures of the original software, and the colour
  balance and gamma values match it.
- **Film calibration:** a labelled test roll (exposure ladder, colour, gamma) from the GUI or the command
  line, then pick the good frames and the program writes a new film table and its film.ini entry.
- **Free generic film tables for every recorder type in the LFR family** (Personal LFR, Personal LFR Plus,
  Personal LFR Pro, LFR X, LFR X-95, Mark II, Mark II DPM, Mark III, Mark III DPM, Mark V DPM, Mark VI
  DPM), with a default film.ini, so calibration works without the original tables. Only the Personal
  LFR Plus table has been exposed on a real recorder so far.
- **Thirty test images** (grey steps, colour patches, resolution and registration targets, an evaluation
  chart) for judging exposure, colour, sharpness and registration.
- **A film testing plan** for films in production in 2026, with a start table and exposure offset for each.
- **scsilog:** a SCSI pass-through logger for Windows XP that records what any program sends to the
  recorder, and a decoder that turns a log (or an lfrprint trace) into readable protocol lines.
- The film.ini button opens any `.ini` film list, and new films are appended to the list that is loaded.
- Known limits: 35 mm camera back only; the other recorder types' generic tables are untested on
  hardware; the Fujifilm 400 calibration roll has been exposed but not yet developed.
