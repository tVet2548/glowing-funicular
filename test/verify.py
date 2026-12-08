#!/usr/bin/env python3
"""Checks produced files (needs `pip install av`).
   verify.py video <file> <top|bottom> <frames>        decoded picture: where the green marker is, frame count
   verify.py audio <file> <frames> <seconds> [min_db]  aac 44.1k stereo, AudioSpecificConfig, decodes, level, length
   verify.py lead <file> <seconds>                     silence before the sound starts (audio offset)
   verify.py clicks <file> <count> <tol_s> [first_s]           clicks of mkclicks.py sit at 0,1,2.. s (+-tol): no speed change, no shift, anywhere
   verify.py duration <file> <seconds> <tol_s>         video stream length (frames / fps)
   verify.py atoms <file> <front|back>                 moov before mdat (faststart) or after it
   verify.py tags <file> <bt709|smpte170m|none>        colour tags of the video stream
   verify.py luma <file> <x> <y> <expected> <tol>      Y (luma) value of the first frame at x,y
   verify.py same <a> <b>                              two videos decode to the same pictures
"""
import sys, math, subprocess, av

def video(path, marker, frames):
    c = av.open(path); first = None; n = 0
    for f in c.decode(video=0):
        first = first if first is not None else f.to_ndarray(format='rgb24'); n += 1
    green = lambda p: p[1] > 200 and p[0] < 90 and p[2] < 90
    top, bot = first[2, 2], first[-3, 2]
    ok = n == frames and (green(top) if marker == 'top' else green(bot)) and not (green(bot) if marker == 'top' else green(top))
    print(f"{'PASS' if ok else 'FAIL'} video {path}: frames={n} marker_at={marker}"); return ok

def audio(path, frames, seconds, min_db=-40.0):
    c = av.open(path); a = c.streams.audio[0]; x = a.codec_context
    msg = []
    if x.name != 'aac' or x.sample_rate != 44100 or x.channels != 2: msg.append(f"format {x.name} {x.sample_rate} {x.channels}")
    if len(x.extradata or b'') < 2: msg.append("no AudioSpecificConfig")
    n = sum(1 for _ in av.open(path).decode(video=0))
    if n != frames: msg.append(f"video frames {n} != {frames}")
    total = 0; sq = 0.0; peak = 0.0
    for f in av.open(path).decode(audio=0):
        s = f.to_ndarray().astype('float64').ravel(); total += s.size; sq += float((s * s).sum()); peak = max(peak, float(abs(s).max()))
    dur = total / 2 / 44100; rms = 20 * math.log10(max(math.sqrt(sq / max(total, 1)), 1e-9))
    if abs(dur - seconds) > 0.06: msg.append(f"audio {dur:.3f}s != {seconds}s")
    if rms < min_db: msg.append(f"too quiet {rms:.1f} dB")
    if peak > 1.05: msg.append(f"peak {peak:.2f} (clipping)")
    print(f"{'FAIL' if msg else 'PASS'} audio {path}: aac 44.1k stereo asc={len(x.extradata)}B audio={dur:.3f}s rms={rms:.1f}dB peak={peak:.2f} {'; '.join(msg)}")
    return not msg

def lead(path, seconds):
    t = None; pos = 0
    for f in av.open(path).decode(audio=0):
        x = abs(f.to_ndarray().astype('float64')).max(axis=0)   # planar float: (channels, samples) -> loudest channel per sample
        hit = (x > 0.05).nonzero()[0]
        if hit.size: t = (pos + hit[0]) / 44100; break
        pos += x.size
    ok = t is not None and abs(t - seconds) < 0.03
    print(f"{'PASS' if ok else 'FAIL'} lead {path}: sound starts at {t if t is None else round(t, 3)} s (expected {seconds})"); return ok

def clicks(path, count, tol, first=0.0):
    sig = []
    for f in av.open(path).decode(audio=0): sig.append(abs(f.to_ndarray().astype('float64')).max(axis=0))
    import numpy as np
    x = np.concatenate(sig) if sig else np.zeros(1); hits = (x > 0.2).nonzero()[0]; found = []
    for h in hits:
        if not found or h - found[-1] > 0.5 * 44100: found.append(int(h))
    t = [h / 44100 for h in found][:count]
    err = max((abs(a - (first + k)) for k, a in enumerate(t)), default=9.9)
    ok = len(t) >= count and err <= tol
    print(f"{'PASS' if ok else 'FAIL'} clicks {path}: {len(t)}/{count} found, worst error {err * 1000:.0f} ms (limit {tol * 1000:.0f}), last at {t[-1] if t else None}"); return ok

def duration(path, seconds, tol):
    c = av.open(path); v = c.streams.video[0]; n = sum(1 for _ in c.decode(video=0)); d = n / float(v.average_rate)
    ok = abs(d - seconds) <= tol and abs(float(c.duration) / 1e6 - seconds) <= tol
    print(f"{'PASS' if ok else 'FAIL'} duration {path}: {n} frames = {d:.3f} s, container {c.duration / 1e6:.3f} s (expected {seconds})"); return ok

def atoms(path, where):
    import struct
    order = []; data = open(path, 'rb').read(); i = 0
    while i + 8 <= len(data):
        size, kind = struct.unpack('>I4s', data[i:i + 8]); hdr = 8
        if size == 1: size = struct.unpack('>Q', data[i + 8:i + 16])[0]; hdr = 16
        if size == 0: size = len(data) - i
        order.append(kind.decode('latin1')); i += max(size, hdr)
    ok = 'moov' in order and 'mdat' in order and ((order.index('moov') < order.index('mdat')) == (where == 'front'))
    print(f"{'PASS' if ok else 'FAIL'} atoms {path}: {order} (moov expected {where} of mdat)"); return ok

def tags(path, want):
    out = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=color_space,color_primaries,color_transfer,color_range', '-of', 'default=nw=1', path], capture_output=True, text=True).stdout
    t = dict(l.split('=', 1) for l in out.split() if '=' in l)
    ok = (want == 'none' and all(v in ('', 'unknown', 'unspecified') for v in t.values())) or \
         (want != 'none' and t.get('color_space') == want and t.get('color_primaries') == want and t.get('color_transfer') == want and t.get('color_range') == 'tv')
    print(f"{'PASS' if ok else 'FAIL'} tags {path}: {t}"); return ok

def luma(path, x, y, expected, tol):
    f = next(av.open(path).decode(video=0)); v = int(f.to_ndarray(format='yuv420p')[y, x])
    ok = abs(v - expected) <= tol
    print(f"{'PASS' if ok else 'FAIL'} luma {path}: Y={v} at ({x},{y}), expected {expected}+-{tol}"); return ok

def same(a, b):
    import numpy as np
    fa = [f.to_ndarray(format='rgb24') for f in av.open(a).decode(video=0)]; fb = [f.to_ndarray(format='rgb24') for f in av.open(b).decode(video=0)]
    d = max((int(abs(x.astype('int16') - y.astype('int16')).max()) for x, y in zip(fa, fb)), default=0)
    ok = len(fa) == len(fb) and d <= 2
    print(f"{'PASS' if ok else 'FAIL'} same {a} / {b}: {len(fa)} vs {len(fb)} frames, max pixel difference {d}"); return ok

if __name__ == '__main__':
    a = sys.argv
    ok = {'video': lambda: video(a[2], a[3], int(a[4])), 'audio': lambda: audio(a[2], int(a[3]), float(a[4]), float(a[5]) if len(a) > 5 else -40.0),
          'lead': lambda: lead(a[2], float(a[3])), 'tags': lambda: tags(a[2], a[3]), 'luma': lambda: luma(a[2], int(a[3]), int(a[4]), int(a[5]), int(a[6])),
          'same': lambda: same(a[2], a[3]), 'atoms': lambda: atoms(a[2], a[3]), 'clicks': lambda: clicks(a[2], int(a[3]), float(a[4]), float(a[5]) if len(a) > 5 else 0.0), 'duration': lambda: duration(a[2], float(a[3]), float(a[4]))}[a[1]]()
    sys.exit(0 if ok else 1)
