"""PAL SP. Compare a fixed scar with a static head displacement on the same two fields."""
import argparse
import base64
import csv
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np

SCAR = (48.02, 5.05, .06)
STEP = 4850/24000000
ADVANCE = 23.39/50
SIN = .049/ADVANCE
COS = np.sqrt(1-SIN**2)


def check_geometry(rows, offset, damaged):
    # Independent point-by-point mask on the original PAL sample clock.
    assert len(rows) == 576
    starts = np.array([int(r["sample"]) for r in rows])
    track = starts//480000
    np.testing.assert_array_equal(track, np.repeat([0, 1], 288))
    np.testing.assert_array_equal(track, [int(r["track"]) for r in rows])
    distance = (starts % 480000 + 252)*STEP
    x = track*ADVANCE + distance*COS + offset*.001*SIN
    y = distance*SIN - offset*.001*COS
    for key, target in (("head_x_mm", x), ("head_y_mm", y), ("cross_um", offset),
                        ("overlap", 1-abs(offset)/47.04)):
        np.testing.assert_allclose([float(r[key]) for r in rows], target, rtol=0, atol=1e-9)
    u = STEP*np.arange(1248)
    mask = ((x[:, None]+u*COS-SCAR[0])**2 + (y[:, None]+u*SIN-SCAR[1])**2 < SCAR[2]**2)
    if not damaged:
        mask[:] = False
    np.testing.assert_array_equal(mask.sum(axis=1), [int(r["scar_length"]) for r in rows])
    np.testing.assert_array_equal(mask.argmax(axis=1), [int(r["scar_first"]) for r in rows])
    return mask


def study(exe, root, export):
    def run(name, *args):
        path = root/name
        subprocess.run([exe, "--out", path, "--pal03", *args], check=True, stdout=subprocess.DEVNULL)
        return path

    master = run("original", "50i")/"cvbs.f32"
    source = root/"pair.f32"
    with master.open("rb") as f:
        source.write_bytes(f.read(960000*4))
    tracks = []
    for offset in (0, 23.52):
        for damaged in (False, True):
            flags = ["--vhs-scar", *map(str, SCAR)] if damaged else []
            path = run(f"head-{offset}-{int(damaged)}", "replay", "--input", source,
                       "--vhs", "sp", "--tracking-um", str(offset), *flags)
            with (path/"vhs.csv").open() as f:
                rows = list(csv.DictReader(f))
            mask = check_geometry(rows, offset, damaged)
            samples = np.fromfile(path/"playback.f32", "<f4")
            assert samples.size == 960000 and np.all(np.isfinite(samples))
            if not damaged:
                bare = samples
            else:
                changed = np.zeros(len(samples), dtype=bool)
                for i in np.flatnonzero(mask.any(axis=1)):
                    a = int(rows[i]["sample"])+252
                    changed[a:a+1248] = True
                    delta = samples[a:a+1248]-bare[a:a+1248]
                    assert np.std(delta[mask[i]]) > .1
                np.testing.assert_array_equal(bare[~changed], samples[~changed])
            counts = mask.reshape(2, -1).sum(axis=1).tolist()
            contact = float(rows[133]["contact"])
            print(f"Offset {offset:+.2f} um, scar {damaged}, samples {counts}, contact {contact:.6f}")
            if export:
                tracks.append(dict(counts=counts, contact=contact,
                    png=base64.b64encode((path/"fields.png").read_bytes()).decode("ascii")))
            if not offset:
                if damaged:
                    assert min(counts)>0
                    nominal = contact
                    first_rows = np.flatnonzero(mask.any(axis=1)).tolist()
            elif damaged:
                assert counts[0]>0 and counts[1]==0
                np.testing.assert_allclose(contact, nominal/2, atol=1e-6)
    if export:
        export.mkdir(parents=True, exist_ok=True)
        template = Path(__file__).with_name("geometry.html").read_text(encoding="utf-8")
        data = dict(tracks=tracks, rows=first_rows, across=1000*(SCAR[0]*SIN-SCAR[1]*COS))
        (export/"index.html").write_text(template.replace("/* SCANS */", json.dumps(data)), encoding="utf-8")
        print(export/"index.html")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", nargs="?", type=Path, default=Path("build/degraded"))
    parser.add_argument("--out", type=Path, default=Path("degraded-out/geometry"))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        study(args.exe.resolve(), Path(folder), None if args.check else args.out)


if __name__ == "__main__":
    main()
