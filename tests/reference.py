"""Optional black-box checks against the original NumPy PAL-01 experiment."""
import csv
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "experiments/pal"))
import pal  # noqa: E402

EXE = Path(sys.argv.pop(1)).resolve()


def rows(folder):
    with (folder / "lines.csv").open() as f:
        return list(csv.DictReader(f))


def image(folder):
    with Image.open(folder / "decoded.png") as im:
        return np.array(im)


def edge_width_ns(profile):
    """First 10% and 90% crossings, with linear interpolation between pixels."""
    left, right = profile[:48].mean(), profile[-48:].mean()
    normalized = (profile - left) / (right - left)

    def crossing(level):
        i = np.flatnonzero(normalized >= level)[0]
        return i - 1 + (level - normalized[i-1]) / (normalized[i] - normalized[i-1])

    return (crossing(0.9) - crossing(0.1)) * 1e9 / pal.FS


class Reference(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.tmp.cleanup)
        cls.root = Path(cls.tmp.name)
        cls.cvbs = pal.encode(pal.pattern()).astype("<f4")
        x, p, s, uv = pal.receive(cls.cvbs.astype(float))
        rgb = pal.rgb_from(x, p, s, uv)
        cls.expected = np.rint(255 * np.clip(rgb, 0, 1)).astype(np.uint8)

    def render(self, name, *args):
        out = self.root / name
        subprocess.run([EXE, "--out", out, *args], check=True, stdout=subprocess.DEVNULL)
        return out

    def test_transmitter_and_replay(self):
        out = self.render("pattern")
        actual = np.fromfile(out / "cvbs.f32", dtype="<f4").reshape(self.cvbs.shape)
        np.testing.assert_allclose(actual, self.cvbs, rtol=0, atol=1e-7)
        np.testing.assert_allclose(image(out)[1:], self.expected[1:], rtol=0, atol=1)
        self.assertEqual(rows(out)[0]["state"], "acquiring")
        self.assertEqual(len(rows(out)), 256)
        replay = self.render("replay", "--input", out / "cvbs.f32", "--block", "1")
        for file in ("lines.csv", "scope.csv", "scope.svg", "decoded.png"):
            self.assertEqual((replay / file).read_bytes(), (out / file).read_bytes())
        traces = ET.parse(out / "scope.svg").findall(".//{*}polyline")
        self.assertEqual([len(t.attrib["points"].split()) for t in traces],
                         [pal.H] * 3 + [241] * 3)

    def test_cropped_start(self):
        starts = [0, 1, 56, 112, 134, 1532, 1536, 1733]
        starts.extend(np.random.default_rng(42).integers(0, 4 * pal.H, size=12))
        path = self.root / "crop.f32"
        for start in starts:
            with self.subTest(start=start):
                self.cvbs[:10].ravel()[start:].tofile(path)
                out = self.render("crop", "--input", path)
                ids = np.arange((start + pal.H - 1) // pal.H, 10)
                found = rows(out)
                np.testing.assert_array_equal(
                    [int(r["sample"]) for r in found], ids * pal.H - start)
                np.testing.assert_array_equal(
                    [int(r["pal_sign"]) for r in found[1:]], 1 - 2 * (ids[1:] % 2))
                np.testing.assert_allclose(image(out)[1:], self.expected[ids[1:]], atol=1, rtol=0)

    def test_drop_and_reacquire(self):
        out = self.render("loss", "--drop-burst", "48", "12")
        cvbs = np.fromfile(out / "cvbs.f32", "<f4").reshape(self.cvbs.shape)
        expected = self.cvbs.copy()
        expected[48:60, pal.BURST] = 0
        np.testing.assert_allclose(cvbs, expected, rtol=0, atol=1e-7)
        states = [r["state"] for r in rows(out)]
        self.assertEqual(states[47:62], ["color"] + ["no_burst"] * 12 + ["acquiring", "color"])
        rgb = image(out)
        self.assertEqual(np.ptp(rgb[48:61], axis=2).max(), 0)
        np.testing.assert_allclose(rgb[61:], self.expected[61:], rtol=0, atol=1)

    def test_missing_sync(self):
        path = self.root / "missing-sync.f32"
        raw = self.cvbs[:7].copy()
        raw[3, :pal.SYNC] = 0
        raw.tofile(path)
        out = self.render("missing-sync", "--input", path)
        found = rows(out)
        np.testing.assert_array_equal([int(r["sample"]) for r in found],
                                      np.array([0, 1, 2, 4, 5, 6]) * pal.H)
        self.assertEqual([r["state"] for r in found[2:]],
                         ["color", "acquiring", "color", "color"])
        np.testing.assert_allclose(image(out)[-2:], self.expected[5:7], atol=1, rtol=0)

    def test_channel_bandwidth(self):
        path = self.root / "original.f32"
        self.cvbs.tofile(path)
        # Mean burst (mV), luma transition (ns), R'-G' transition (ns).
        cases = [(100, 148.55, 128, 495), (470, 94.59, 150, 493),
                 (1000, 51.66, 218, 491), (2200, 23.01, 512, None)]
        for pf, burst, luma, color in cases:
            with self.subTest(pf=pf):
                out = self.render("channel", "--input", path, "--channel-c-pf", str(pf))
                scope = np.genfromtxt(out / "scope.csv", names=True, delimiter=",")
                tau = pal.FS * 100 * pf * 1e-12
                kernel = -np.expm1(-1/tau) * np.exp(-np.arange(pal.H) / tau)
                channel = np.convolve(self.cvbs[0], kernel)[:pal.H]
                np.testing.assert_allclose(scope["channel_V"], channel, atol=1e-9, rtol=0)
                found = rows(out)
                self.assertEqual(len(found), 256)
                self.assertAlmostEqual(np.mean([float(r["burst_V"]) for r in found])*1000,
                                       burst, delta=0.01)
                # Average the green -> magenta edge over the locked part of the bars.
                rgb = image(out)
                profile = rgb[1:128, 528:720].mean(axis=0)
                self.assertAlmostEqual(edge_width_ns(profile @ pal.Y_WEIGHTS), luma, delta=2)
                if color is None:
                    self.assertTrue(all(r["state"] == "no_burst" for r in found))
                    self.assertEqual(np.ptp(rgb, axis=2).max(), 0)
                else:
                    self.assertTrue(all(r["state"] == "color" for r in found[1:]))
                    self.assertAlmostEqual(edge_width_ns(profile[:, 0] - profile[:, 1]),
                                           color, delta=2)

    def test_loaded_input(self):
        # Check both nodes against a discrete convolution independent of the C recurrence.
        for rs, resistance, pf in [(0, 620, 510), (37.5, 620, 510), (37.5, 100, 510),
                                   (37.5, 620, 330)]:
            args = ["--loaded"] if rs else []
            out = self.render("loaded", *args, "--sync-r", str(resistance), "--sync-c-pf", str(pf))
            scope = np.genfromtxt(out / "scope.csv", names=True, delimiter=",")
            voltage = self.cvbs[0].astype(float)
            tau = pal.FS * (rs + resistance) * pf * 1e-12
            h = (1 - np.exp(-1 / tau)) * np.exp(-np.arange(pal.H) / tau)
            b = np.convolve(voltage, h)[:pal.H]
            a = (resistance * voltage + rs * np.r_[0, b[:-1]]) / (resistance + rs)
            np.testing.assert_allclose(scope["sync_V"], b, rtol=0, atol=1e-9)
            np.testing.assert_allclose(scope["video_V"], a, rtol=0, atol=1e-9)
            found = rows(out)
            self.assertEqual(len(found), 256)
            if (resistance, pf) == (620, 510):
                self.assertTrue(all(r["state"] == "color" for r in found[1:]))
                burst_mv = np.mean([float(r["burst_V"]) for r in found]) * 1000
                self.assertAlmostEqual(burst_mv, 141.01 if rs else 150, delta=0.01)

    def test_noisy_channel_blocks(self):
        opts = ("--loaded", "--channel-c-pf", "100", "--echo", "0.1",
                "--noise", "0.003", "--seed", "762")
        out = self.render("noisy", *opts)
        for n in (1, 1536, 4093):
            other = self.render("other", *opts, "--block", str(n))
            for file in ("lines.csv", "scope.csv", "scope.svg", "decoded.png"):
                self.assertEqual((out / file).read_bytes(), (other / file).read_bytes())
        changed = self.render("different", *opts[:-1], "763")
        self.assertNotEqual(rows(changed), rows(out))

    def test_shinjuku_sampling(self):
        # The original PAL-02 photograph path. Fractional crop and row
        # centres distinguish it from both area averaging and nearest pixel.
        height, width = 1093, 1499
        src = np.random.default_rng(13).integers(0, 256, (height,width,3), dtype=np.uint8)
        path = self.root / "detail.png"
        Image.fromarray(src).save(path)
        out = self.render("detail", "--image", path)
        crop = height * 4/3
        x = (width-crop)/2 + (np.arange(pal.WIDTH)+.5)*crop/pal.WIDTH - .5
        y = (np.arange(pal.HEIGHT)+.5)*height/pal.HEIGHT - .5
        left, top = x.astype(int), y.astype(int)[:,None]
        fx, fy = (x%1)[:,None], (y%1)[:,None,None]
        def row(j):
            return src[j,left]*(1-fx) + src[j,left+1]*fx
        expected = pal.encode(((1-fy)*row(top) + fy*row(top+1))/255)
        actual = np.fromfile(out/"cvbs.f32", "<f4").reshape(expected.shape)
        np.testing.assert_allclose(actual, expected, rtol=0, atol=1e-7)

    def test_png_and_echo(self):
        path = self.root / "one.png"
        Image.new("RGB", (1, 1), (255, 0, 0)).save(path)
        out = self.render("red", "--image", path)
        np.testing.assert_allclose(image(out)[1:, 500].astype(float),
                                   np.tile([255, 0, 0], (255, 1)), rtol=0, atol=2)
        echo = self.render("echo", "--image", path, "--echo", "0.2")
        self.assertEqual(len(rows(echo)), 256)
        scope = np.genfromtxt(echo / "scope.csv", names=True, delimiter=",")
        v = scope["source_V"]
        np.testing.assert_allclose(scope["channel_V"], v + 0.2 * np.r_[np.zeros(24), v[:-24]],
                                   rtol=0, atol=1e-9)

    def test_invalid(self):
        def reject(*args):
            run = subprocess.run([EXE, *args], cwd=self.root, capture_output=True, text=True)
            self.assertIn(run.returncode, (1, 2))
            self.assertTrue(run.stderr)
            self.assertNotIn("Sanitizer", run.stderr)
        for args in (("--block", "0"), ("--noise", "nan"), ("--echo", "inf"),
                     ("--drop-burst", "255", "2"), ("--sync-c-pf", "-2"),
                     ("--sync-r", "1e300"), ("--seed", "-1"), ("--input",),
                     ("--channel-c-pf", "-1"), ("--channel-c-pf", "inf")):
            reject(*args)
        path = self.root / "bad.f32"
        for data in (b"", b"abc", np.float32(np.nan).tobytes(), bytes(4 * pal.H)):
            path.write_bytes(data)
            reject("--input", path)
        reject("--image", path)
        target = self.root / "decoded.png"
        Image.new("RGB", (2, 1)).save(target)
        before = target.read_bytes()
        reject("--image", target, "--out", self.root)
        self.assertEqual(target.read_bytes(), before)


if __name__ == "__main__":
    unittest.main(verbosity=2)
