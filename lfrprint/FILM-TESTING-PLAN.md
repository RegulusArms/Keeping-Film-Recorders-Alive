# Film testing plan — films in production (December 2026) and where to start each one

[KFRA home](../README.md) · [Program guide](README.md) · [Calibrating a new film](CALIBRATION.md) · **Film testing plan** · [Film tables](lfc/README.md) · [SCSI logger](../scsilog/README.md) · [Contributing](../CONTRIBUTING.md) · [Changelog](../CHANGELOG.md)

The recorder's 24 film tables are from 1996–2001. None of today's films has a table, but every
modern film has a close relative in the set, and the calibration run (CALIBRATION.md) corrects
the rest: exposure in half-stop steps, colour in ±25 % steps, gamma in four steps. This document
says, for each film on sale today, which table to start from and with what exposure offset
and colour centre, so the first roll already brackets the right range.

How the offset is derived: offset = log2(ISO of the table's film / ISO of the new film).
ISO 400 on a 100 table = -2.0; ISO 160 on 100 = -0.7; ISO 50 on 100 = +1.0.

Which tables exist (Personal LFR Plus, prefix J): slide: Elite II 100, Elite Chrome 100, EPP 100,
EPN 100, E100S, EOF, Provia 100F, Provia 100, Sensia II 100; negative: Gold 100 (+EZ), Vericolor
III (+EZ), Portra 160 NC (EZ), Portra 160 VC (EZ), Fuji NPS 160 (EZ), NS 160 (EZ), Superia 100
(EZ), SuperG / SuperG Plus 100, Konica Sinra 100; B&W: T-Max 100, Rapid Process Copy; other:
Fuji Digital Output Film. The "EZ" tables are 4K only. Provia 100F and Elite Chrome were in the
folder but missing from film.ini; they are listed now.

## Priority order

Based on what is most shot and most available in 2026 (sources at the end), and on how directly
a table applies. Do the first six first; they cover most of what gets loaded in practice.

| # | Film | Why first |
|---|------|-----------|
| 1 | Kodak Gold 200 | most popular colour negative; Gold 100 table is a direct ancestor |
| 2 | Kodak Portra 400 | the standard pro negative; Portra 160 NC table is a direct ancestor |
| 3 | Fujifilm 400 | first roll of the project; the common US consumer 400 |
| 4 | Fujifilm Provia 100F | still made and its exact table exists, so this is the control test |
| 5 | Kodak Ektachrome E100 | the only Kodak slide film; E100S table is its predecessor |
| 6 | Ilford HP5 Plus 400 | the most popular B&W |
| 7 | Kodak Ektar 100 | |
| 8 | Kodak Portra 160 | exact table (Portra 160 NC) |
| 9 | Kodak UltraMax 400 / ColorPlus 200 | |
| 10 | CineStill 800T | tungsten, needs the colour centre |
| 11 | Kodak Tri-X 400, T-Max 100/400 | |
| 12 | Harman Phoenix II | experimental film, expect two rounds |

## Colour negative (C-41)

Without the original tables, use **35mm KFRA generic start** (the one listed for your recorder type) as the start table for every film
below, with offset = the film's speed relative to ISO 100 in stops (ISO 400: -2, 200: -1, 50: +1)
and colour centre 100,100,100.

| Film | ISO | Start table | Offset | Colour centre | Notes |
|------|-----|-------------|--------|---------------|-------|
| Kodak Gold 200 | 200 | 35mm EZ Kodak Gold 100 (J35gold_ez) | -1.0 | 100,100,100 | 2K/4K both present |
| Kodak ColorPlus 200 | 200 | J35gold_ez | -1.0 | 100,100,100 | |
| Kodak UltraMax 400 | 400 | J35gold_ez | -2.0 | 100,100,100 | |
| Kodak Portra 160 | 160 | 35mm EZ Kodak Portra NC 160 (J35portnc_ez) | 0 | 100,100,100 | same film family; exposure ladder alone may do |
| Kodak Portra 400 | 400 | J35portnc_ez | -1.3 | 100,100,100 | |
| Kodak Portra 800 | 800 | J35portnc_ez | -2.3 | 100,100,100 | |
| Kodak Ektar 100 | 100 | 35mm EZ Kodak Portra VC 160 (J35portvc_ez) | +0.7 | 100,100,100 | VC = the saturated Portra; alt. J35gold_ez at 0 |
| Kodak Ektacolor Pro 400 / 800 (new 2026) | 400 / 800 | J35portnc_ez | -1.3 / -2.3 | 100,100,100 | pro portrait line, treat like Portra |
| Fujifilm 200 (US, Kodak-made) | 200 | J35gold_ez | -1.0 | 100,100,100 | reportedly Gold 200 under another name |
| Fujifilm 400 (US, Kodak-made) | 400 | 35mm EZ Fuji Superia 100 (J35superia_ez) | -2.0 | 100,100,100 | alt. J35gold_ez -2.0 if it behaves like UltraMax |
| Fujicolor 100 (Japan) | 100 | J35superia_ez | 0 | 100,100,100 | |
| Fujicolor Superia Premium 400 (Japan) | 400 | J35superia_ez | -2.0 | 100,100,100 | |
| CineStill 50D | 50 | J35portnc_ez | +1.7 | 100,100,100 | Vision3 50D without remjet; expect halation around highlights |
| CineStill 400D | 400 | J35portnc_ez | -1.3 | 100,100,100 | |
| CineStill 800T | 800 | J35portnc_ez | -2.3 | 100,100,60 | tungsten balanced: more blue-sensitive, so less blue exposure; colour stage essential |
| Kodak Vision3 250D / 500T respools | 250 / 500 | J35portnc_ez | -0.6 / -1.6 | 100,100,100 / 100,100,60 | remjet must be removed by the lab (ECN-2 or CineStill-style) |
| Harman Phoenix II | 200 | J35gold_ez | -1.0 | 100,100,100 | strong crossover and contrast; run all stages, expect a second round |
| Lomography CN 100 / 400 / 800 | 100 / 400 / 800 | J35gold_ez | 0 / -2.0 / -3.0 | 100,100,100 | 800: the ladder reaches it because the offset re-centres the table |

## Slide (E-6)

Slides are what this recorder was built for and the only case where the table's colour matters
directly (no scanner or printer corrects a slide). Run all three stages, judge on a light table.

| Film | ISO | Start table | Offset | Colour centre | Notes |
|------|-----|-------------|--------|---------------|-------|
| Fujifilm Provia 100F | 100 | 35mm Fuji Provia 100F (J35PROVF) | 0 | 100,100,100 | exact table; a good result here validates the whole method |
| Kodak Ektachrome E100 | 100 | 35mm Kodak E100S (J35e100s) | 0 | 100,100,100 | alt. Elite Chrome 100 (J35elitchrm), Elite II 100 (J35ELIT2) |
| Fujifilm Velvia 50 | 50 | J35PROVF | +1.0 | 100,100,100 | much more contrast and saturation: gamma stage matters; expect gamma below 500 |
| Fujifilm Velvia 100 | 100 | J35PROVF | 0 | 100,100,100 | as above; availability intermittent |

## Black and white

B&W film sees all three passes on one emulsion, so the colour stage is pointless: untick it. The
R/G/B balance only shares the exposure among the passes. Use the exposure ladder and the gamma
frames (B&W negatives can take a lot of contrast adjustment; gamma is the control). The only
B&W table is T-Max 100 (J35TMAX, 2K/4K).

| Film | ISO | Start table | Offset | Notes |
|------|-----|-------------|--------|-------|
| Ilford HP5 Plus, Kodak Tri-X, Kodak T-Max 400, Ilford Delta 400, Kentmere 400, Fomapan 400, Ilford XP2 Super (C-41) | 400 | J35TMAX | -2.0 | |
| Kodak T-Max 100, Ilford Delta 100, Fujifilm Acros II, Kentmere 100, Fomapan 100 | 100 | J35TMAX | 0 | T-Max 100 is the exact table |
| Ilford FP4 Plus | 125 | J35TMAX | -0.3 | |
| Fomapan 200 | 200 | J35TMAX | -1.0 | |
| Ilford Pan F Plus | 50 | J35TMAX | +1.0 | |
| Ilford Delta 3200 | 3200 (true ~1000) | J35TMAX | -3.3 | |
| Kodak T-Max P3200 | 3200 (true ~800) | J35TMAX | -3.0 | |
| Ilford Ortho Plus | 80 | J35TMAX | +0.3 | orthochromatic: blind to red, the red pass adds nothing; expect the ladder to look about one stop slower than the offset suggests |

## Running a film

1. In the GUI select the start table as the film and 4K, open Calibration..., enter name, offset,
   colour centre, stages (B&W: exposure + gamma only), create the plan, start the queue.
2. Tick "SCSI trace" for the first calibration roll of each film type (slide, negative, B&W) so a
   failed frame can be analysed; not needed afterwards.
3. Have the lab process normally and ask for no corrections. For negatives judge from a flat
   scan; for slides on a light table; for B&W on a light table or flat scan.
4. Pick the good frames, Make film, print the chart once more with the new film at defaults.
5. Record the result below. The fit factors in the log line are the film's "speed" on this
   recorder and are worth keeping even if the table is lost.

## Results log

| Date | Film | Base table | Offset / centre | Plan | Good frames | Result (factors, gamma) | Verdict |
|------|------|------------|-----------------|------|-------------|--------------------------|---------|
| | Fujifilm 400 | J35superia_ez | -2.0 / 100,100,100 | CAL_fuji400 | | | |

## Sources for the 2026 film list

Analogue Wonderland, "2026's best colour film stocks"; Camera Lookout, "Best 35mm film in 2026";
Amateur Photographer, best 35mm colour and B&W stocks; pellica.app, "Does Fujifilm still make
film? Discontinued films in 2026" (Fujifilm US list: Fujifilm 200, 400, Velvia 50, Velvia 100,
Provia 100F, Acros II); Analog Photo Day, "Fujifilm film news, early 2026"; Wikipedia, Fujifilm
Superia (discontinued 2024, replaced by Kodak-made Fujifilm 400). Reviewer lists, not sales data.

---

[KFRA home](../README.md) · [Program guide](README.md) · [Calibrating a new film](CALIBRATION.md) · **Film testing plan** · [Film tables](lfc/README.md) · [SCSI logger](../scsilog/README.md) · [Contributing](../CONTRIBUTING.md) · [Changelog](../CHANGELOG.md)
