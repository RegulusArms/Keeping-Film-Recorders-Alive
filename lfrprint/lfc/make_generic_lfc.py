#!/usr/bin/env python3
"""make_generic_lfc.py - write free, synthetic film tables (.LFC) as a starting point for calibration.

The tables are not copied from any vendor file. Each curve is a straight line in 16-bit exposure
with a black offset (see --offset), which is the shape these recorders need for negative film;
the exposure words are a middle-of-the-road guess for an ISO 100 colour negative on that recorder
type. The calibration roll (CALIBRATION.md) then finds the real exposure, colour balance and gamma
for your film. One preset exists per recorder type (model code, resolutions, frame sizes, exposure
words); `--list` shows them.

Usage: make_generic_lfc.py [options] OUTFILE.lfc      one table (default preset: Personal LFR Plus)
       make_generic_lfc.py --all [DIR]                 every preset plus a film.ini listing them
       make_generic_lfc.py --list                      show the presets
  --recorder NAME  preset to start from, e.g. "Mark III DPM" (case-insensitive)
  --model N        override the recorder model code (`lfrprint identify` prints it)
  --maker TEXT     maker field (default KFRA)
  --desc TEXT      description, max 47 chars (default "35mm KFRA generic start (<recorder>), v1")
  --offset F       black offset as a fraction of full scale, 0..0.5 (preset default, 0.22 for the Personal LFR Plus)
  --gamma F        curve exponent above the offset, 1.0 = straight line (default 1.0)
  --dpm2k R,G,B    --rep2k R,G,B   2K exposure words / repetitions   (likewise --dpm4k --rep4k,
  --dpm8k --rep8k, --dpm16k --rep16k; a resolution the preset lacks is added when both are given)
  --no-2k          leave out the 2K record
File layout (big-endian): text header, directory at 0xAA (count, then per record: res, size, offset),
records of 0x64E bytes: words 0 size, 1 version, 2-3 width/height, 4-7 active area, 8 0x0100,
9 film gamma 8.8 (0x80), 10 model, 11 resolution code, 12 mirror, 13 film type, 14 mode,
15-17 balance, 0x12.. three 256-entry curves, 0x312-0x314 exposure words, 0x315-0x317 repetitions,
0x318 camera back.
"""
import os, struct, sys

# resolution code -> 35mm frame size
GEOMETRY = {0: (2048, 1365), 1: (4096, 2731), 2: (8192, 5462), 3: (16384, 10924)}
RES_NAME = {0: '2k', 1: '4k', 2: '8k', 3: '16k'}

# recorder type -> (model code, file name, black offset, {res: (exposure words, repetitions)})
# Recorder types that share a model code share one table.
PRESETS = [
    ('Personal LFR Plus', 1008, 'KFRA_generic.lfc', 0.22,
     {0: ((6400, 3700, 2800), (2, 1, 1)), 1: ((4300, 2500, 1900), (2, 1, 1))}),
    ('Personal LFR', 1003, 'KFRA_generic_PersonalLFR.lfc', 0.03,
     {0: ((8100, 5900, 3200), (5, 2, 2)), 1: ((5300, 1400, 800), (2, 2, 2))}),
    ('Personal LFR Pro', 1003, 'KFRA_generic_PersonalLFR.lfc', 0.03,
     {0: ((8100, 5900, 3200), (5, 2, 2)), 1: ((5300, 1400, 800), (2, 2, 2))}),
    ('LFR X', 1004, 'KFRA_generic_LFRX.lfc', 0.03,
     {0: ((8100, 5900, 3200), (5, 2, 2)), 1: ((5300, 1400, 800), (2, 2, 2))}),
    ('LFR X-95', 1009, 'KFRA_generic_LFRX95.lfc', 0.22,
     {0: ((6400, 3700, 2800), (2, 1, 1)), 1: ((4300, 2500, 1900), (2, 1, 1))}),
    ('Mark II', 1002, 'KFRA_generic_MarkII.lfc', 0.02,
     {0: ((10400, 7400, 7000), (1, 1, 1)), 1: ((4600, 2400, 2900), (1, 1, 1))}),
    ('Mark II DPM', 1006, 'KFRA_generic_MarkIIDPM.lfc', 0.21,
     {0: ((5000, 5200, 2500), (2, 2, 1)), 1: ((2900, 2400, 1100), (1, 1, 1))}),
    ('Mark III', 1005, 'KFRA_generic_MarkIII.lfc', 0.02,
     {0: ((10400, 7400, 7000), (1, 1, 1)), 1: ((4600, 2400, 2900), (1, 1, 1)), 2: ((1400, 700, 800), (1, 1, 1))}),
    ('Mark III DPM', 1007, 'KFRA_generic_MarkIIIDPM.lfc', 0.21,
     {0: ((5000, 5200, 2500), (2, 2, 1)), 1: ((2900, 2400, 1100), (1, 1, 1)), 2: ((800, 650, 260), (1, 1, 1))}),
    ('Mark V DPM', 1010, 'KFRA_generic_MarkVDPM.lfc', 0.24,
     {1: ((1500, 3300, 3000), (1, 1, 1)), 2: ((390, 830, 800), (1, 1, 1))}),
    ('Mark VI DPM', 1013, 'KFRA_generic_MarkVIDPM.lfc', 0.24,
     {1: ((1500, 3300, 3000), (1, 1, 1)), 2: ((390, 830, 800), (1, 1, 1)), 3: ((110, 400, 340), (1, 1, 1))}),
]
FILM_DISPLAY = '35mm KFRA generic start'

def curve(offset, gamma):
    out = []
    for i in range(256):
        x = (i / 255.0) ** gamma
        v = int(round(65535 * (offset + (1 - offset) * x)))
        out.append(max(0, min(65535, v)))
    out[255] = 65535
    return out

def record(model, res, cur, dpm, rep):
    w, h = GEOMETRY[res]
    words = [0x64E, 1, w, h, 0, 0, w - 1, h - 1, 0x0100, 0x80, model, res, 0, 1, 0, 100, 100, 100]
    for c in range(3): words += cur
    words += list(dpm) + list(rep) + [0]
    b = struct.pack('>%dH' % len(words), *words)
    return b + b'\0' * (0x64E - len(b))

def write_lfc(out, model, maker, desc, offset, gamma, exposures):
    cur = curve(offset, gamma)
    recs = [(res, record(model, res, cur, dpm, rep)) for res, (dpm, rep) in sorted(exposures.items())]
    hdr = bytearray(0xAA)
    hdr[0:36] = b'Lasergraphics Film Calibration Table'
    struct.pack_into('>HHH', hdr, 0x28, 1, 1, model)
    hdr[0x2E:0x2E + 32] = maker.encode('ascii')[:31].ljust(32, b'\0')
    hdr[0x4E:0x4E + 48] = desc.encode('ascii')[:47].ljust(48, b'\0')
    dirsz = 2 + 8 * len(recs); off = 0xAA + dirsz
    d = struct.pack('>H', len(recs))
    for res, r in recs:
        d += struct.pack('>HHI', res, len(r), off); off += len(r)
    with open(out, 'wb') as f:
        f.write(bytes(hdr) + d + b''.join(r for _, r in recs))
    print('wrote %s: model %d, offset %.2f gamma %.2f, %s' % (out, model, offset, gamma,
          ', '.join('%s %s rep %s' % (RES_NAME[res].upper(), '/'.join(map(str, dpm)), '/'.join(map(str, rep)))
                    for res, (dpm, rep) in sorted(exposures.items()))))

def find_preset(name):
    for p in PRESETS:
        if p[0].lower() == name.lower(): return p
    sys.exit('unknown recorder %r; --list shows the presets' % name)

def write_all(d):
    os.makedirs(d, exist_ok=True)
    done = set()
    for name, model, fn, offset, exp in PRESETS:
        if fn in done: continue
        done.add(fn)
        write_lfc(os.path.join(d, fn), model, 'KFRA', '35mm KFRA generic start (%s), v1' % name, offset, 1.0, exp)
    ini = os.path.join(d, 'film.ini')
    with open(ini, 'w', newline='\r\n') as f:
        f.write('; film.ini - film list for KFRA (lfrprint / lfrgui). Same format as the original RasterPlus film.ini:\n'
                '; one section per recorder type, NumFilms, then\n'
                '; FilmN=display name,internal name,table file,secondary table,R,G,B balance,gamma,film type,can delete\n'
                '; Tables must sit in the same folder as this file. Calibration runs append their films here.\n'
                '; Every section starts with the free KFRA generic table for that recorder type\n'
                '; (made by make_generic_lfc.py --all). The original film.ini can live in this folder under\n'
                '; another name (e.g. film-rasterplus.ini); the film.ini... button in the GUI opens any .ini film list.\n')
        for name, model, fn, offset, exp in PRESETS:
            f.write('\n[Lasergraphics %s]\nNumFilms=1\nFilm0=%s,%s,%s,%s,100,100,100,500,0,0\n'
                    % (name, FILM_DISPLAY, os.path.splitext(fn)[0], fn, fn))
    print('wrote %s: %d recorder types' % (ini, len(PRESETS)))

def main(argv):
    args = argv[1:]; out = None; preset = PRESETS[0]
    o = dict(model=None, maker='KFRA', desc=None, offset=None, gamma=1.0, two_k=True, all_dir=None)
    dpm = {}; rep = {}
    if '--list' in args:
        for name, model, fn, offset, exp in PRESETS:
            print('%-18s model %d  %-30s offset %.2f  %s' % (name, model, fn, offset, ' '.join(RES_NAME[r].upper() for r in sorted(exp))))
        return
    while args:
        a = args.pop(0)
        if a == '--no-2k': o['two_k'] = False
        elif a == '--all': o['all_dir'] = args.pop(0) if args and not args[0].startswith('--') else '.'
        elif a.startswith('--') and args:
            k, v = a[2:], args.pop(0)
            if k == 'recorder': preset = find_preset(v)
            elif k == 'model': o[k] = int(v)
            elif k in ('offset', 'gamma'): o[k] = float(v)
            elif k in ('maker', 'desc'): o[k] = v
            elif k[:3] == 'dpm' and k[3:] in RES_NAME.values(): dpm[[r for r, n in RES_NAME.items() if n == k[3:]][0]] = tuple(int(x) for x in v.split(','))
            elif k[:3] == 'rep' and k[3:] in RES_NAME.values(): rep[[r for r, n in RES_NAME.items() if n == k[3:]][0]] = tuple(int(x) for x in v.split(','))
            else: sys.exit('unknown option ' + a)
        else: out = a
    if o['all_dir'] is not None: return write_all(o['all_dir'])
    if not out: sys.exit(__doc__)
    name, model, fn, offset, exp = preset
    exposures = {res: (d, r) for res, (d, r) in exp.items()}
    for res in set(dpm) | set(rep):
        base = exposures.get(res, (None, (1, 1, 1)))
        d = dpm.get(res, base[0]); r = rep.get(res, base[1])
        if d is None: sys.exit('--dpm%s is needed to add a %s record' % (RES_NAME[res], RES_NAME[res].upper()))
        exposures[res] = (d, r)
    if not o['two_k']: exposures.pop(0, None)
    write_lfc(out, o['model'] if o['model'] is not None else model, o['maker'],
              o['desc'] or '35mm KFRA generic start (%s), v1' % name,
              o['offset'] if o['offset'] is not None else offset, o['gamma'], exposures)

if __name__ == '__main__':
    main(sys.argv)
