"""Compare fifty photocopies of photocopies to fifty fresh prints of one original."""
import argparse
import csv
import json
from pathlib import Path
import subprocess

import numpy as np
from PIL import Image, ImageDraw

from target import H, W, PHOTO, font, metrics, register, target

HERE = Path(__file__).resolve().parent
STOPS = (0, 1, 5, 10, 25, 50)
READINGS = (101, 102)
MACHINE = {"grid": [10], "optics": [.075, .055], "develop": [.49, .93],
           "transfer": [.98, .04, .05], "paper": [.94, .04, .018],
           "glass": [53.2, 26, .22, .96], "drum": [96, 12, .26, .90, 24]}


def run(exe, action, src, dst, size, options):
    args = [exe, action, *size, src, dst]
    for key, values in options.items():
        args.extend(["--" + key, *values])
    subprocess.run(list(map(str, args)), check=True)


def read(path):
    return np.fromfile(path, "<f4").reshape(H, W)


def save_png(path, a):
    Image.fromarray(np.rint(255*a).astype("uint8")).save(path)


def overview(folder, rows):
    """Unaligned crops of the photograph and wedge, left to right."""
    board = Image.new("RGB", (1440, 952), "#101414")
    draw = ImageDraw.Draw(board)
    for i, n in enumerate(STOPS):
        x, y = 24 + 472*(i % 3), 16 + 466*(i // 3)
        draw.text((x, y), f"{n:02}", "#ff9458", font=font("SansMono-Bold", 28))
        label = "ORIGINAL" if not n else "PRINT / 01"
        draw.text((x + 352, y + 10), label, "#acb4b5", font=font("SansMono", 15))
        with Image.open(folder / (rows[n]["sheet"] + ".png")) as page:
            board.paste(page.crop(PHOTO), (x, y+46))
            wedge = page.crop((72, 450, 928, 500)).resize((448, 32))
            board.paste(wedge, (x, y+390))
    board.save(folder / "preview.jpg", quality=92)


def write_csv(path, records):
    with path.open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=records[0])
        writer.writeheader()
        writer.writerows(records)


def plan(seed):
    rng = np.random.default_rng(seed)
    poses = rng.uniform(-.06, .06, (50, 2))
    seeds = rng.integers(0, 2**32, size=(50, 2), dtype=np.uint32)
    return [dict(pose=[dx, dy, .9998], seeds=pair.tolist())
            for (dx, dy), pair in zip(poses, seeds)]


def repeat(exe, folder, name, machine):
    # Two readings of this exact print, without moving it or developing more toner.
    scans = []
    for i, seed in enumerate(READINGS):
        path = folder / f"{name}-read-{i+1}.f32"
        run(exe, "read", folder / (name + ".f32"), path, (W, H),
            dict(machine, seeds=[seed, 0]))
        scans.append(read(path))
        save_png(path.with_suffix(".png"), scans[-1])
    delta = scans[0] - scans[1]
    return dict(sheet=name, rms_difference=np.sqrt((delta**2).mean()),
                sigma_read=np.sqrt((delta**2).mean()/2))


def measure(folder, name, a, ref, prev):
    save_png(folder / (name + ".png"), a)
    aligned, pose = register(a)
    row = dict(sheet=name, **pose, **metrics(aligned, ref, prev))
    return aligned, {k: v.item() if isinstance(v, np.generic) else v for k, v in row.items()}


def study(exe, folder, image, seed):
    original = target(image)
    steps = plan(seed)
    folder.mkdir(parents=True, exist_ok=False)
    config = dict(model="PRINT-01", width=W, height=H, seed=seed, machine=MACHINE,
                  passes=steps, repeat_seeds=READINGS, checkpoints=STOPS)
    (folder / "settings.json").write_text(json.dumps(config, indent=2) + "\n")
    src = folder / "original.f32"
    original.tofile(src)
    _, baseline = measure(folder, "original", original, original, original)
    data = {key: [baseline] for key in ("chain", "direct")}
    repeats = [repeat(exe, folder, "original", MACHINE)]
    for key, rows in data.items():
        previous = original
        current = src
        for n, step in enumerate(steps, 1):
            name = f"{key}-{n:02d}"
            dst = folder / (name + ".f32")
            run(exe, "copy", current, dst, (W, H), dict(MACHINE, **step))
            previous, row = measure(folder, name, read(dst), original, previous)
            rows.append(row)
            if key == "chain":
                current = dst
            if n in STOPS:
                repeats.append(repeat(exe, folder, name, MACHINE))
                print(f"{name}: black {row['black_pct']:.2f}%, "
                      f"midtones {row['midtone_pct']:.2f}%, MAE {row['mae_original']:.5f}",
                      flush=True)
    write_csv(folder / "metrics.csv", [baseline] + data["chain"][1:] + data["direct"][1:])
    write_csv(folder / "readings.csv", repeats)
    overview(folder, data["chain"])
    template = (HERE / "gallery.html").read_text(encoding="utf-8")
    (folder / "index.html").write_text(template.replace("__DATA__", json.dumps(data)),
                                       encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("copier", type=Path)
    parser.add_argument("--out", type=Path, default=Path("degraded-out/copier"))
    parser.add_argument("--image", type=Path, help="replace the photograph on the test sheet")
    parser.add_argument("--seed", type=int, default=72)
    args = parser.parse_args()
    try:
        study(args.copier.resolve(), args.out, args.image, args.seed)
    except (OSError, ValueError) as error:
        parser.error(str(error))
