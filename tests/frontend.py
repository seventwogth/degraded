"""Independent PAL waveform, finite driver and blind receiver checks."""
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

from pal625_reference import black, H, F, N

exe = Path(sys.argv[1]).resolve()


def solid(rgb):
    # Absolute active intervals and subcarrier phase. The two half-lines
    # at the picture boundaries are independently masked in every frame.
    signal = black().reshape(-1, H)
    r, g, b = np.asarray(rgb)/255
    y = .299*r+.587*g+.114*b
    u, v = .493*(b-y), .877*(r-y)
    for i in range(N//H):
        line = i % 625+1
        if not (23 <= line <= 310 or 336 <= line <= 623):
            continue
        start, end = (1020 if line == 23 else 252), (732 if line == 623 else 1500)
        t = i*H+np.arange(start, end, dtype=np.int64)
        phase = 2*np.pi*((t*709379) % N)/N
        signal[i, start:end] = .7*(y+u*np.sin(phase)+(-1)**i*v*np.cos(phase))
    return signal.ravel()


def step(rise):
    # Closed form for two cascaded first-order sections at sample ends.
    # Unit step, no echo, buffered 620 ohm / 510 pF sync input.
    p = np.exp(-np.log(9)/(rise*.024))
    q = np.exp(-1/(620*510e-12*24e6))
    t = np.arange(50)
    response = 1-q**t-(1-q)*p*(q**t-p**t)/(q-p)
    return response, np.interp(.5, response, t)


def table(folder, file):
    return np.genfromtxt(folder/file, names=True, delimiter=",", encoding="ascii")


def check(root):
    def render(name, *args):
        path = root/name
        subprocess.run([exe, "--out", path, "--pal03", *args], check=True)
        return path

    rgb = [160, 72, 30]
    Image.new("RGB", (32, 24), tuple(rgb)).save(root/"colour.png")
    colour = render("ideal", "image", "--image", root/"colour.png")
    expected = solid(rgb)
    np.testing.assert_allclose(np.fromfile(colour/"cvbs.f32", "<f4"), expected, atol=1e-7, rtol=0)
    assert not (colour/"edges.csv").exists()
    source = root/"independent.f32"
    black().tofile(source)
    flags = ["replay", "--input", source, "--physical"]
    for rise, load in [(60, 75), (200, 75), (400, 37.5)]:
        out = render(str(rise), *flags, "--rise-ns", str(rise), "--termination-ohm", str(load))
        edges = table(out, "edges.csv")
        lines = table(out, "lines.csv")
        assert len(lines) == 2304 and np.all(lines["h_locked"][-288:] == 1)
        assert np.all((edges["quality"] > 0) & (edges["quality"] <= 1))
        assert np.all(np.diff(edges["fall_sample"]) > 0)
        width = edges["width_samples"]
        assert np.sum(abs(width-655)<8) == 40 and np.sum(abs(width-56)<6) == 80
        amplitude = 2*load/(load+75)
        response, delay = step(rise)
        scope = table(out, "scope.csv")
        np.testing.assert_allclose(scope["sync_V"][:49], -.3*amplitude*response[1:], atol=3e-8)
        # Regular pulses far from vertical blanking, after acquisition.
        indices = np.arange(50, 300)
        falls = edges["fall_sample"]
        measured = falls[np.searchsorted(falls, indices*H)]-indices*H
        rms = np.sqrt(np.mean((measured-delay)**2))
        print(f"{rise} ns, {load} ohm: analytical {delay:.6f}, measured {measured.mean():.6f}, "
              f"RMS {rms:.6f} samples")
        assert rms < .1
        assert abs(np.median(edges["gain"][-200:])*amplitude-1) < .015

    # Unknown level, different starting parity, beginning in the middle
    # of a line. Neither the encoder nor its line index exists in this run.
    (.13+.47*expected[H*51+319:]).astype("<f4").tofile(source)
    a = render("offset", *flags, "--block", "17")
    e = table(a, "edges.csv")[-200:]
    np.testing.assert_allclose(np.median(e["black_V"]), .13, atol=.005)
    np.testing.assert_allclose(np.median(e["gain"]), 1/.47, rtol=.015)
    assert len(table(a, "lines.csv")) == 7*288
    effects = ["--echo", ".18", "--noise", ".002", "--loaded", "--channel-c-pf", "150",
               "--seed", "15", "--cvbs", "sine", "900000", ".001"]
    a = render("reference", *flags, *effects, "--block", "31")
    b = render("typed", *flags, *effects, "--typed-channel", "--block", "4096")
    for file in ("scope.csv", "edges.csv", "lines.csv", "fields.png"):
        assert (a/file).read_bytes() == (b/file).read_bytes(), file
    assert len(table(b, "lines.csv")) >= 6*288
    # After two settling fields require a complete colour sequence,
    # including the absolute eight-field ID, at either ADC clock error.
    np.tile(black(), 2)[:11*F].tofile(source)
    for ppm in (-50, 50):
        out = render(f"drift{ppm}", *flags, "--resampler", "sinc", "--adc-ppm", str(ppm))
        lines = table(out, "lines.csv")[576:2880]
        np.testing.assert_array_equal(lines["field"], np.repeat([3,4,5,6,7,8,1,2], 288))
        for flag in ("h_sync", "v_sync", "parity_sync", "field_id", "h_locked", "v_locked"):
            assert np.all(lines[flag] == 1), flag
        np.testing.assert_array_equal(lines["row"]%2, (lines["field"]-1)%2)
        for ref in ("h", "v"):
            np.testing.assert_allclose(lines[ref+"_edge"]-lines[ref+"_predict"],
                                       lines[ref+"_phase"], atol=6e-7, rtol=0)
        assert np.sqrt(np.mean(lines["h_phase"]**2)) < .1
    assert subprocess.run([exe, "--pal03", "black", "--rise-ns", "100"],
                          stderr=subprocess.PIPE).returncode == 2


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as work:
        check(Path(work))
