"""Check the C17 video experiments on generated signals and plot the PAL probe."""
import argparse
import csv
import io
import subprocess
from pathlib import Path

import numpy as np

from edges import edge_mask


def check_edges():
    image = np.full((7, 11, 3), 50, np.uint8)
    image[:, 5:] = 55
    assert not edge_mask(image).any()
    image[:, 5:] = 105
    mask = edge_mask(image)
    assert np.all(np.abs(mask[:, 4:6].astype(int)-128) <= 1)
    assert not mask[:, :4].any() and not mask[:, 6:].any()
    np.testing.assert_array_equal(edge_mask(image.transpose(1, 0, 2)), mask.T)
    image[:, 5:] = 200
    assert np.all(edge_mask(image)[:, 4:6] == 255)


def check_meter(executable):
    pixels = np.zeros((2, 480, 720, 3), np.uint8)
    pixels[1, :, 12:21] = 255
    run = subprocess.run([executable], input=pixels.tobytes(), capture_output=True, check=True)
    dark, line = list(csv.DictReader(io.StringIO(run.stdout.decode())))
    assert dark["delta_rgb"] == "" and float(dark["dark_pct"]) == 100
    assert float(line["white_pct"]) == 1.25
    assert float(line["delta_rgb"]) == 3.1875
    assert dark["rows"] == "" and line["rows"] == "181"
    for y in (260, 350, 440):
        assert line[f"x{y}"] == "16.0" and line[f"w{y}"] == "9"
    for bad in (b"", b"cut"):
        assert subprocess.run([executable], input=bad, capture_output=True).returncode == 1
    # Windows text-mode stdin treats 0x1a as EOF and folds CRLF.
    pixels[0, 0, 0] = (26, 13, 10)
    assert subprocess.run([executable], input=pixels[0].tobytes(), capture_output=True).returncode == 0
    pixels.fill(0)
    for x in (0, 718):
        pixels[0, [260, 350, 440], x:x+2] = 255
        sample = subprocess.check_output([executable], input=pixels[0].tobytes())
        assert next(csv.DictReader(io.StringIO(sample.decode())))["rows"] == "3"
        pixels.fill(0)


def check_spot(executable):
    run = subprocess.run([executable], capture_output=True, check=True)
    rows = np.genfromtxt(io.BytesIO(run.stderr), delimiter=",", names=True)
    tall, short = rows[::2], rows[1::2]
    np.testing.assert_allclose(tall["leakage"][0]/tall["peak"][0], .001)
    np.testing.assert_allclose(tall["leakage"], 4*short["leakage"])
    np.testing.assert_allclose(tall["leakage"][1:], 100*tall["leakage"][0])
    np.testing.assert_allclose(tall["direct"], [.7, 70, .7])
    header = b"P5\n960 240\n255\n"
    assert run.stdout.startswith(header)
    pixels = np.frombuffer(run.stdout[len(header):], np.uint8).reshape(240, 3, 320)
    np.testing.assert_array_equal(pixels[0], pixels[-1])
    np.testing.assert_array_equal(pixels[0, 1], pixels[0, 2])
    assert pixels[100, 1, 100] == 255 > pixels[100, 2, 100]


def check_title(executable):
    run = subprocess.run([executable, "--pal"], capture_output=True, check=True)
    trace = np.genfromtxt(io.BytesIO(run.stderr), delimiter=",", names=True)
    np.testing.assert_array_equal(trace["sample"], np.arange(1536))
    delta = trace["delta_V"]
    np.testing.assert_allclose(trace["early_V"] - trace["late_V"], delta, atol=2e-10)
    np.testing.assert_array_equal(delta[:252], 0)
    np.testing.assert_array_equal(delta[1500:], 0)
    np.testing.assert_allclose(trace["early_V"][:113], -0.3)
    assert np.max(abs(trace["early_V"][134:188])) > 0.149
    rms = np.sqrt(np.mean(delta[252:1500]**2))
    np.testing.assert_allclose(rms, 0.22878, atol=1e-5)
    early, late = np.frombuffer(run.stdout, np.uint8).reshape(2, 160, 1248, 3).astype(float)
    assert np.mean(abs(early - late)) > 1
    print(f"Line 80, active RMS difference {rms:.6f} V")
    return trace


def plot(trace, path):
    items = ['<svg xmlns="http://www.w3.org/2000/svg" width="1000" height="460" '
             'font-family="sans-serif" font-size="15" fill="#deedf8">',
             '<title>Строка 80. Два положения титра в тракте PAL</title>',
             '<rect width="100%" height="100%" fill="#0d1825"/>']

    def label(x, y, title, color="#deedf8"):
        items.append(f'<text x="{x}" y="{y}" fill="{color}">{title}</text>')

    for top in (60, 274):
        for i in range(9):
            x = 70 + 108*i
            items.append(f'<path d="M{x} {top}v144" stroke="#32465a"/>')
            label(x-5, top+22+144, i*8)
        label(958, top+166, "мкс")
        for i in range(5):
            y = top + i*36
            color = "#6a839c" if i == 3 else "#32465a"
            items.append(f'<path d="M70 {y}h864" stroke="{color}"/>')
            label(25, y+5, f"{(3-i)*0.3:g}")

    def draw(top, field, color):
        pts = " ".join(f"{70+864*i/1536:.2f},{top+108-120*u:.2f}"
                       for i, u in enumerate(trace[field]))
        items.append(f'<polyline points="{pts}" stroke="{color}" stroke-width="1.5" fill="none"/>')

    label(26, 31, "CVBS · строка 80, В")
    label(365, 31, "Титр до кодера", "#61e3d8")
    label(614, 31, "Титр после декодера", "#ffc774")
    draw(60, "early_V", "#61e3d8")
    draw(60, "late_V", "#ffc774")
    label(26, 256, "Разность напряжений, В")
    label(365, 256, "На синхроимпульсе и опорном пакете разность равна нулю")
    draw(274, "delta_V", "#9cb4ff")
    path.write_text("\n".join(items+["</svg>"]), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--plot", type=Path)
    args = parser.parse_args()
    check_edges()
    check_meter(args.build.resolve() / "measure")
    check_spot(args.build.resolve() / "spot")
    data = check_title(args.build.resolve() / "title")
    print("Meter, CCD spot and PAL title checks passed")
    if args.plot:
        plot(data, args.plot)
