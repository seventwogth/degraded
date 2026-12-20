"""PAL B/G active-line experiment. All signal levels are in volts."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageOps

FS = 24_000_000
FSC = 4_433_618.75
H = FS // 15625
SYNC = round(4.7e-6 * FS)
BURST = slice(round(5.6e-6 * FS), round(7.85e-6 * FS))
ACTIVE = slice(round(10.5e-6 * FS), round(62.5e-6 * FS))
WIDTH = ACTIVE.stop - ACTIVE.start
HEIGHT = 256
OMEGA = 2 * np.pi * FSC / FS
Y_WEIGHTS = np.array([0.299, 0.587, 0.114])


def pattern():
    bars = np.array([[1, 1, 1], [1, 1, 0], [0, 1, 1], [0, 1, 0],
                     [1, 0, 1], [1, 0, 0], [0, 0, 1], [0, 0, 0]]) * 0.75
    rgb = np.empty((HEIGHT, WIDTH, 3))
    rgb[:128] = np.repeat(bars, WIDTH // 8, axis=0)
    t = np.arange(WIDTH) / FS
    # A horizontal sweep from 1 to 5 MHz, repeated identically on each line.
    rgb[128:] = (0.5 + 0.35 * np.sin(2*np.pi*(1e6*t + 2e6*t*t/(WIDTH/FS))))[:, None]
    return rgb


def lowpass(x, cutoff):
    """Centred windowed-sinc FIR along each line, with edge extension."""
    n = np.arange(-48, 49)
    kernel = np.sinc(2 * cutoff / FS * n) * np.hamming(len(n))
    kernel /= kernel.sum()
    return np.stack([np.convolve(np.pad(row, 48, mode="edge"), kernel, "valid")
                     for row in x])


def encode(rgb):
    y = rgb @ Y_WEIGHTS
    u = lowpass(0.493 * (rgb[..., 2] - y), 1.0e6)
    v = lowpass(0.877 * (rgb[..., 0] - y), 1.0e6)
    phase = OMEGA * np.arange(len(rgb) * H).reshape(-1, H)
    sign = 1 - 2 * (np.arange(len(rgb))[:, None] % 2)
    lines = np.zeros_like(phase)
    lines[:, :SYNC] = -0.3
    lines[:, BURST] = 0.15 * np.sin(phase[:, BURST] + sign * 3*np.pi/4)
    p = phase[:, ACTIVE]
    lines[:, ACTIVE] = 0.7 * (lowpass(y, 5e6) + u*np.sin(p) + sign*v*np.cos(p))
    return lines


def receive(lines):
    """Known row boundaries and PAL switch parity, phase fitted to received burst."""
    sign = 1 - 2 * (np.arange(len(lines))[:, None] % 2)
    p = OMEGA * np.arange(H)
    basis = np.stack((np.sin(p[BURST]), np.cos(p[BURST]), np.ones_like(p[BURST])))
    a, b, dc = np.linalg.lstsq(basis.T, lines[:, BURST].T, rcond=None)[0]
    if np.any(np.hypot(a, b) < 0.03):
        raise ValueError("Missing or weak colour burst")
    phase = p[ACTIVE] + np.arctan2(b, a)[:, None] - sign * 3*np.pi/4
    x = (lines[:, ACTIVE] - dc[:, None]) / 0.7
    u = lowpass(2*x*np.sin(phase), 1e6)
    v = sign * lowpass(2*x*np.cos(phase), 1e6)
    return x, phase, sign, np.stack((u, v), axis=-1)


def comb(uv):
    # Two lines apart, the PAL switch has the same polarity and the carrier
    # is nearly inverted. Symmetric averaging costs one line of lookahead.
    out = uv.copy()
    out[1:-1] = (uv[:-2] + uv[2:]) / 2
    return out


def rgb_from(x, phase, sign, uv):
    carrier = uv[..., 0]*np.sin(phase) + sign*uv[..., 1]*np.cos(phase)
    y = lowpass(x - carrier, 5e6)
    r = y + uv[..., 1] / 0.877
    b = y + uv[..., 0] / 0.493
    g = (y - 0.299*r - 0.114*b) / 0.587
    return np.stack((r, g, b), axis=-1)


def save_image(rgb, path):
    img = Image.fromarray(np.rint(255*np.clip(rgb, 0, 1)).astype(np.uint8))
    img.resize((768, 288), Image.Resampling.LANCZOS).save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", type=Path)
    parser.add_argument("--out", type=Path, default=Path("pal-out"))
    parser.add_argument("--echo", type=float, default=0, help="gain of 1 us echo")
    args = parser.parse_args()
    if args.image:
        with Image.open(args.image) as image:
            crop = ImageOps.fit(ImageOps.exif_transpose(image).convert("RGB"),
                                (768, 576), Image.Resampling.LANCZOS)
            rgb = np.asarray(crop.resize((WIDTH, HEIGHT), Image.Resampling.LANCZOS))/255
    else:
        rgb = pattern()
    lines = encode(rgb)
    stream = lines.ravel()
    lines = (stream + args.echo*np.pad(stream[:-24], (24, 0))).reshape(lines.shape)
    out = args.out
    out.mkdir(parents=True, exist_ok=True)
    lines.astype("<f4").tofile(out / "cvbs.f32")
    x, phase, sign, uv = receive(np.fromfile(out / "cvbs.f32", "<f4").reshape(-1, H))
    from scope import render
    render(out / "scope.svg", lines, uv)
    save_image(rgb, out / "source.png")
    np.savetxt(out / "line.csv", np.c_[np.arange(H)*1e6/FS, lines[0]],
               delimiter=",", header="time_us,volts", comments="")
    for name, chroma in (("single", uv), ("comb", comb(uv))):
        result = rgb_from(x, phase, sign, chroma)
        save_image(result, out / (name + ".png"))
        print(f"{name}: RGB RMSE = {np.sqrt(np.mean((result-rgb)**2)):.6f}")
        if not args.image:
            region = chroma[130:-2, 48:-48]
            print(f"  false chroma RMS = {np.sqrt(np.mean(np.sum(region**2, axis=-1))):.6f}")


if __name__ == "__main__":
    main()
