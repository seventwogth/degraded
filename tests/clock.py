"""Exact local clock oracle and black-box PAL-03 drift measurements."""
import csv
from fractions import Fraction
from pathlib import Path
from subprocess import check_call, check_output, run, PIPE
import sys
from tempfile import TemporaryDirectory

import numpy as np

probe, exe = sys.argv[1:]
field, cycle, hour = 480000, 3840000, 86400000000


def scale(ppm):
    return 1 + Fraction(str(ppm))/1000000


def check_counters():
    cases = []
    for local in (0, -10, 10, -50, 50, -100, 100, -1.234567):
        for reference in (0, -local, local):
            for num, den in ((1, 1), (709379, cycle)):
                for events in (field-1, field, field+1, cycle, hour):
                    cases.append((num, den, local, reference, events, events))
    for block in (1, 257, 997, field, field*2):
        cases.append((1, 1, 50, -10, cycle, block))
    for fps in (25, 50, 60):
        cases.append((709379, cycle, -50, 100, hour, 24000000//fps))
    cases.append((709379, cycle, -2000, 2000, 2**64-1, 2**64-1))
    data = "".join(" ".join(map(str, case))+"\n" for case in cases)
    result = check_output([probe, "--probe"], input=data, text=True)
    for case, line in zip(cases, result.splitlines(), strict=True):
        num, den, local, reference, events, _ = case
        event, tick, rem, divisor = map(int, line.split())
        expected = Fraction(events*num, den)*scale(local)/scale(reference)
        assert event == events and 0 <= rem < divisor
        assert tick + Fraction(rem, divisor) == expected, case


def check_render(root):
    def render(name, *args):
        folder = root/name
        check_call([exe, "--out", folder, "--pll", *args])
        return folder

    default = render("base", "--pal03", "black")
    shared = render("shared", "--pal03", "black", "--tx-ppm", "50", "--adc-ppm", "50")
    assert (default/"lines.csv").read_bytes() == (shared/"lines.csv").read_bytes()
    signal = default/"cvbs.f32"
    args = ["--pal03", "replay", "--input", signal, "--adc-ppm", "50"]
    a = render("adc", *args, "--block", "271")
    b = render("repeat", *args, "--block", "4096", "--display")
    assert (a/"lines.csv").read_bytes() == (b/"lines.csv").read_bytes()
    with (a/"lines.csv").open() as f:
        rows = list(csv.DictReader(f))[-288:]
    assert abs(np.mean([float(row["h_period"]) for row in rows])-1536*1.00005) < .0002
    assert abs(int(rows[0]["origin"])-7*(field+24)) <= 1
    assert run([exe, *args, "--fsc-ppm", "10"], stderr=PIPE).returncode == 2

    # A ninth field crosses the nominal eight-field phase wrap. Both the
    # reference and a solid red active area must use the same TX oscillator.
    rgb = root/"red.rgb"
    rgb.write_bytes(bytes([255, 0, 0])*16*12*5)
    out = render("carrier", "--pal03", "video", "--input", rgb, "--input-size", "16", "12",
                 "--fsc-ppm", "50", "--tx-ppm", "-10")
    x = np.fromfile(out/"cvbs.f32", dtype="<f4").reshape(-1, 1536)
    rate = Fraction(709379, cycle)*scale(50)/scale(-10)
    for i in (24, 25, 2495, 2524, 2525):
        sign = (-1)**i
        phase = 2*np.pi*(float((i*1536*rate) % 1) + np.arange(1536)*float(rate))
        burst = .15*np.sin(phase[134:188]+sign*3*np.pi/4)
        np.testing.assert_allclose(x[i, 134:188], burst, atol=1e-7)
        p = phase[500:600]
        red = .7*(.299-.493*.299*np.sin(p)+sign*.877*.701*np.cos(p))
        np.testing.assert_allclose(x[i, 500:600], red, atol=1e-7)


if __name__ == "__main__":
    check_counters()
    with TemporaryDirectory() as work:
        check_render(Path(work))
