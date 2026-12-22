# Film tables

A film table (`.LFC`) tells the program how to expose one film stock on one recorder model: a tone
curve per colour and the exposure words. `film.ini` lists which tables belong to which recorder.

## What is in this folder

* **`KFRA_generic.lfc`** — a free, synthetic starting table for the Personal LFR Plus (model 1008),
  2K and 4K. Its curves are a straight line in exposure with a 22 % black offset and its exposure
  words are a middle-of-the-road guess for an ISO 100 colour negative. It is not meant to print
  pictures as is; it is the base for a calibration roll (see `../CALIBRATION.md`), which turns it
  into a real table for your film. Made by `make_generic_lfc.py`, which documents the file layout
  and takes options for other model codes, offsets, curve exponents and exposure words.
* **`film.ini`** — the default film list, containing the generic table. Calibration runs append
  their new films to whichever list is loaded.

## If you have the original tables

RasterPlus and WinRascol installed tables for about 20 films of the 1990s plus a `film.ini`
(RasterPlus keeps them in `Lsrgrfx\`). They are copyrighted and not included here. Copy the tables
whose prefix letter matches your recorder (J = Personal LFR Plus) into this folder, and the original
`film.ini` under another name, e.g. `film-rasterplus.ini`. The **film.ini...** button in the GUI
(and `--filmini` on the command line) opens any `.ini` film list; the program remembers the last one.
To have everything in one list, append the generic table to the recorder's section of the original
list and raise its `NumFilms` by one:

    Film24=35mm KFRA generic start,KFRA_generic,KFRA_generic.lfc,KFRA_generic.lfc,100,100,100,500,0,0

A table from a film of the same maker and type is a better calibration base than the generic one,
because its curve shape already matches that family. Without one, the generic table plus a
calibration roll gets you there in one or two rolls.

## Other recorder models

`lfrprint identify` prints the recorder's model code. Generate a table for it with
`make_generic_lfc.py --model CODE out.lfc` and add a section `[recorder name]` with that table to
`film.ini`. Frame sizes other than 2048x1365 / 4096x2731 need the script's record() call edited.

Tables made by the calibration run (`CAL_*`, the fitted film tables) are written to this folder too.
