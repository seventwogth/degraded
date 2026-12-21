"""PAL SP. Measure vertical colour response of the optional 2H comb on its own track."""
import argparse
import base64
import csv
from io import BytesIO
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image

from comb import edit_copy
from crosstalk import FIELD, H, RATE, W, publish_tape, signal

# Six columns by three bands in each field. The last patch is a single line.
FIRST = (22, 335)
WIDTH, HEIGHT = W//6, 88
ACTIVE = 252
N = 64
PULSE = 17


def origin(field, k):
    # Centre 64 measured lines in each band, keeping 12 guard lines per side.
    return FIRST[field]+24+HEIGHT*(k//6), WIDTH*(k % 6)


def carrier(row, x):
    phase = 2*np.pi*4433618.75*(row*H+ACTIVE+x)/RATE
    return np.stack((np.sin(phase), (-1.)**row*np.cos(phase)), axis=-1)


def chart(black):
    wave = signal(black, False).reshape(625, H)
    n = np.arange(-12, N+12)
    for field in (0, 1):
        for k in range(PULSE+1):
            top, left = origin(field, k)
            rows = top+n[:, None]
            x = left+np.arange(WIDTH)
            # Reverse the hue sequence on the second head. Y remains at 0.35 V.
            if k == PULSE:
                z = (n == N//2)*1j
            else:
                z = np.exp(2j*np.pi*(-1)**field*k*n/32)
            uv = .16*np.column_stack((z.real, z.imag))
            wave[rows, ACTIVE+x] += np.einsum('ijk,ik->ij', carrier(rows, x), uv)
    return wave.ravel()


def read_colour(wave, field, k):
    # Recover U+iV from the actual composite difference, in mV. The
    # 80-sample window does not contain an integer number of PAL cycles.
    top, left = origin(field, k)
    rows = top+np.arange(N)[:, None]
    x = left+np.arange(64, WIDTH-64)
    basis = carrier(rows, x)
    uv = np.linalg.pinv(basis) @ wave[rows, ACTIVE+x, None]
    return 1000*(uv[:, 0, 0]+1j*uv[:, 1, 0])


def measure(before, after, field):
    response = []
    for k in range(PULSE):
        a, b = [read_colour(wave, field, k) for wave in (before, after)]
        omega = 2*np.pi*(-1)**field*k/32
        reference = np.exp(-1j*omega*np.arange(N))
        raw, filtered = [(c*reference).mean() for c in (a, b)]
        gain = filtered/raw
        expected = np.cos(omega)*np.exp(-1j*omega)
        # Retain the total level as well. A zero at the test frequency
        # does not by itself bound other components on the same lines.
        level = np.sqrt(np.mean(abs(b)**2))
        print(f"field {field+1}  k={k:2}  {abs(raw):8.3f} -> {abs(filtered):8.3f} mV  "
              f"gain={abs(gain):.6f}  error={abs(gain-expected):.6f}")
        assert 145 < abs(raw) < 165
        np.testing.assert_allclose(gain, expected, rtol=0, atol=.0001)
        if k == 8:
            assert level < .1
        response.append(dict(k=k, before=abs(raw), after=abs(filtered), gain=abs(gain),
                             real=gain.real, imag=gain.imag, expected=abs(expected), rms=level))

    a, b = [abs(read_colour(wave, field, PULSE)) for wave in (before, after)]
    mid = N//2
    print(f"field {field+1}  impulse: {a[mid]:.3f} -> {b[mid]:.3f}, {b[mid+2]:.3f} mV")
    np.testing.assert_array_equal(np.flatnonzero(a > 1), [mid])
    np.testing.assert_array_equal(np.flatnonzero(b > 1), [mid, mid+2])
    np.testing.assert_allclose(b[[mid, mid+2]]/a[mid], .5, rtol=0, atol=.002)
    return dict(response=response, pulse=dict(before=a.tolist(), after=b.tolist()))


def publish(out, tape, results, pictures):
    out.mkdir(parents=True, exist_ok=True)
    publish_tape(tape, out)
    with (out/"measurements.csv").open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(("field", "cycles_per_32", "before_mv", "after_mv", "gain",
                         "gain_real", "gain_imag", "ideal_gain", "after_vector_rms_mv"))
        for field, data in enumerate(results, 1):
            for m in data["response"]:
                writer.writerow([field, m["k"], m["before"], m["after"], m["gain"],
                                 m["real"], m["imag"], m["expected"], m["rms"]])
    with (out/"pulse.csv").open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(("field", "relative_line", "before_mv", "after_mv"))
        for field, data in enumerate(results, 1):
            pulse = data["pulse"]
            for i in range(N):
                writer.writerow([field, i-N//2, pulse["before"][i], pulse["after"][i]])

    # Actual receiver output, 32 rows of each measured area. Leave all
    # noise in the pictures, independently of the matched subtraction.
    for path, key in zip(pictures, ("raw", "filtered"), strict=True):
        with Image.open(path) as picture:
            for field, data in enumerate(results):
                for k, m in enumerate([*data["response"], data["pulse"]]):
                    top, left = origin(field, k)
                    y = field*288+top-FIRST[field]+16
                    buf = BytesIO()
                    picture.crop((left+64, y, left+WIDTH-64, y+32)).save(buf, format="PNG")
                    m[key] = base64.b64encode(buf.getvalue()).decode("ascii")
    page = Path(__file__).with_name("detail.html").read_text(encoding="utf-8")
    (out/"index.html").write_text(page.replace("/* DATA */", json.dumps(results, allow_nan=False)),
                                  encoding="utf-8")
    print(out/"index.html")


def study(exe, root, out):
    def run(name, *flags):
        folder = root/name
        subprocess.run([exe, "--out", folder, "--pal03", *map(str, flags)],
                       stdout=subprocess.DEVNULL, check=True)
        return folder

    fixture = run("black", "black")
    raw = root/"chart.f32"
    chart(np.fromfile(fixture/"cvbs.f32", "<f4", count=2*FIELD)).tofile(raw)
    tape = root/"chart.dgv"
    run("write", "replay", "--input", raw, "--vhs-save", tape)
    muted = edit_copy(tape, "muted", 0, 2*FIELD, 0)
    signals, pictures = [], []
    for enabled in (False, True):
        flags = ["--chroma-2h"] if enabled else []
        pair = []
        for path in (tape, muted):
            folder = run(path.stem+("-2h" if enabled else "-raw"), "tape", "--input", path,
                         "--vhs", "sp", "--tracking-um", 0, "--seed", 1, *flags)
            wave = np.fromfile(folder/"playback.f32", "<f4").reshape(625, H).astype(float)
            rows = np.genfromtxt(folder/"vhs.csv", names=True, delimiter=",")
            assert not np.any(rows["side_overlap"]) and not np.any(rows["cross_um"])
            assert not np.any(rows["drop_length"]) and not np.any(rows["scar_length"])
            pair.append((wave, rows))
            if out and path == tape:
                pictures.append(folder/"fields.png")
        (wave, rows), (control, silent) = pair
        np.testing.assert_array_equal(rows["mixed_rf"], silent["mixed_rf"])
        if enabled:
            for key in baseline.dtype.names:
                np.testing.assert_array_equal(rows[key], baseline[key])
            for r in (rows, silent):
                assert np.all(r["comb_samples"].reshape(2, 288)[:, 12:276] == W)
        else:
            baseline = rows
        signals.append(wave-control)

    results = [measure(*signals, field) for field in (0, 1)]
    if out:
        publish(out, tape, results, pictures)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", nargs="?", type=Path, default=Path("build/degraded"))
    parser.add_argument("--out", type=Path, default=Path("degraded-out/detail"))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        study(args.exe.resolve(), Path(tmp), None if args.check else args.out)


if __name__ == "__main__":
    main()
