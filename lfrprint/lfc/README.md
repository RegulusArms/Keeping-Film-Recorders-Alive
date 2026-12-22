# Film tables (not in the repository)

`lfrprint` needs the Lasergraphics film calibration tables (`*.LFC`) and `film.ini` for the
recorder model in use. They are copyrighted Lasergraphics data and are not redistributed here.

Where to get them: RasterPlus installs them in `C:\Program Files\Graphx\RasterPlus\Lsrgrfx\`;
WinRascol's installer carries the same files. Copy `film.ini` and the tables whose prefix letter
matches the recorder (J = Personal LFR Plus, model 1008) into this folder, or point the GUI's "film.ini..." button at wherever they are.

Tables made by the calibration run (`J35cal_*.lfc`, `CAL_*`) are written here too.
