# Calibrating a new film stock

[KFRA home](../README.md) · [Program guide](README.md) · **Calibrating a new film** · [Film testing plan](FILM-TESTING-PLAN.md) · [Film tables](lfc/README.md) · [SCSI logger](../scsilog/README.md) · [Contributing](../CONTRIBUTING.md) · [Changelog](../CHANGELOG.md)

The recorder knows nothing about film. Everything that makes a slide or negative come out right
is in the film table (.LFC): a tone curve per colour and three exposure words (DPM intensity for
red, green, blue). RasterPlus shipped tables for about 20 stocks of the late 1990s. For anything
else, run a calibration roll: a series of frames of the same test chart with varied exposure,
colour balance and gamma, each frame with its number and settings burned into the picture. After
development the frames that look right are read off, their numbers typed in, and the program writes
a new table plus a film.ini entry. The new film then appears in the Film list like the factory ones.

## 1. Plan the roll

In the GUI pick the closest existing film as the base (same maker and type if possible: a Fuji
negative table for a Fuji negative film, a Kodak slide table for a Kodak slide film), pick the
resolution, then **Calibration...**. With no original tables, the base is **35mm KFRA generic
start** (the free table for your recorder type in `lfc\`): it is set up for an ISO 100 colour negative, so the exposure
offset is simply the ISO difference (ISO 400: -2, ISO 200: -1, ISO 50: +1). Slide film on the
generic table: start at the same offsets and expect to need a second roll, because its curve shape
is made for negatives.

* **Run name**: short, letters/digits, e.g. `fuji400`. Used in file names and in the frame labels.
* **Exposure offset**: stops between the new film and the base table's film. ISO 400 on an ISO 100
  table: -2. ISO 50: +1. ISO 200: -1. This re-centres the ladder so the frames bracket the right range.
* **Frames**: exposure ladder (9 frames, 25 % to 400 % in half-stop steps), colour (6 frames, each
  channel +25 % and -20 %), gamma (4 frames: 350, 420, 600, 720). All three = 19 frames, which fits a
  24-exposure roll with room for a few real pictures.
* **Test image**: `testimages\30_evaluation_chart.png` (photo, gray steps, ColorChecker patches,
  primaries, ramp, line pairs). Any image works, but the chart is designed for this.

**Create plan and add the frames to the queue** writes `lfc\CAL_<name>.lfc` (the base table shifted
by the exposure offset) and `lfc\CAL_<name>.plan` (the frame list), and queues the frames. Start the
queue. Each frame is exposed with its own balance/gamma and the label in the bottom bar:

    #07 EXP bal 200/200/200 gamma 500  fuji400

Command-line equivalent:

    lfrprint cal plan --lfc lfc\J35superia_ez.lfc --name fuji400 --stops -2 testimages\30_evaluation_chart.png
    lfrprint cal print lfc\CAL_fuji400.plan --port 2 --target 4

## 2. Judge the film

Develop the roll normally (ask the lab not to "correct" anything). For
negatives, judge from a neutral scan or print; for slides, on a light table. Pick:

* from the **EXP** frames: the one with the best overall density. Clean separated shadow steps in
  the gray wedge, highlights not blown. If two are equally good, take both; the program averages.
* from the **COL** frames: whichever (if any) neutralises a cast in the gray wedge and the skin
  patches. If the EXP frames already look neutral, pick none.
* from the **GAM** frames: the one whose gray steps look evenly spaced; the checker patches in
  image 12 and the photo's midtones help. Pick none to keep the base curve.

Frame numbers are in the labels, so the order the lab returns them in does not matter.

## 3. Make the film

Calibration window, step 2: choose the plan, type the good frame numbers (`4,13,19`), a display
name (`35mm Fujifilm 400 C-41`), **Make film**. The program:

* takes the geometric mean of the picked exposure frames, the mean colour ratio of the picked
  colour frames and the mean gamma of the picked gamma frames;
* writes `lfc\J35cal_<name>.lfc` = the base table with the DPM intensity words multiplied by the
  resulting factors and the gamma baked into the curves;
* adds a `FilmN=` line to film.ini (previous copy kept as film.ini.bak) with defaults 100/100/100
  and 500, so the balance and gamma controls start centred for the new film.

Command line: `lfrprint cal fit lfc\CAL_fuji400.plan --good 4,13,19 --name "35mm Fujifilm 400 C-41"`.

Then print the chart once more with the new film at defaults to confirm, and keep the roll with the
new film's name on it. A second, finer round (e.g. +-1/3 stop) can be run with the new film as the base.

## Notes

* Balance multiplies the recorder's intensity words (as the original software does, seen in SCSI captures). Whether that is
  exactly linear in light on film has not been measured; the ladder makes that irrelevant because
  the pick is made by eye.
* The gamma frames change only the curve shape, not the exposure.
* CAL_* tables are temporary helpers; they can be deleted after the film is made. Plans are text.
* Everything happens in the `lfc` folder next to film.ini. Back it up now and then.

---

[KFRA home](../README.md) · [Program guide](README.md) · **Calibrating a new film** · [Film testing plan](FILM-TESTING-PLAN.md) · [Film tables](lfc/README.md) · [SCSI logger](../scsilog/README.md) · [Contributing](../CONTRIBUTING.md) · [Changelog](../CHANGELOG.md)
