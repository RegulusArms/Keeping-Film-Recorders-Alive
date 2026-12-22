# Film tables

[KFRA home](../../README.md) · [Program guide](../README.md) · [Calibrating a new film](../CALIBRATION.md) · [Film testing plan](../FILM-TESTING-PLAN.md) · **Film tables** · [SCSI logger](../../scsilog/README.md) · [Contributing](../../CONTRIBUTING.md) · [Changelog](../../CHANGELOG.md)

A film table (`.LFC`) tells the program how to expose one film stock on one recorder model: a tone
curve per colour and the exposure words. `film.ini` lists which tables belong to which recorder.

## What is in this folder

* **`KFRA_generic*.lfc`** — free, synthetic starting tables, one per recorder type (see the table
  below). Their curves are a straight line in exposure with a black offset, and their exposure
  words are a middle-of-the-road guess for an ISO 100 colour negative on that recorder. They are
  not meant to print pictures as is; each is the base for a calibration roll (see
  `../CALIBRATION.md`), which turns it into a real table for your film. Made by
  `make_generic_lfc.py` (`--all` writes the whole set and this film.ini; `--list` shows the
  presets; single tables take options for model code, offset, curve exponent and exposure words).
* **`film.ini`** — the default film list: one section per recorder type, each starting with its
  generic table as **35mm KFRA generic start**. Calibration runs append their new films to
  whichever list is loaded. The GUI preselects the section whose model code matches the recorder
  it finds on the SCSI bus.

| Recorder type                | Model | Table                           | Resolutions |
|------------------------------|-------|---------------------------------|-------------|
| Personal LFR Plus            | 1008  | `KFRA_generic.lfc`              | 2K 4K       |
| Personal LFR, Personal LFR Pro | 1003 | `KFRA_generic_PersonalLFR.lfc` | 2K 4K       |
| LFR X                        | 1004  | `KFRA_generic_LFRX.lfc`         | 2K 4K       |
| LFR X-95                     | 1009  | `KFRA_generic_LFRX95.lfc`       | 2K 4K       |
| Mark II                      | 1002  | `KFRA_generic_MarkII.lfc`       | 2K 4K       |
| Mark II DPM                  | 1006  | `KFRA_generic_MarkIIDPM.lfc`    | 2K 4K       |
| Mark III                     | 1005  | `KFRA_generic_MarkIII.lfc`      | 2K 4K 8K    |
| Mark III DPM                 | 1007  | `KFRA_generic_MarkIIIDPM.lfc`   | 2K 4K 8K    |
| Mark V DPM                   | 1010  | `KFRA_generic_MarkVDPM.lfc`     | 4K 8K       |
| Mark VI DPM                  | 1013  | `KFRA_generic_MarkVIDPM.lfc`    | 4K 8K 16K   |

Only the Personal LFR Plus table has been exposed on a real recorder. The others follow the same
recipe with that recorder type's frame sizes and exposure range; treat the first roll on them as a
wide bracket. All tables are for the 35 mm camera back; other backs (120, 4x5) have other frame
sizes and are not covered yet.

## If you have the original tables

RasterPlus and WinRascol installed tables for about 20 films of the 1990s plus a `film.ini`
(RasterPlus keeps them in `Lsrgrfx\`). They are copyrighted and not included here. Copy the tables
whose prefix letter matches your recorder (J = Personal LFR Plus) into this folder, and the original
`film.ini` under another name, e.g. `film-rasterplus.ini`. The **film.ini...** button in the GUI
(and `--filmini` on the command line) opens any `.ini` film list; the program remembers the last one.
To have everything in one list, append the generic table to the recorder's section of the original
list and raise its `NumFilms` by one, e.g. for the Personal LFR Plus:

    Film24=35mm KFRA generic start,KFRA_generic,KFRA_generic.lfc,KFRA_generic.lfc,100,100,100,500,0,0

A table from a film of the same maker and type is a better calibration base than the generic one,
because its curve shape already matches that family. Without one, the generic table plus a
calibration roll gets you there in one or two rolls.

## Other recorder models

`lfrprint identify` prints the recorder's model code. For a code not in the table above, generate a
table with `make_generic_lfc.py --recorder "Mark III" --model CODE out.lfc` (pick the preset whose
resolutions match) and add a section `[recorder name]` with that table to `film.ini`.

Tables made by the calibration run (`CAL_*`, the fitted film tables) are written to this folder too.

---

[KFRA home](../../README.md) · [Program guide](../README.md) · [Calibrating a new film](../CALIBRATION.md) · [Film testing plan](../FILM-TESTING-PLAN.md) · **Film tables** · [SCSI logger](../../scsilog/README.md) · [Contributing](../../CONTRIBUTING.md) · [Changelog](../../CHANGELOG.md)
