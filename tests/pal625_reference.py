"""BT.1700-0, Annex 1 B, 625 PAL at 24 MHz. Independent of C counters."""
import numpy as np

H, F, N = 1536, 480000, 3840000


def black():
    # Use absolute sync events and masks, independent of C line layout.
    x = np.zeros(N, dtype='<f4')
    sync = set(range(0, N, H))
    for origin in range(0, N, F):
        for delta in range(-160, 320, 32):
            n = (origin + delta*24) % N
            sync.discard(n)
            width = 27.3 if 0 <= delta < 160 else 2.35
            x[n:n+round(width*24)] = -.3
    for n in sync:
        x[n:n+113] = -.3
    burst = np.ones(2500, dtype=bool)
    for origin, start in zip(range(0, 2500, 625), (-3, -4, -3, -4)):
        burst[(origin+start+np.arange(9)) % 2500] = False
        middle = origin + (309 if start == -3 else 310)
        burst[middle:middle+9] = False
    lines = np.flatnonzero(burst)
    t = lines[:, None]*H + np.arange(134, 188)
    # One colour cycle contains an integer number of subcarrier cycles.
    phase = 2*np.pi*((t*709379) % N)/N
    x[t] = .15*np.sin(phase + (-1.)**lines[:, None]*np.deg2rad(135))
    return x
