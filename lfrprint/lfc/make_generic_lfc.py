#!/usr/bin/env python3
"""make_generic_lfc.py - write a free, synthetic film table (.LFC) as a starting point for calibration.

The table is not copied from any vendor file. Its curves are a straight line in 16-bit exposure
with a black offset (see --offset), which is the shape these recorders need for negative film;
its exposure words are a middle-of-the-road guess for an ISO 100 colour negative. The calibration
roll (CALIBRATION.md) then finds the real exposure, colour balance and gamma for your film.

Usage: make_generic_lfc.py [options] OUTFILE.lfc
  --model N        recorder model code (default 1008 = Personal LFR Plus; `lfrprint identify` prints it)
  --maker TEXT     maker field (default KFRA)
  --desc TEXT      description, max 47 chars (default "35mm KFRA generic start, v1")
  --offset F       black offset as a fraction of full scale, 0..0.5 (default 0.22)
  --gamma F        curve exponent above the offset, 1.0 = straight line (default 1.0)
  --dpm4k R,G,B    4K exposure words (default 4300,2500,1900)
  --rep4k R,G,B    4K repetitions (default 2,1,1)
  --dpm2k R,G,B    2K exposure words (default 6400,3700,2800)
  --rep2k R,G,B    2K repetitions (default 2,1,1)
  --no-2k          write only the 4K record
File layout (big-endian): text header, directory at 0xAA (count, then per record: res, size, offset),
records of 0x64E bytes: words 0 size, 1 version, 2-3 width/height, 4-7 active area, 8 0x0100,
9 film gamma 8.8 (0x80), 10 model, 11 resolution code, 12 mirror, 13 film type, 14 mode,
15-17 balance, 0x12.. three 256-entry curves, 0x312-0x314 exposure words, 0x315-0x317 repetitions,
0x318 camera back.
"""
import struct, sys

def curve(offset, gamma):
    out = []
    for i in range(256):
        x = (i / 255.0) ** gamma
        v = int(round(65535 * (offset + (1 - offset) * x)))
        out.append(max(0, min(65535, v)))
    out[255] = 65535
    return out

def record(model, res, w, h, cur, dpm, rep):
    words = [0x64E, 1, w, h, 0, 0, w - 1, h - 1, 0x0100, 0x80, model, res, 0, 1, 0, 100, 100, 100]
    for c in range(3): words += cur
    words += list(dpm) + list(rep) + [0]
    b = struct.pack('>%dH' % len(words), *words)
    return b + b'\0' * (0x64E - len(b))

def main(argv):
    o = dict(model=1008, maker='KFRA', desc='35mm KFRA generic start, v1', offset=0.22, gamma=1.0,
             dpm4k=(4300, 2500, 1900), rep4k=(2, 1, 1), dpm2k=(6400, 3700, 2800), rep2k=(2, 1, 1), two_k=True)
    args = argv[1:]; out = None
    while args:
        a = args.pop(0)
        if a == '--no-2k': o['two_k'] = False
        elif a.startswith('--') and args:
            k, v = a[2:], args.pop(0)
            if k in ('model',): o[k] = int(v)
            elif k in ('offset', 'gamma'): o[k] = float(v)
            elif k in ('maker', 'desc'): o[k] = v
            elif k in ('dpm4k', 'rep4k', 'dpm2k', 'rep2k'): o[k] = tuple(int(x) for x in v.split(','))
            else: sys.exit('unknown option ' + a)
        else: out = a
    if not out: sys.exit(__doc__)
    cur = curve(o['offset'], o['gamma'])
    recs = []
    if o['two_k']: recs.append((0, record(o['model'], 0, 2048, 1365, cur, o['dpm2k'], o['rep2k'])))
    recs.append((1, record(o['model'], 1, 4096, 2731, cur, o['dpm4k'], o['rep4k'])))
    hdr = bytearray(0xAA)
    hdr[0:36] = b'Lasergraphics Film Calibration Table'
    struct.pack_into('>HHH', hdr, 0x28, 1, 1, o['model'])
    hdr[0x2E:0x2E + 32] = o['maker'].encode('ascii')[:31].ljust(32, b'\0')
    hdr[0x4E:0x4E + 48] = o['desc'].encode('ascii')[:47].ljust(48, b'\0')
    dirsz = 2 + 8 * len(recs); off = 0xAA + dirsz
    d = struct.pack('>H', len(recs))
    for res, r in recs:
        d += struct.pack('>HHI', res, len(r), off); off += len(r)
    with open(out, 'wb') as f:
        f.write(bytes(hdr) + d + b''.join(r for _, r in recs))
    print('wrote %s: %d record(s), model %d, offset %.2f gamma %.2f, 4K words %s rep %s' %
          (out, len(recs), o['model'], o['offset'], o['gamma'], o['dpm4k'], o['rep4k']))

if __name__ == '__main__':
    main(sys.argv)
