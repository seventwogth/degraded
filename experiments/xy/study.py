"""XY-01. Equal time, equal charge and one contour with four drive schedules."""
import argparse
import csv
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from scope import SIDE, read_wav, render, screen, write_wav

HERE = Path(__file__).resolve().parent
RATE, TIPS, SECTOR = 48000, 24, 400
PERIOD, WINDOW, DARK = TIPS*SECTOR, 200, 12
STEPS = PERIOD//WINDOW
SETTINGS = dict(decay_ms=8, sigma_px=1.2, bandwidth_hz=0)
MODES = ("uniform", "brake", "hold", "level")
HOLD, DEPTH = 96, .84


def path():
    # One closed curve with 24 equivalent extrema, starting at the north tip.
    angle = np.linspace(0, 2*np.pi, PERIOD*32+1)
    curve = 1j*(.55*np.exp(7j*angle)+.33*np.exp(-17j*angle))
    distance = np.r_[0, np.cumsum(np.abs(np.diff(curve)))]
    return curve, distance/distance[-1]


def drive(mode, curve, distance):
    u = np.arange(SECTOR+1)/SECTOR
    if mode in ("brake", "level"):
        progress = u - DEPTH*np.sin(2*np.pi*u)/(2*np.pi)
    elif mode == "hold":
        progress = np.maximum(0, u*SECTOR-HOLD)/(SECTOR-HOLD)
    else:
        progress = u
    # Pairs specify the ends of intervals. At steady state the previous pair
    # at the beginning of the period is exactly the last one of the contour.
    s = ((np.arange(TIPS)[:, None]+progress[1:])/TIPS).ravel()
    contour = np.interp(s, distance, curve)
    xy = np.column_stack([contour.real, contour.imag])
    z = .5*SECTOR*np.diff(progress) if mode == "level" else np.full(SECTOR, .5)
    return xy, np.tile(z, TIPS).astype("<f4")


def region():
    y, x = np.indices((SIDE, SIDE))
    cx, cy = (SIDE-1)/2, (SIDE-1)/2-.88*SIDE/2
    return (x-cx)**2+(y-cy)**2 <= 8**2


def measure(dose, base):
    tip = dose[region()]
    return dict(total_ms=float(np.sum(dose, dtype=float)*1e3),
                tip_us=float(np.sum(tip, dtype=float)*1e6), peak_us=float(tip.max()*1e6),
                moved_pct=float(50*np.sum(np.abs(dose-base), dtype=float)/np.sum(base, dtype=float)))


def case(exe, out, mode, xy, z):
    wav = out/(mode+".wav")
    write_wav(wav, np.tile(xy, (10, 1)), RATE)
    np.tile(z, 10).tofile(out/(mode+"-z.f32"))
    # Drive the instrument from the PCM samples actually stored on disk.
    pairs, rate = read_wav(wav)
    pairs = pairs[:2*PERIOD]
    current = np.tile(z, 2)
    with tempfile.TemporaryDirectory() as tmp:
        energy, light = render(exe, Path(tmp), mode, pairs, rate, current,
                               window=WINDOW, dark=DARK, **SETTINGS)
        dose = energy[STEPS:2*STEPS].sum(axis=0, dtype=float)
        emitted = light[STEPS:2*STEPS].sum(axis=0, dtype=float)
        dose.astype("<f4").tofile(out/(mode+"-dose.f32"))
        emitted.astype("<f4").tofile(out/(mode+"-light.f32"))
        screen(dose).save(out/(mode+"-dose.png"))
        screen(emitted).save(out/(mode+"-light.png"))
        for n, plane in enumerate(light[STEPS:]):
            screen(plane).save(out/f"{mode}-{n:02d}.png")
        (out/(mode+".csv")).write_bytes((Path(tmp)/(mode+".csv")).read_bytes())
        del energy, light, plane
        blurred, _ = render(exe, Path(tmp), "soft", pairs, rate, current, window=PERIOD,
                            **dict(SETTINGS, sigma_px=3))
        screen(blurred[1]).save(out/(mode+"-soft.png"))
        del blurred, _
    return pairs[:PERIOD], dose


def preview(out):
    board = Image.new("RGB", (1512, 610), "#101414")
    draw = ImageDraw.Draw(board)
    try:
        font = ImageFont.truetype("DejaVuSansMono.ttf", 22)
    except OSError:
        font = ImageFont.load_default()
    for i, (mode, caption) in enumerate(zip(("uniform", "brake", "hold"),
                                             ("UNIFORM", "SLOW TURNS", "2 ms HOLD"), strict=True)):
        x = 24+496*i
        draw.text((x, 22), f"0{i+1}   {caption}", "#7af2bc", font=font)
        with Image.open(out/(mode+"-dose.png")) as frame:
            board.paste(frame.resize((472, 472), Image.Resampling.LANCZOS), (x, 68))
    draw.text((24, 559), "DEGRADED    /    XY-01", "#e2e7e7", font=font)
    draw.text((1016, 559), "48 kHz   /   200 ms   /   24 TIPS", "#acb4b5", font=font)
    board.save(out/"preview.jpg", quality=94)


def experiment(exe, out):
    out.mkdir(parents=True, exist_ok=False)
    curve, distance = path()
    rows, traces = [], {}
    for mode in MODES:
        xy, z = drive(mode, curve, distance)
        pcm, dose = case(exe, out, mode, xy, z)
        if mode == "uniform":
            base = dose
        row = dict(mode=mode, **measure(dose, base))
        rows.append(row)
        traces[mode] = dict(xy=np.rint(pcm*32768).astype(int).tolist(),
                            z=z[:SECTOR].astype(float).round(6).tolist())
        print(mode, f"total {row['total_ms']:.4f} ms, top {row['tip_us']:.3f} us", flush=True)
    with (out/"metrics.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=rows[0])
        writer.writeheader()
        writer.writerows(rows)
    params = dict(model="XY-01", rate=RATE, sector=SECTOR, tips=TIPS, window=WINDOW,
                  dark=DARK, hold=HOLD, depth=DEPTH, **SETTINGS)
    (out/"settings.json").write_text(json.dumps(params, indent=2)+"\n")
    preview(out)
    return dict(settings=params, rows=rows, traces=traces)


def publish(out, data, movie):
    template = (HERE/"gallery.html").read_text(encoding="utf-8")
    payload = json.dumps(dict(data, movie=movie), allow_nan=False)
    (out/"index.html").write_text(template.replace("__DATA__", payload), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xy", type=Path, help="path to degraded_xy")
    parser.add_argument("--out", type=Path, default=Path("degraded-out/xy"))
    parser.add_argument("--movie", action="store_true", help="add a 12 s stereo score and MP4")
    args = parser.parse_args()
    try:
        exe = args.xy.resolve()
        data = experiment(exe, args.out)
        if args.movie:
            from etude import movie
            movie(exe, args.out)
        publish(args.out, data, args.movie)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.error(str(error))
