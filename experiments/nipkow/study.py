"""One 30-line mechanical transmission, replayed on four free-running receivers."""
import argparse
import csv
import json
from pathlib import Path
import subprocess

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageOps

HERE = Path(__file__).resolve().parent
W, H = 224, 448
RATE, WINDOW, FRAMES = 96000, 7680, 51
HOLES, PITCH = 30, 256
TX = dict(rpm=750, phase=0, diameter_mm=.62, cutoff_hz=12000)
MODES = {"sync": dict(TX), "offset": dict(TX, phase=.25),
         "slow": dict(TX, rpm=749), "fast": dict(TX, rpm=751)}
# One palette and one exposure for every screen, including the reference field.
LEVEL = np.arange(256) / 255
PALETTE = np.rint(np.stack((255*LEVEL, 165*LEVEL**1.4, 76*LEVEL**1.8), axis=1)).astype("uint8")
WHITE_SECONDS = 34e-6
Y = (np.arange(H)+.5)/10
MIDDLE = 15
RADIUS = 245.15 - MIDDLE*.7


def source(path):
    with Image.open(path or HERE / "portrait.jpg") as image:
        gray = ImageOps.exif_transpose(image).convert("L")
    if not path:
        gray = gray.crop((198, 116, 506, 732))
    fitted = ImageOps.fit(gray, (W, H), Image.Resampling.LANCZOS)
    return ImageOps.autocontrast(fitted, cutoff=1)


def run(exe, mode, src, dst, settings, **options):
    cmd = [exe, mode, src, dst]
    for key, value in {**settings, **options}.items():
        cmd.extend(["--" + key.replace("_", "-"), value])
    with dst.with_suffix(".csv").open("wb") as log:
        subprocess.run(list(map(str, cmd)), stdout=log, check=True)
    return np.genfromtxt(dst.with_suffix(".csv"), delimiter=",", names=True, ndmin=1)


def screen(frame):
    level = np.sqrt(np.clip(frame/WHITE_SECONDS, 0, 1))
    image = Image.fromarray(np.rint(255*level).astype("uint8"))
    image.putpalette(PALETTE.tobytes())
    return image


def profile(frame):
    # Track the central aperture along its actual arc. Three cells across the trace.
    x = np.floor(10*(np.sqrt(RADIUS**2-(22.4-Y)**2)-223.3)).astype(int)
    return frame[np.arange(H)[:, None], x[:, None]+np.arange(-1, 2)].mean(1)


def boundary(frame, reference):
    """Centroid of the light deficit. No motor phase or speed available here."""
    missing = np.clip(1-profile(frame)/reference, 0, 1)
    inside = np.flatnonzero(missing[10:-10] > .5) + 10
    if not len(inside) or inside[0] < 20 or inside[-1] >= H-20:
        return None
    span = slice(inside[0]-9, inside[-1]+10)
    return float(np.average(Y[span], weights=missing[span]))


def predict(n, config):
    # Find the nearest pair of transmitter sweeps at the receiver's 16th sweep.
    rate = config["rpm"]*HOLES/60
    mid = n*HOLES + MIDDLE + .5
    gap = round((mid-config["phase"])/rate*375)
    pitch = 2*np.pi/HOLES
    # Adjacent holes have different radii. With a rectangular stop, they take
    # unequal times to cover the distance from the centre to the window edge.
    before = np.arcsin(22.4/(245.15-.7*((gap-1) % HOLES)))
    after = np.arcsin(22.4/(245.15-.7*(gap % HOLES)))
    correction = (before-after)/(2*pitch)
    # Centroid of the discrete first-order detector and lamp impulse responses.
    delay = sum(1/np.expm1(2*np.pi*c["cutoff_hz"]/RATE)/RATE
                for c in (TX, config) if c["cutoff_hz"])
    def height(step):
        angle = (rate*(step/375+delay)+config["phase"]-mid)*pitch
        return float(22.4 - RADIUS*np.sin(angle))

    return height(gap), height(gap+correction)


def statistics(name, config, tx, rx, fields, reference):
    for n, (a, b, frame) in enumerate(zip(tx, rx, fields, strict=True)):
        y = boundary(frame, reference)
        nominal, predicted = predict(n, config)
        yield dict(mode=name, window=n, start_s=n*WINDOW/RATE,
                   tx_steps=float(a["phase_start_steps"]), rx_steps=float(b["phase_start_steps"]),
                   delta_steps=float(b["phase_start_steps"]-a["phase_start_steps"]),
                   pitch_y_mm=nominal, expected_y_mm=predicted, observed_y_mm=y,
                   error_mm=None if y is None else y-predicted)


def write_rows(path, rows):
    with path.open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=rows[0])
        writer.writeheader()
        writer.writerows(rows)


def preview(out, n):
    board = Image.new("RGB", (1280, 800), "#101414")
    draw = ImageDraw.Draw(board)
    orange = "#ff9956"

    def label(x, y, text, size, color="#e2e7e7"):
        try:
            face = ImageFont.truetype("DejaVuSansMono.ttf", size)
        except OSError:
            face = ImageFont.load_default()
        draw.text((x, y), text, color, font=face)

    label(44, 24, "DEGRADED    /    DISC-01", 26)
    label(800, 26, "30 LINES     12.5 Hz     80 ms", 23, "#a8b4b4")
    draw.line((44, 78, 1236, 78), "#495555")
    for j, name in enumerate(("source", "sync", "slow", "fast")):
        x = 44+304*j
        if j == 0:
            path, text = "portrait.png", "SOURCE"
        else:
            path = f"portrait-{name}-{n:02d}.png"
            text = f"{MODES[name]['rpm']} RPM  /  {name.upper()}"
        label(x, 96, text, 21, orange if j>1 else "#e2e7e7")
        with Image.open(out/path) as image:
            board.paste(image.convert("RGB").resize((280, 560), Image.Resampling.LANCZOS), (x, 138))
    label(44, 733, f"{n*WINDOW/RATE:.2f} s", 25, orange)
    draw.line((190, 750, 1236, 750), "#495555", 3)
    end = 190 + round(1046*n/(FRAMES-1))
    draw.line((190, 750, end, 750), orange, 3)
    draw.ellipse((end-6, 744, end+6, 756), orange)
    return board


def publish(out, rows, movie, custom):
    signals = {}
    for kind in ("white", "portrait"):
        v = np.fromfile(out/f"{kind}-volts.f32", "<f4").reshape(FRAMES, WINDOW)
        # Keep the startup transient. The stationary source repeats after it.
        if not np.all(v[1:] == v[1]):
            raise ValueError("Expected a periodic stationary source")
        signals[kind] = v[:2].astype(float).round(6).tolist()
    payload = dict(modes=MODES, rows=rows, signals=signals, custom=custom)
    html = (HERE/"gallery.html").read_text(encoding="utf-8")
    (out/"index.html").write_text(html.replace("__DATA__", json.dumps(payload, allow_nan=False)),
                                  encoding="utf-8")
    preview(out, 6).save(out/"preview.jpg", quality=94)
    if movie:
        cmd = ["ffmpeg", "-v", "error", "-n", "-f", "rawvideo", "-pix_fmt", "rgb24",
               "-s", "1280x800", "-framerate", "25/2", "-i", "-", "-an", "-c:v", "libx264",
               "-crf", "14", "-pix_fmt", "yuv420p", "-movflags", "+faststart", out/"nipkow.mp4"]
        with subprocess.Popen(cmd, stdin=subprocess.PIPE) as process:
            for n in range(FRAMES):
                process.stdin.write(preview(out, n).tobytes())
        if process.returncode:
            raise subprocess.CalledProcessError(process.returncode, cmd)


def experiment(exe, out, photo):
    portrait = source(photo)
    out.mkdir(parents=True, exist_ok=False)
    portrait.save(out / "portrait.png")
    Image.new("L", (W, H), 255).save(out / "white.png")
    params = dict(model="DISC-01", sample_rate=RATE, window=WINDOW, windows=FRAMES,
                  tx=TX, receivers=MODES, white_seconds=WHITE_SECONDS,
                  source=photo.name if photo else "LC-DIG-ds-18076")
    (out / "settings.json").write_text(json.dumps(params, indent=2) + "\n")
    rows = []
    for kind in ("white", "portrait"):
        light = out / f"{kind}-light.f32"
        signal = out / f"{kind}-volts.f32"
        values = np.ones((H, W)) if kind == "white" else (np.asarray(portrait)/255)**2.2
        values.astype("<f4").tofile(light)
        tx = run(exe, "transmit", light, signal, TX, frames=FRAMES)
        # Each receiver opens the same voltage file. Only the disc settings change.
        for name, config in MODES.items():
            raster = out / f"{kind}-{name}.f32"
            rx = run(exe, "receive", signal, raster, config)
            frames = np.fromfile(raster, "<f4").reshape(FRAMES, H, W)
            if kind == "white":
                if name == "sync":
                    reference = profile(frames[1])
                batch = list(statistics(name, config, tx, rx, frames, reference))
                rows.extend(batch)
                errors = [abs(r["error_mm"]) for r in batch if r["observed_y_mm"] is not None]
                result = f"max error {max(errors):.5f} mm" if errors else "no visible gap"
                print(f"{name}: {len(errors)} measurements, {result}")
            for n, frame in enumerate(frames):
                screen(frame).save(out / f"{kind}-{name}-{n:02d}.png")
    write_rows(out / "metrics.csv", rows)
    return rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("nipkow", type=Path)
    parser.add_argument("--out", type=Path, default=Path("degraded-out/nipkow"))
    parser.add_argument("--image", type=Path, help="replace the default portrait")
    parser.add_argument("--movie", action="store_true", help="also render MP4 using ffmpeg and libx264")
    args = parser.parse_args()
    try:
        records = experiment(args.nipkow.resolve(), args.out, args.image)
        publish(args.out, records, args.movie, args.image is not None)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.error(str(error))
