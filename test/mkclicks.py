#!/usr/bin/env python3
"""mkclicks.py <out> <seconds> <rate> <raw|wav>: stereo audio with a 30 ms 1 kHz click at every whole second (0, 1, 2 ...).
Sync tests read the clicks back from the muxed file: a click that is not at k seconds shows a speed change or a shift."""
import sys, wave
import numpy as np
out, sec, rate, kind = sys.argv[1], float(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
n = int(round(sec * rate)); x = np.zeros(n, dtype=np.float32)
burst = (0.8 * np.sin(2 * np.pi * 1000 * np.arange(int(0.03 * rate)) / rate)).astype(np.float32)
for k in range(int(sec)):
    i = k * rate
    x[i:i + len(burst)] = burst[:max(0, min(len(burst), n - i))]
st = np.stack([x, x], axis=1)
if kind == 'raw': st.astype('<f4').tofile(out)
else:
    with wave.open(out, 'wb') as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate); w.writeframes((st * 32767).astype('<i2').tobytes())
